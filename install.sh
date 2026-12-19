#!/bin/zsh
# Installs everything Anno 117 needs in the bottle. Safe to rerun, e.g. after a game update.
#   1. the AGS proxy DLL (builds it first if the source is newer)
#   2. GameInput.dll in system32
#   3. icu.dll in syswow64, so Ubisoft Connect does not crash when it starts a game
#   4. environment variables in cxbottle.conf
#   5. Retina mode in the Wine Mac driver
set -euo pipefail
HERE="${0:A:h}"; source "$HERE/common.sh"

[[ -d "$B" ]] || { echo "Bottle not found: $B"; exit 1; }
[[ -f "$GAME/amd_ags_x64.dll" ]] || { echo "Anno 117 not found at: $GAME"; exit 1; }
if game_running; then echo "Close Anno 117 first."; exit 1; fi
mkdir -p "$BK"

needs_build() { [[ ! -f "$HERE/$1" || "$HERE/$2.c" -nt "$HERE/$1" || "$HERE/$2.def" -nt "$HERE/$1" ]]; }
if needs_build amd_ags_x64.dll ags_proxy || needs_build icu.dll icu_shim; then "$HERE/build.sh"; fi

# 1. AGS proxy
if is_proxy "$GAME/amd_ags_x64.dll"; then
  cmp -s "$HERE/amd_ags_x64.dll" "$GAME/amd_ags_x64.dll" && echo "proxy DLL up to date" || echo "proxy DLL updated"
else
  # the file is the game's own AGS (fresh install, or a game update replaced the proxy)
  cp -f "$GAME/amd_ags_x64.dll" "$BK/amd_ags_x64.original.$(date +%Y%m%d-%H%M%S).dll"
  cp -f "$GAME/amd_ags_x64.dll" "$GAME/amd_ags_orig.dll"
  echo "proxy DLL installed; the game's original is kept as amd_ags_orig.dll (backup in $BK)"
fi
cp -f "$HERE/amd_ags_x64.dll" "$GAME/amd_ags_x64.dll"

# 2. GameInput.dll: the game imports it, but the redist only installs GameInputRedist.dll
if [[ ! -f "$SYS/GameInput.dll" ]]; then
  if [[ -f "$SYS/GameInputRedist.dll" ]]; then
    cp "$SYS/GameInputRedist.dll" "$SYS/GameInput.dll"; echo "added system32/GameInput.dll"
  else
    echo "WARNING: GameInputRedist.dll missing. Install GameInputRedist.msi from the game folder into the bottle, then rerun."
  fi
fi

# 3. icu.dll: Wine 10 has none, and Ubisoft Connect crashes without it. A real icu.dll is left alone.
ICU="$SYS32BIT/icu.dll"
if [[ -f "$ICU" ]] && ! is_icu_shim "$ICU"; then
  echo "syswow64/icu.dll is already there (not ours), left as it is"
elif cmp -s "$HERE/icu.dll" "$ICU"; then
  echo "icu.dll up to date"
else
  # Connect keeps the DLL loaded, so replace the file instead of writing into it
  cp -f "$HERE/icu.dll" "$ICU.new" && mv -f "$ICU.new" "$ICU"; echo "icu.dll installed (restart Ubisoft Connect if it is open)"
fi

# 4. Environment variables (backup of the original file first)
backup_conf
msync_before="$(env_get WINEMSYNC)"
for kv in "${REQUIRED_ENV[@]}"; do
  [[ "$(env_get "${kv%%=*}")" == "${kv#*=}" ]] || { env_set "${kv%%=*}" "${kv#*=}"; echo "set ${kv%%=*}=${kv#*=}"; }
done
for kv in "${DEFAULT_ENV[@]}"; do
  [[ -n "$(env_get "${kv%%=*}")" ]] || { env_set "${kv%%=*}" "${kv#*=}"; echo "set ${kv%%=*}=${kv#*=} (change with ./options.sh)"; }
done
# A Wine server started without MSync can't serve programs started with it: restart the bottle.
if [[ "$(env_get WINEMSYNC)" != "$msync_before" ]] && bottle_running; then
  echo "restarting the bottle so the MSync change takes effect"; stop_bottle
fi

# 5. Retina mode: full 3024x1964 instead of the scaled 1512x982
if grep -A3 -F '[Software\\Wine\\Mac Driver]' "$B/user.reg" 2>/dev/null | grep -qi '"RetinaMode"="y"'; then
  echo "Retina mode already on"
elif wine_bottle reg add 'HKCU\Software\Wine\Mac Driver' /v RetinaMode /d y /f >/dev/null 2>&1; then
  echo "Retina mode on"
else
  echo "WARNING: could not turn on Retina mode"
fi

v=$(d3dmetal_version)
(( $(major "$v") >= 4 )) && echo "done." || echo "done, but CrossOver has D3DMetal $v. Run ./swap-d3dmetal.sh (or ./setup.sh) to install version 4."
