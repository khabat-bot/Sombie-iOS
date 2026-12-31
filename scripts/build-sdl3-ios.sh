#!/bin/bash
# Builds SDL 3.2.14 as a static library for iOS device (arm64) and simulator (arm64).
# Usage: build-sdl3-ios.sh <SDL source dir> <output dir>
set -euo pipefail
SDL_SRC="$1"
OUT_DIR="$2"
BUILD_ROOT="$(pwd)/sdl-build"
rm -rf "$BUILD_ROOT"
rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/include" "$OUT_DIR/ios" "$OUT_DIR/sim"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PATCH_FILE="$SCRIPT_DIR/sdl3-uikit-scene.patch"
if ! git -C "$SDL_SRC" apply --reverse --check "$PATCH_FILE" >/dev/null 2>&1; then
  git -C "$SDL_SRC" apply "$PATCH_FILE"
fi

for entry in "iphoneos:ios" "iphonesimulator:sim"; do
  sdk="${entry%%:*}"
  slot="${entry##*:}"
  build="$BUILD_ROOT/$sdk"
  stage="$BUILD_ROOT/stage-$sdk"
  echo "=== SDL3 build for $sdk ==="
  cmake -S "$SDL_SRC" -B "$build" \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_SYSROOT="$sdk" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=16.4 \
    -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=OFF \
    -DSDL_STATIC=ON \
    -DSDL_TEST_LIBRARY=OFF \
    -DSDL_TESTS=OFF \
    -DSDL_EXAMPLES=OFF \
    -DSDL_INSTALL=ON \
    -DCMAKE_INSTALL_PREFIX="$stage"
  cmake --build "$build" --config Release --target SDL3-static -j "$(sysctl -n hw.ncpu)"
  cmake --install "$build" --config Release
  cp "$stage/lib/libSDL3.a" "$OUT_DIR/$slot/libSDL3.a"
  if [ "$sdk" = "iphoneos" ]; then
    cp -R "$stage/include/SDL3" "$OUT_DIR/include/"
  fi
done

lipo -info "$OUT_DIR/ios/libSDL3.a"
lipo -info "$OUT_DIR/sim/libSDL3.a"
ls -la "$OUT_DIR/include/SDL3" | head
