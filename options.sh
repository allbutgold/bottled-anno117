#!/bin/zsh
# Turn optional settings on or off. Changes apply the next time the game starts.
#   ./options.sh              list the options and their current state
#   ./options.sh msync off    turn an option off (or on)
set -euo pipefail
source "${0:A:h}/common.sh"

# VAR: a variable in the bottle's cxbottle.conf. UBI: a setting in Ubisoft Connect's settings.yaml.
typeset -A VAR UBI DESC DEF
ORDER=(msync metal4 noclip keepdialog debug offline cloudsaves)
VAR[msync]=WINEMSYNC;              DEF[msync]=off   # CrossOver's default; install.sh turns it on
DESC[msync]="MSync: cheaper thread synchronisation in Wine. Can raise the game's logic speed."
VAR[metal4]=D3DM_MTL4;             DEF[metal4]=off
(( $(major "$(sw_vers -productVersion)") >= 27 )) && DEF[metal4]=on   # D3DMetal's own default
DESC[metal4]="Experimental: D3DMetal's Metal 4 backend (default only from macOS 27). May be faster, may crash."
VAR[noclip]=ANNO_SHIM_NOCLIP;      DEF[noclip]=off
DESC[noclip]="Let the mouse pointer leave the game window (it can then reach the menu bar)."
VAR[keepdialog]=ANNO_SHIM_KEEPDIALOG; DEF[keepdialog]=off
DESC[keepdialog]="Show the 'Outdated graphics driver' dialog instead of clicking OK automatically."
VAR[debug]=ANNO_SHIM_DEBUG;        DEF[debug]=off
DESC[debug]="Log every frame the game shows (troubleshooting only; slightly slower)."
VAR[offline]=ANNO_CONNECT_OFFLINE; DEF[offline]=off   # read by launch.sh, not by Wine
DESC[offline]="Start Ubisoft Connect offline (launch.sh). Fixes Connect crashing before the game starts; no achievements or online features."
UBI[cloudsaves]=syncsavegames;     DEF[cloudsaves]=on
DESC[cloudsaves]="Ubisoft Connect cloud save sync."

state() {
  local v
  if [[ -n "${UBI[$1]-}" ]]; then
    v=$(ubi_get "${UBI[$1]}")
    case "$v" in true) print on;; false) print off;; *) print -r -- "${DEF[$1]} (default)";; esac
    return
  fi
  v=$(env_get "${VAR[$1]}")
  if [[ -z "$v" ]]; then print -r -- "${DEF[$1]} (default)"; elif [[ "$v" == 1 ]]; then print on; else print off; fi
}

if (( $# == 0 )); then
  for o in $ORDER; do printf "%-11s %-14s %s\n" "$o" "$(state $o)" "${DESC[$o]}"; done
  echo; echo "Change one with: ./options.sh NAME on|off"
  exit 0
fi

o="${1:-}"; want="${2:-}"
[[ ( -n "${VAR[$o]-}" || -n "${UBI[$o]-}" ) && "$want" == (on|off) ]] || { echo "usage: ./options.sh [${(j:|:)ORDER} on|off]"; exit 1; }
if game_running; then echo "Close Anno 117 first."; exit 1; fi

if [[ -n "${UBI[$o]-}" ]]; then
  # Connect saves its settings when it quits, which would undo the change, so close it first.
  if ubi_running; then stop_ubisoft; echo "(closed Ubisoft Connect so the change sticks)"; fi
  ubi_set "${UBI[$o]}" "$([[ $want == on ]] && echo true || echo false)"
else
  backup_conf
  env_set "${VAR[$o]}" "$([[ $want == on ]] && echo 1 || echo 0)"
  # MSync is decided when the bottle's Wine server starts, so a running one has to stop.
  if [[ $o == msync ]] && bottle_running; then stop_bottle; echo "(closed Ubisoft Connect so the change takes effect)"; fi
fi
echo "$o is now $want."
