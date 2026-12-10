#!/bin/zsh
# Starts Anno 117 through Ubisoft Connect.
#   ./launch.sh         start the game (first closes leftover launcher processes: a stale
#                       upc.exe silently swallows the start request)
#   ./launch.sh stop    close the game, Ubisoft Connect and the bottle's Wine processes.
#                       This forces them closed: quit the game from its menu first to keep progress.
set -euo pipefail
setopt no_bg_nice   # zsh would otherwise start the game at lower CPU priority (nice +5)
source "${0:A:h}/common.sh"
case "${1:-}" in
  stop|kill) stop_bottle; echo "Stopped everything in the bottle."; exit 0 ;;
  "") ;;
  *) echo "usage: ./launch.sh [stop]"; exit 1 ;;
esac
[[ -x "$WINE" ]] || { echo "CrossOver not found in /Applications."; exit 1; }
if game_running; then echo "Anno 117 is already running."; exit 0; fi
stop_ubisoft 5
# Connect's "offline" setting only lasts one start (Connect writes it back to false), so set it every time.
if [[ "$(env_get ANNO_CONNECT_OFFLINE)" == 1 ]]; then
  ubi_set offline true && echo "Ubisoft Connect starts offline (./options.sh offline off to change)."
fi
nohup "$WINE" --bottle "$BOTTLE" "$UBI\\UbisoftConnect.exe" "uplay://launch/921/0" >/dev/null 2>&1 &
echo "Starting Anno 117 through Ubisoft Connect. The game window appears in about a minute."
