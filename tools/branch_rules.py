#!/usr/bin/env python3
"""Keep this repository's branch and merge rules in a file: .github/branch-rules.json

GitHub doesn't read that file by itself. This script compares it with GitHub, or applies it:

  python3 -I tools/branch_rules.py            show what differs; changes nothing
  python3 -I tools/branch_rules.py --apply    make GitHub match the file

To change a rule, edit the file, merge it, then run --apply. Needs the GitHub CLI (gh), signed
in as an admin of the repository. The rules in the file:

  - main changes only through a pull request. No approval is needed, because GitHub doesn't
    let you approve your own; raise required_approving_review_count when others join.
  - Every review conversation is resolved before merging.
  - Pull requests are squashed into one commit, and their branch is deleted afterwards.
  - Nobody, admins included, can delete main or force-push to it. In an emergency, set
    "enforcement" to "disabled" and apply.

Exit status: 0 when GitHub matches the file, 1 when it differs, 2 on an error.
"""
import json, os, subprocess, sys

FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '.github', 'branch-rules.json')


def gh(path, method='GET', body=None):
    """Call the GitHub API. {owner}/{repo} is filled in by gh from this folder's remote."""
    cmd = ['gh', 'api', '-X', method, 'repos/{owner}/{repo}' + path]
    if body is not None:
        cmd += ['--input', '-']
    try:
        p = subprocess.run(cmd, input=json.dumps(body) if body is not None else None,
                           capture_output=True, text=True, cwd=os.path.dirname(FILE))
    except FileNotFoundError:
        fail('The GitHub CLI is missing. Install it with: brew install gh')
    if p.returncode:
        fail('GitHub refused %s %s: %s' % (method, path or '/', p.stderr.strip().split('\n')[0]))
    return json.loads(p.stdout)


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(2)


def differences(want, have, where):
    """List where `have` differs from `want`. Keys that only GitHub has (ids, dates) are ignored."""
    if isinstance(want, dict) and isinstance(have, dict):
        return [d for k in want for d in differences(want[k], have.get(k), where + [k])]
    if where[-1] == 'rules' and isinstance(have, list):
        w, h = ({r['type']: r for r in rules} for rules in (want, have))
        return ([d for t in w for d in (differences(w[t], h[t], where + [t]) if t in h
                                        else ['%s: missing on GitHub' % ' > '.join(where + [t])])]
                + ['%s: only on GitHub' % ' > '.join(where + [t]) for t in h if t not in w])
    if isinstance(want, list) and isinstance(have, list):
        order = lambda items: sorted(json.dumps(i, sort_keys=True) for i in items)
        same = order(want) == order(have)
    else:
        same = want == have
    return [] if same else ['%s: file %s, GitHub %s' % (' > '.join(where), json.dumps(want), json.dumps(have))]


def compare(rules):
    """Returns the differences and the id of the ruleset on GitHub (None if there is none)."""
    diff = differences(rules['settings'], gh(''), ['settings'])
    name = rules['ruleset']['name']
    found = [r['id'] for r in gh('/rulesets?includes_parents=false&per_page=100') if r['name'] == name]
    if not found:
        return diff + ['ruleset "%s": missing on GitHub' % name], None
    return diff + differences(rules['ruleset'], gh('/rulesets/%d' % found[0]), ['ruleset']), found[0]


def main():
    if sys.argv[1:] not in ([], ['--apply']):
        fail('usage: python3 -I tools/branch_rules.py [--apply]')
    with open(FILE) as f:
        rules = json.load(f)
    diff, ruleset_id = compare(rules)
    for d in diff:
        print('  ' + d)
    if not diff:
        print('GitHub matches .github/branch-rules.json.')
        return 0
    if '--apply' not in sys.argv:
        print('GitHub differs from .github/branch-rules.json. Apply the file with --apply.')
        return 1
    # Check GitHub's replies: reading the settings again right away can still return the old ones.
    repo = gh('', 'PATCH', rules['settings'])
    if ruleset_id is None:
        ruleset = gh('/rulesets', 'POST', rules['ruleset'])
    else:
        ruleset = gh('/rulesets/%d' % ruleset_id, 'PUT', rules['ruleset'])
    diff = differences(rules['settings'], repo, ['settings']) + differences(rules['ruleset'], ruleset, ['ruleset'])
    for d in diff:
        print('  still different: ' + d)
    print('Applied, but not everything took effect.' if diff else 'Applied. GitHub now matches the file.')
    return 1 if diff else 0


if __name__ == '__main__':
    sys.exit(main())
