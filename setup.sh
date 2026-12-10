#!/bin/zsh
# One command for a fresh setup and for repairs after any game or CrossOver update:
# installs D3DMetal 4 if CrossOver doesn't have it, runs install.sh, then shows the health check.
set -euo pipefail
HERE="${0:A:h}"; source "$HERE/common.sh"
if game_running; then echo "Close Anno 117 first."; exit 1; fi
if (( $(major "$(d3dmetal_version)") < 4 )); then
  stop_bottle
  "$HERE/swap-d3dmetal.sh"
fi
"$HERE/install.sh"
echo
"$HERE/check.sh"
