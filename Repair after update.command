#!/bin/zsh
# Double-click in Finder after a game or CrossOver update, or for the first setup.
# Quit the game and Ubisoft Connect first.
"${0:A:h}/setup.sh"
echo
read -k1 -s "?Press any key to close this window."
