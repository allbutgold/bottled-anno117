#!/bin/zsh
# Removes this setup.
#   ./uninstall.sh          put the game's original amd_ags_x64.dll back
#   ./uninstall.sh --all    also remove icu.dll and the bottle environment variables this setup added
#                           and put CrossOver's own D3DMetal back
# GameInput.dll and Retina mode stay: the game needs the first, the second is harmless.
set -euo pipefail
HERE="${0:A:h}"; source "$HERE/common.sh"
case "${1:-}" in --all) ALL=1 ;; "") ALL=0 ;; *) echo "usage: ./uninstall.sh [--all]"; exit 1 ;; esac
if game_running; then echo "Close Anno 117 first."; exit 1; fi

if [[ -f "$GAME/amd_ags_orig.dll" ]] && is_proxy "$GAME/amd_ags_x64.dll"; then
  mv -f "$GAME/amd_ags_orig.dll" "$GAME/amd_ags_x64.dll"; echo "original AGS restored"
else
  echo "proxy not installed"
fi

if (( ALL )); then
  stop_bottle
  if is_icu_shim "$SYS32BIT/icu.dll"; then rm -f "$SYS32BIT/icu.dll"; echo "removed icu.dll"; fi
  for kv in "${REQUIRED_ENV[@]}" "${DEFAULT_ENV[@]}" ANNO_SHIM_DEBUG= ANNO_SHIM_NOCLIP= ANNO_SHIM_KEEPDIALOG= ANNO_SHIM_HDR= D3DM_MTL4= ANNO_CONNECT_OFFLINE=; do
    [[ -n "$(env_get "${kv%%=*}")" ]] && { env_unset "${kv%%=*}"; echo "removed ${kv%%=*}"; }
  done
  "$HERE/swap-d3dmetal.sh" restore
fi
