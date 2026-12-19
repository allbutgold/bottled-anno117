#!/bin/zsh
# Read-only health check: shows whether every piece of the setup is in place and how to fix
# what isn't. Run it after any game or CrossOver update. Changes nothing.
HERE="${0:A:h}"; source "$HERE/common.sh"
FIXES=0
ok()   { printf "\033[32mOK\033[0m    %s\n" "$1"; }
bad()  { printf "\033[31mFIX\033[0m   %s\n" "$1"; FIXES=$((FIXES + 1)); }
warn() { printf "\033[33mNOTE\033[0m  %s\n" "$1"; }
info() { printf "      %s\n" "$1"; }

[[ -d "$B" ]] && ok "bottle: $BOTTLE" || { bad "bottle not found: $B"; exit 1; }
v=$(d3dmetal_version)
(( $(major "$v") >= 4 )) && ok "D3DMetal $v" || bad "D3DMetal $v in CrossOver (needs 4 or newer) -> ./setup.sh"
[[ -f "$GPTK/wine/x86_64-windows/nvngx.dll" && -f "$SYS/nvngx.dll" && -f "$SYS/nvapi64.dll" ]] \
  && ok "nvngx/nvapi64 bridge" || bad "nvngx/nvapi64 missing -> ./setup.sh"
if is_proxy "$GAME/amd_ags_x64.dll"; then
  if [[ -f "$HERE/amd_ags_x64.dll" ]] && ! cmp -s "$HERE/amd_ags_x64.dll" "$GAME/amd_ags_x64.dll"; then
    bad "installed proxy DLL is older than this folder's -> ./install.sh"
  else ok "proxy DLL installed"; fi
else bad "proxy DLL missing (game update?) -> ./setup.sh"; fi
[[ -f "$GAME/amd_ags_orig.dll" ]] && ok "original AGS kept as amd_ags_orig.dll" || bad "amd_ags_orig.dll missing -> ./setup.sh"
[[ -f "$SYS/GameInput.dll" ]] && ok "GameInput.dll" || bad "GameInput.dll missing -> ./setup.sh"
if is_icu_shim "$SYS32BIT/icu.dll" && [[ -f "$HERE/icu.dll" ]] && ! cmp -s "$HERE/icu.dll" "$SYS32BIT/icu.dll"; then
  bad "installed icu.dll differs from this folder's -> ./install.sh"
elif [[ -f "$SYS32BIT/icu.dll" ]]; then ok "icu.dll for Ubisoft Connect"
else bad "icu.dll missing: Ubisoft Connect crashes when it starts the game -> ./setup.sh"; fi
for kv in "${REQUIRED_ENV[@]}"; do
  [[ "$(env_get "${kv%%=*}")" == "${kv#*=}" ]] && ok "${kv%%=*}=${kv#*=}" || bad "${kv%%=*} not set -> ./setup.sh"
done
grep -A3 -F '[Software\\Wine\\Mac Driver]' "$B/user.reg" 2>/dev/null | grep -qi '"RetinaMode"="y"' \
  && ok "Retina mode" || bad "Retina mode off -> ./setup.sh"

echo
info "options (./options.sh to change):"
"$HERE/options.sh" | sed '/^$/,$d' | cut -c1-26 | sed 's/^/        /'
if connect_crashed_last; then
  warn "Ubisoft Connect crashed at the last launch, before the game started (see Troubleshooting in README.md)."
fi
low_power_mode && warn "Low Power Mode is on: the game runs slower (System Settings > Battery)."
dmgs=($HOME/Downloads/Game_Porting_Toolkit*.dmg(N))
(( ${#dmgs} )) || warn "No Game Porting Toolkit .dmg in Downloads. Keep it there: a CrossOver update needs it again."

if [[ -f "$ENGINE_INI" ]]; then
  python3 -I -c 'import json,sys; w=json.load(open(sys.argv[1]))["Window"]; print("      window: %sx%s at y=%s, %s" % (w["ScreenXSize"], w["ScreenYSize"], w["ScreenYPos"], ("max %s fps" % w["MaxFPS"]) if w.get("EnableMaxFps") else "no fps cap"))' "$ENGINE_INI" 2>/dev/null
fi
csv="$DOCS/benchmarks/benchmark.csv"
if [[ -f "$csv" ]]; then
  awk -F';' '{v[$1]=$2} END {printf "      last benchmark (%s): %s fps average, %s fps low, logic %s/s, GPU-bound %s\n", v["Date"], v["AverageFPS"], v["Low5FPS"], v["AverageLogicFPS"], v["GPUBound"]}' "$csv"
fi
game_running && info "the game is running"
info "logs: $LOG"
info "      $DOCS/log/"
echo
(( FIXES == 0 )) && echo "All good." || echo "$FIXES thing(s) to fix: running ./setup.sh fixes all of them."
exit 0
