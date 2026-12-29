#!/bin/bash
# Builds wgpu-native (Metal backend) as a static library for iOS device and simulator.
# Usage: build-wgpu-ios.sh <wgpu-native source dir> <output dir>
set -euo pipefail
SRC="$1"
OUT_DIR="$2"
rm -rf "$OUT_DIR"
mkdir -p "$OUT_DIR/include/webgpu" "$OUT_DIR/ios" "$OUT_DIR/sim"
cd "$SRC"
for entry in "aarch64-apple-ios:ios" "aarch64-apple-ios-sim:sim"; do
  target="${entry%%:*}"
  slot="${entry##*:}"
  echo "=== wgpu-native build for $target ==="
  cargo build --release --locked --target "$target" --no-default-features --features metal,wgsl
  cp "target/$target/release/libwgpu_native.a" "$OUT_DIR/$slot/libwgpu_native.a"
done
cp ffi/webgpu-headers/webgpu.h "$OUT_DIR/include/webgpu/webgpu.h"
cp ffi/wgpu.h "$OUT_DIR/include/webgpu/wgpu.h"
lipo -info "$OUT_DIR/ios/libwgpu_native.a"
lipo -info "$OUT_DIR/sim/libwgpu_native.a"
ls -la "$OUT_DIR/include/webgpu"
