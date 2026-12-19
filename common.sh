# Shared paths and helpers for the Anno 117 scripts. The other scripts source this file.
# To use another bottle, prefix any command: BOTTLE="My Bottle" ./setup.sh
BOTTLE="${BOTTLE:-Ubisoft Connect-2}"
CX=/Applications/CrossOver.app/Contents/SharedSupport/CrossOver
WINE="$CX/bin/wine"
GPTK="$CX/lib64/apple_gptk"
B="$HOME/Library/Application Support/CrossOver/Bottles/$BOTTLE"
CONF="$B/cxbottle.conf"
SYS="$B/drive_c/windows/system32"
SYS32BIT="$B/drive_c/windows/syswow64"   # system32 as 32-bit programs such as Ubisoft Connect see it
UBI='C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher'
GAME="$B/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Anno 117 - Pax Romana/Bin/Win64"
BK="$HOME/anno117-shim-backup"
LOG="$B/drive_c/windows/temp/ags_shim_own.log"
DOCS="$HOME/Documents/Anno 117 - Pax Romana"
ENGINE_INI="$DOCS/config/engine.ini"
UBI_SETTINGS="$B/drive_c/users/crossover/AppData/Local/Ubisoft Game Launcher/settings.yaml"
UBI_CRASHES="$B/drive_c/ProgramData/Ubisoft/Ubisoft Game Launcher/crashes"

# Environment variables the game needs; install.sh always sets these values.
REQUIRED_ENV=(
  'ROSETTA_ADVERTISE_AVX=1'   # the game crashes (c0000409) without AVX
  'D3DM_VENDOR_ID=0x10DE'     # report an NVIDIA GPU so Streamline loads (required since game update 3.0)
  'D3DM_ENABLE_METALFX=1'     # GPTK 4 MetalFX bridge
)
# Recommended defaults; install.sh adds them only if missing, so ./options.sh choices stick.
DEFAULT_ENV=(
  'WINEMSYNC=1'               # MSync: cheaper thread synchronisation in Wine
)

# SHA-256 of Game Porting Toolkit images this setup was tested with (Apple doesn't sign the .dmg).
GPTK_KNOWN_SHA256=(
  32ce206597e392267574a6c423ef80b9eab8b3c710d8957f011d2b106393b87b   # Game_Porting_Toolkit_4.0_beta_3.dmg
)

# Windows processes of Ubisoft Connect and the game, matched on their .exe path so that
# no macOS program with "Anno117" in its arguments is ever touched.
UBI_PROCS='^[A-Za-z]:[\\/].*(upc|UplayWebCore|UplayService|UbisoftGameLauncher(64)?|UbisoftConnect|Anno117)\.exe'
GAME_PROC='^[A-Za-z]:[\\/].*Anno117\.exe'

wine_bottle()   { "$WINE" --bottle "$BOTTLE" "$@"; }
game_running()  { pgrep -f "$GAME_PROC" >/dev/null 2>&1; }
ubi_running()   { pgrep -f "$UBI_PROCS" >/dev/null 2>&1; }
# Every Wine process (Windows programs and the wineserver) with files open inside this bottle.
bottle_pids() {
  local p; for p in $(pgrep -f '^([A-Za-z]:[\\/]|.*/wineserver)' 2>/dev/null); do
    lsof -p "$p" 2>/dev/null | grep -qF "$B/" && print -r -- "$p"
  done
  return 0   # an empty list is not an error (matters under set -e)
}
bottle_running() { [[ -n "$(bottle_pids)" ]]; }

# Ask the launcher and the game to quit, then force whatever is still running after $1 s (default 10).
stop_ubisoft() {
  local t=${1:-10}
  pkill -TERM -f "$UBI_PROCS" 2>/dev/null || return 0
  while (( t-- > 0 )) && ubi_running; do sleep 1; done
  pkill -KILL -f "$UBI_PROCS" 2>/dev/null || true
}

