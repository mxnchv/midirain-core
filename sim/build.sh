#!/bin/sh
# Builds the simulator: sim/out/{index.html,midirain.wasm,fonts/}. Needs a WASI SDK 27 install: set WASI_SDK to it (the sibling-folder default is a convenience).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
WASI_SDK=${WASI_SDK:-"$root/../tools/wasi-sdk-27.0-arm64-macos"}
[ -x "$WASI_SDK/bin/clang" ] || { echo "WASI SDK not found at $WASI_SDK (set WASI_SDK)" >&2; exit 1; }
out="$here/out"
mkdir -p "$out/fonts"
cc() { "$WASI_SDK/bin/clang" --sysroot="$WASI_SDK/share/wasi-sysroot" \
    -std=c11 -O2 -Wall -Wextra -Werror -Wconversion "$@"; }
# sim.c sees only the public header (the porting example); the core sources also see src/.
cc -I"$root/include" -c "$here/sim.c" -o "$out/sim.o"
cc -mexec-model=reactor -I"$root/include" -I"$root/src" "$root"/src/*.c "$out/sim.o" \
    -Wl,--strip-all -o "$out/midirain.wasm"
rm -f "$out/sim.o"
cp "$here/index.html" "$out/index.html"
cp "$root"/tools/fonts/Jost-*.ttf "$root/licenses/Jost-OFL.txt" "$out/fonts/"
echo "built $out (serve it: cd $out && python3 -m http.server 8000)"
