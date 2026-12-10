#!/usr/bin/env python3
"""Find, and optionally mask, personal details before you publish logs or commit them.

It looks for this Mac's own identity (your user name and home folder, the computer's
names, the macOS temp-folder id) plus e-mail addresses, Steam account ids, TaleWorlds
machine ids and Windows time-zone names. The rules come from the Mac it runs on, so
they also catch what you add later.

  python3 -I tools/privacy_check.py            check every file git would commit
  python3 -I tools/privacy_check.py --fix      mask what can be masked, in place
  python3 -I tools/privacy_check.py --staged   check the staged changes (pre-commit hook)
  python3 -I tools/privacy_check.py FILE...    check only these files

Extra words to look for (a Steam profile name, say): PRIVACY_TERMS="name1,name2".
Exit status 1 when something is left to fix.
"""
import getpass, os, re, socket, subprocess, sys

BINARY_BLOCK = {'.dmp', '.mdmp', '.sav', '.mov', '.mp4', '.m4v', '.cxlog', '.vdf'}
IMAGE = {'.png', '.jpg', '.jpeg', '.gif', '.heic', '.webp', '.tiff', '.pdf'}
SAFE_EMAIL = re.compile(r'@users\.noreply\.github\.com$|^noreply@|^git@github\.com$', re.I)


def run(*cmd):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
        return p.stdout.strip() if p.returncode == 0 else ''
    except Exception:
        return ''


# A computer called just "MacBook Pro" says nothing about its owner: don't mask model names.
GENERIC_NAME = re.compile(r'(?i)^(mac(book)?([ -](pro|air|neo))?|imac([ -]pro)?|mac[ -](mini|studio|pro))'
                          r'([ -]\(?\d+\)?)?$')


def identity():
    user = getpass.getuser()
    home = os.path.expanduser('~')
    names = {run('scutil', '--get', n) for n in ('ComputerName', 'LocalHostName', 'HostName')}
    names.add(socket.gethostname().split('.')[0])
    names = {n for n in names if len(n) >= 4 and '\n' not in n and not GENERIC_NAME.match(n)}
    # Wine reports the computer name the Windows way: upper case, at most 15 characters.
    names |= {n.upper()[:15] for n in list(names)}
    names = {n for n in names if not GENERIC_NAME.match(n)}
    extra = {t.strip() for t in os.environ.get('PRIVACY_TERMS', '').split(',') if len(t.strip()) >= 3}
    return user, home, sorted(names, key=len, reverse=True), sorted(extra)


def rules():
    user, home, names, extra = identity()
    u = re.escape(user)
    r = [  # (name, pattern, replacement or None = report only)
        ('home folder', re.compile(re.escape(home) + r'(?=[/\s"\']|$)', re.I), '/Users/USER'),
        ('user folder', re.compile(r'([\\/])users([\\/]+)' + u + r'(?=[\\/"\s]|$)', re.I), r'\1Users\2USER'),
        ('file owner', re.compile(r'(?m)^([-dlcbps][rwxsStT-]{9}[@+.]?\s+\d+\s+)' + u + r'(\s)'), r'\1user\2'),
        ('temp folder id', re.compile(r'/var/folders/[a-z0-9_]{2}/[A-Za-z0-9_+-]{16,}'), '/var/folders/XX/XXXXXXXX'),
        ('machine id', re.compile(r'(\[Machine ID\]\[)[0-9A-Fa-f]{8,}(\])'), r'\1REDACTED\2'),
        ('Steam id', re.compile(r'\bU:1:\d{4,}\b'), 'U:1:STEAMID'),
        ('Steam id', re.compile(r'\b7656119\d{10}\b'), 'STEAMID64'),
        ('time zone', re.compile(r'\b(?:[A-Z][a-z]+\.? ){1,4}(?:Standard|Daylight|Summer) Time\b'), 'LOCAL TIME ZONE'),
        ('e-mail', re.compile(r'[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}'), '<email>'),
    ]
    r += [('computer name', re.compile(re.escape(n), re.I), 'MACHINE') for n in names]
    r += [('extra term', re.compile(re.escape(t), re.I), 'REDACTED') for t in extra]
    if len(user) >= 3:  # anything left that is just the user name: report, don't guess
        r.append(('user name', re.compile(r'(?i)(?<![A-Za-z0-9])' + u + r"(?:'s|’s)?(?![A-Za-z0-9])"), None))
    return r, [user, home] + names + extra


def scan_text(text, rules_, fix):
    found = []
    for name, pat, repl in rules_:
        for m in pat.finditer(text):
            if name == 'e-mail' and SAFE_EMAIL.search(m.group(0)):
                continue
            line = text.count('\n', 0, m.start()) + 1
            found.append((line, name, m.group(0), repl is not None))
        if fix and repl is not None:
            if name == 'e-mail':
                text = pat.sub(lambda m: m.group(0) if SAFE_EMAIL.search(m.group(0)) else repl, text)
            else:
                text = pat.sub(repl, text)
    return text, found


def scan_bytes(data, terms):
    hits = []
    for t in (t for t in terms if len(t) >= 6):  # short words match random compressed bytes
        for enc in ('utf-8', 'utf-16-le'):
            if t and re.search(re.escape(t.encode(enc)), data, re.I):
                hits.append(t)
                break
    return hits


def files_to_check(args):
    if args:
        return [(p, None) for p in args]
    if '--staged' in sys.argv:
        out = subprocess.run(['git', 'diff', '--cached', '--name-only', '--diff-filter=ACMR', '-z'],
                             capture_output=True).stdout.decode().split('\0')
        return [(p, 'staged') for p in out if p]
    out = subprocess.run(['git', 'ls-files', '-z', '--cached', '--others', '--exclude-standard'],
                         capture_output=True).stdout.decode().split('\0')
    return [(p, None) for p in out if p and os.path.isfile(p)]


def main():
    fix = '--fix' in sys.argv
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    rules_, terms = rules()
    problems = warnings = 0
    for path, mode in files_to_check(args):
        data = (subprocess.run(['git', 'show', ':' + path], capture_output=True).stdout
                if mode == 'staged' else open(path, 'rb').read())
        ext = os.path.splitext(path)[1].lower()
        if ext in BINARY_BLOCK or b'\0' in data[:8192]:
            hits = scan_bytes(data, terms)
            if ext in BINARY_BLOCK:
                print(f'{path}: binary dump/recording/save: keep it out of the repo'); problems += 1
            elif hits:
                print(f'{path}: contains {", ".join(sorted(set(hits)))} (binary, mask it by hand)'); problems += 1
            elif ext in IMAGE:
                print(f'{path}: image: check by eye for names, overlays, notifications'); warnings += 1
            continue
        text = data.decode('utf-8', 'surrogateescape')
        new, found = scan_text(text, rules_, fix)
        for line, name, what, fixable in found:
            left = not (fix and fixable)
            print(f'{path}:{line}: {name}: {what!r}' + ('' if left else ' -> masked'))
            problems += left
        if fix and new != text and mode is None:
            with open(path, 'wb') as f:
                f.write(new.encode('utf-8', 'surrogateescape'))
    email = run('git', 'config', 'user.email')
    if email and not SAFE_EMAIL.search(email):
        print(f'git user.email is {email!r}: commits will publish it (use your GitHub no-reply address)')
        warnings += 1
    print(f'{problems} problem(s), {warnings} warning(s)', file=sys.stderr)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
