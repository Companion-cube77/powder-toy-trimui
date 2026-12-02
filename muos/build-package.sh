#!/bin/bash
# Assemble PowderToy.muxapp from a finished TPT build.
# usage: build-package.sh <tpt-source-dir> <out-dir>
set -euo pipefail
SRC="$1"; OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
PKG="$OUT/PowderToy"
rm -rf "$PKG"; mkdir -p "$PKG/bin" "$PKG/lib" "$PKG/licenses"

cp "$HERE/package/PowderToy/mux_launch.sh" "$PKG/"
cp "$SRC/build/powder" "$PKG/bin/powder"
strip "$PKG/bin/powder" || true

# The input shim (no SDL linked; resolved from the firmware's libSDL2 at runtime).
gcc -O2 -fPIC -shared -Wall $(pkg-config --cflags sdl2) \
    "$HERE/tptpad.c" -o "$PKG/lib/libtptpad.so" -ldl -lm
strip --strip-unneeded "$PKG/lib/libtptpad.so"

# Sanity: TPT must use the *system* SDL2, otherwise the shim and the device GPU driver are bypassed.
ldd "$PKG/bin/powder" | grep -q 'libSDL2' || { echo "ERROR: powder does not link SDL2 dynamically"; exit 1; }

# Bundle shared libs, except things the device provides (libc family, C++ runtime, SDL, graphics, audio).
DENY='^(libc|libm|libdl|libpthread|librt|libresolv|libutil|libanl|libnsl|ld-linux|linux-vdso|libstdc\+\+|libgcc_s|libSDL2|libasound|libdrm|libGL|libEGL|libGLES|libgbm|libwayland|libX|libxcb|libudev|libpulse|libdbus|libsystemd|libmali|libpvr)'
ldd "$PKG/bin/powder" | awk '/=> \//{print $3}' | while read -r lib; do
  base="$(basename "$lib")"
  if ! echo "$base" | grep -Eq "$DENY"; then cp -L "$lib" "$PKG/lib/"; fi
done
# pull in second-level deps of what we bundled (curl -> ssl, nghttp2, ...)
for pass in 1 2; do
  for so in "$PKG"/lib/*.so*; do
    ldd "$so" 2>/dev/null | awk '/=> \//{print $3}' | while read -r lib; do
      base="$(basename "$lib")"
      echo "$base" | grep -Eq "$DENY" && continue
      [ -f "$PKG/lib/$base" ] || cp -L "$lib" "$PKG/lib/"
    done
  done
done

cp "$SRC/LICENSE"* "$PKG/licenses/" 2>/dev/null || true
cp "$HERE/../CONTROLS.md" "$PKG/CONTROLS.md"
cp "$HERE/tptpad.c" "$PKG/licenses/tptpad.c"   # GPL: ship the shim source too
echo "Built from The-Powder-Toy commit: $(git -C "$SRC" rev-parse HEAD)" > "$PKG/BUILD_INFO.txt"

( cd "$OUT" && rm -f PowderToy.muxapp && zip -qr -9 PowderToy.muxapp PowderToy )
echo "Created $OUT/PowderToy.muxapp"; du -h "$OUT/PowderToy.muxapp"
