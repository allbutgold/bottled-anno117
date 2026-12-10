#!/bin/zsh
# Rebuild amd_ags_x64.dll from ags_proxy.c. Needs the MinGW cross-compiler: brew install mingw-w64
set -euo pipefail; cd "${0:A:h}"
CC=x86_64-w64-mingw32-gcc
command -v $CC >/dev/null || { echo "The MinGW compiler is missing. Install it with: brew install mingw-w64"; exit 1; }
# -Wl flags: ASLR (dynamicbase, high-entropy-va) and DEP (nxcompat)
$CC -O2 -Wall -Wextra -Wno-unused-parameter -Wno-cast-function-type -shared -s \
  -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
  -o amd_ags_x64.dll ags_proxy.c ags_proxy.def -ldxguid -static-libgcc
echo "built amd_ags_x64.dll"