# Stop everything in this bottle, Wine server included (needed after switching MSync on or off).
# Also clears helper processes left behind when a server was killed earlier.
stop_bottle() {
  stop_ubisoft "${1:-10}"
  WINEPREFIX="$B" "$CX/bin/wineserver" -k 2>/dev/null || true
  local t=10 left
  while (( t-- > 0 )); do left=($(bottle_pids)); (( ${#left} )) || return 0; sleep 1; done
  kill -TERM $left 2>/dev/null; sleep 2
  left=($(bottle_pids)); (( ${#left} )) && kill -KILL $left 2>/dev/null
  return 0
}

d3dmetal_version() {
  defaults read "$GPTK/external/D3DMetal.framework/Versions/A/Resources/Info.plist" CFBundleShortVersionString 2>/dev/null || echo "?"
}
major() { local v="${1%%.*}"; [[ "$v" == <-> ]] && print -r -- "$v" || print 0; }
is_proxy() { [[ -f "$1" ]] && grep -q "ags_shim_own" "$1"; }
is_icu_shim() { [[ -f "$1" ]] && grep -q "anno_icu_shim" "$1"; }

# Read and write "NAME" = "VALUE" lines in cxbottle.conf [EnvironmentVariables].
# Names and values reach perl through the environment, never as code.
env_get() { NAME="$1" perl -ne 'print "$1\n" and exit if /^"\Q$ENV{NAME}\E" = "(.*)"$/' "$CONF"; }
env_set() {
  grep -q '^\[EnvironmentVariables\]' "$CONF" || printf '\n[EnvironmentVariables]\n' >> "$CONF"
  if grep -qF "\"$1\" = " "$CONF"; then
    NAME="$1" VALUE="$2" perl -i -pe 's/^"\Q$ENV{NAME}\E" = ".*"$/"$ENV{NAME}" = "$ENV{VALUE}"/' "$CONF"
  else
    NAME="$1" VALUE="$2" perl -i -pe 's/^\[EnvironmentVariables\]\n/$&"$ENV{NAME}" = "$ENV{VALUE}"\n/' "$CONF"
  fi
}
env_unset() { NAME="$1" perl -i -ne 'print unless /^"\Q$ENV{NAME}\E" = /' "$CONF"; }
# Read and write a true/false setting in Ubisoft Connect's settings.yaml ("  offline: false").
# Connect rewrites this file when it quits, so write it only while Connect is closed.
ubi_get() { [[ -f "$UBI_SETTINGS" ]] && KEY="$1" perl -ne 'print "$1\n" and exit if /^\s+\Q$ENV{KEY}\E:\s*(true|false)\s*$/' "$UBI_SETTINGS"; }
ubi_set() {
  [[ -f "$UBI_SETTINGS" ]] || { echo "Ubisoft Connect settings not found (start Ubisoft Connect once): $UBI_SETTINGS" >&2; return 1; }
  [[ -n "$(ubi_get "$1")" ]] || { echo "setting '$1' not found in $UBI_SETTINGS" >&2; return 1; }
  mkdir -p "$BK"; [[ -f "$BK/settings.yaml.orig" ]] || cp -p "$UBI_SETTINGS" "$BK/settings.yaml.orig"
  KEY="$1" VALUE="$2" perl -i -pe 's/^(\s+\Q$ENV{KEY}\E:\s*)(true|false)(\s*)$/$1$ENV{VALUE}$3/' "$UBI_SETTINGS"
}
# True when Ubisoft Connect (upc.exe) wrote a crash report after the game last wrote its log,
# i.e. Connect crashed before the game could start.
connect_crashed_last() {
  local crash=($UBI_CRASHES/upc.exe_*.breport(Nom[1])) glog=($DOCS/log/*.log(Nom[1]))
  (( ${#crash} )) || return 1
  (( ${#glog} )) || return 0
  [[ "${crash[1]}" -nt "${glog[1]}" ]]
}
backup_conf() { mkdir -p "$BK"; [[ -f "$BK/cxbottle.conf.orig" ]] || cp "$CONF" "$BK/cxbottle.conf.orig"; }

low_power_mode() { [[ "$(pmset -g 2>/dev/null | awk '/lowpowermode/ {print $2}')" == 1 ]]; }
