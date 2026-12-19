#!/bin/zsh
# Rebuild amd_ags_x64.dll (64-bit, for the game) and icu.dll (32-bit, for Ubisoft Connect).
# Needs the MinGW cross-compiler: brew install mingw-w64
set -euo pipefail; cd "${0:A:h}"
CC=x86_64-w64-mingw32-gcc; CC32=i686-w64-mingw32-gcc
command -v $CC >/dev/null && command -v $CC32 >/dev/null || { echo "The MinGW compiler is missing. Install it with: brew install mingw-w64"; exit 1; }
# -Wl flags: ASLR (dynamicbase, high-entropy-va) and DEP (nxcompat); no timestamp, so the same source always
# gives the same file and check.sh can compare it with the installed one
$CC -O2 -Wall -Wextra -Wno-unused-parameter -Wno-cast-function-type -shared -s \
  -Wl,--dynamicbase,--nxcompat,--high-entropy-va,--no-insert-timestamp \
  -o amd_ags_x64.dll ags_proxy.c ags_proxy.def -ldxguid -static-libgcc
echo "built amd_ags_x64.dll"
$CC32 -O2 -Wall -Wextra -shared -s -Wl,--dynamicbase,--nxcompat,--no-insert-timestamp \
  -o icu.dll icu_shim.c icu_shim.def -static-libgcc
echo "built icu.dll"
