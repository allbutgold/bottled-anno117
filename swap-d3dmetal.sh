#!/bin/zsh
# Puts Apple's D3DMetal 4 (from the Game Porting Toolkit) into CrossOver. Needed again after every
# CrossOver update; ./setup.sh runs it when needed.
#   ./swap-d3dmetal.sh            install from the newest Game_Porting_Toolkit*.dmg in ~/Downloads
#                                 (or the file in $GPTK_DMG)
#   ./swap-d3dmetal.sh restore    put CrossOver's own D3DMetal back
# Options: --yes    accept a .dmg whose checksum this setup doesn't know yet
#          --force  install even if it is older than what CrossOver has
set -euo pipefail
source "${0:A:h}/common.sh"
BKD="$BK/d3dmetal-crossover"
[[ -d "$BKD" || ! -d "$BK/d3dmetal-2.1" ]] || mv "$BK/d3dmetal-2.1" "$BKD"   # old backup name
MODE=install YES=0 FORCE=0
for a in "$@"; do
  case "$a" in restore) MODE=restore ;; --yes) YES=1 ;; --force) FORCE=1 ;;
    *) echo "usage: ./swap-d3dmetal.sh [restore] [--yes] [--force]"; exit 1 ;; esac
done

if pgrep -f "wineserver" >/dev/null 2>&1; then
  echo "Quit Ubisoft Connect, the game and every other CrossOver program first (./launch.sh stop closes this bottle)."
  exit 1
fi

if [[ $MODE == restore ]]; then
  [[ -d "$BKD/wine" ]] || { echo "No backup in $BKD"; exit 1; }
  rm -rf "$GPTK/external/D3DMetal.framework" "$GPTK/external/libd3dshared.dylib" "$GPTK/wine"
  cp -Rp "$BKD/D3DMetal.framework" "$BKD/libd3dshared.dylib" "$GPTK/external/"
  cp -Rp "$BKD/wine" "$GPTK/wine"
  rm -f "$SYS/nvngx.dll" "$SYS/nvapi64.dll"
  echo "Restored CrossOver's D3DMetal $(d3dmetal_version)."; exit 0
fi

DMG="${GPTK_DMG:-}"
if [[ -z "$DMG" ]]; then
  dmgs=($HOME/Downloads/Game_Porting_Toolkit*.dmg(N.om))   # newest first
  DMG="${dmgs[1]-}"
fi
[[ -f "$DMG" ]] || { echo "Download the Game Porting Toolkit (4.0 beta 3 or newer) from developer.apple.com/games/game-porting-toolkit into ~/Downloads first."; exit 1; }
echo "Using $DMG"

# Apple doesn't sign the .dmg, so compare its checksum with the images this setup was tested with.
sum=$(shasum -a 256 "$DMG" | cut -d' ' -f1)
if (( ! ${GPTK_KNOWN_SHA256[(Ie)$sum]} )); then
  echo "This image's SHA-256 ($sum) isn't one this setup was tested with."
  echo "That's expected for a newer toolkit version. Only continue if you downloaded it from developer.apple.com yourself."
  if (( ! YES )); then
    if [[ -t 0 ]] && read -q "?Continue? [y/N] "; then echo; else echo; echo "Stopped. Nothing was changed."; exit 1; fi
  fi
fi

M1=$(mktemp -d); M2=$(mktemp -d)
cleanup() { hdiutil detach "$M2" -quiet 2>/dev/null || true; hdiutil detach "$M1" -quiet 2>/dev/null || true; rmdir "$M1" "$M2" 2>/dev/null || true; }
trap cleanup EXIT

hdiutil attach -nobrowse -readonly -mountpoint "$M1" "$DMG" >/dev/null
INNER=$(ls "$M1" | grep -i "^Evaluation environment.*\.dmg$" | head -1)
[[ -n "$INNER" ]] || { echo "Unexpected .dmg layout: no 'Evaluation environment…dmg' inside. Nothing was changed."; exit 1; }
hdiutil attach -nobrowse -readonly -mountpoint "$M2" "$M1/$INNER" >/dev/null
R="$M2/redist/lib"
NEW=$(defaults read "$R/external/D3DMetal.framework/Versions/A/Resources/Info.plist" CFBundleShortVersionString)
CUR=$(d3dmetal_version)
if [[ "$CUR" == "$NEW" ]]; then echo "D3DMetal $NEW is already installed."; exit 0; fi
if (( $(major "$CUR") > $(major "$NEW") && ! FORCE )); then
  echo "CrossOver already has D3DMetal $CUR, newer than $NEW in this image. Nothing changed (use --force to install anyway)."
  exit 0
fi

# What's installed now is CrossOver's own copy (first run, or a CrossOver update put it back): back it up.
rm -rf "$BKD"; mkdir -p "$BKD"
cp -Rp "$GPTK/external/D3DMetal.framework" "$GPTK/external/libd3dshared.dylib" "$GPTK/wine" "$BKD/"
echo "Backed up CrossOver's D3DMetal $CUR to $BKD"

rm -rf "$GPTK/external/D3DMetal.framework" "$GPTK/external/libd3dshared.dylib" "$GPTK/wine/x86_64-unix" "$GPTK/wine/x86_64-windows"
cp -Rp "$R/external/D3DMetal.framework" "$R/external/libd3dshared.dylib" "$GPTK/external/"
cp -Rp "$R/wine/x86_64-unix" "$R/wine/x86_64-windows" "$GPTK/wine/"
# MetalFX/DLSS bridge per Apple's Read Me: nvngx naming + copies in the bottle's system32
if [[ -f "$GPTK/wine/x86_64-unix/nvngx-on-metalfx.so" ]]; then
  cp -p "$GPTK/wine/x86_64-unix/nvngx-on-metalfx.so" "$GPTK/wine/x86_64-unix/nvngx.so"
  cp -p "$GPTK/wine/x86_64-windows/nvngx-on-metalfx.dll" "$GPTK/wine/x86_64-windows/nvngx.dll"
  cp -p "$GPTK/wine/x86_64-windows/nvngx.dll" "$GPTK/wine/x86_64-windows/nvapi64.dll" "$SYS/"
fi
# Copies of Apple's files carry the download quarantine flag; clear it only on the folder we replaced.
xattr -dr com.apple.quarantine "$GPTK" 2>/dev/null || true
echo "D3DMetal now: $(d3dmetal_version)"
