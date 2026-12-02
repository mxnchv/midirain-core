#!/bin/sh
# Builds the simulator: sim/out/{index.html,midirain.wasm,fonts/}. Needs WASI SDK 27+ ($WASI_SDK).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
WASI_SDK=${WASI_SDK:-"$root/../tools/wasi-sdk-27.0-arm64-macos"}
[ -x "$WASI_SDK/bin/clang" ] || { echo "WASI SDK not found at $WASI_SDK (set WASI_SDK)" >&2; exit 1; }
out="$here/out"
mkdir -p "$out/fonts"
"$WASI_SDK/bin/clang" --sysroot="$WASI_SDK/share/wasi-sysroot" -mexec-model=reactor \
    -std=c11 -O2 -Wall -Wextra -Werror -Wconversion \
    -I"$root/include" -I"$root/src" \
    "$root"/src/*.c "$here/sim.c" \
    -Wl,--strip-all -o "$out/midirain.wasm"
cp "$here/index.html" "$out/index.html"
cp "$root"/tools/fonts/Jost-*.ttf "$root/licenses/Jost-OFL.txt" "$out/fonts/"
echo "built $out (serve it: cd $out && python3 -m http.server 8000)"
