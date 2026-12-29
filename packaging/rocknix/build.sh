#!/bin/bash
# Builds the ROCKNIX aarch64 package on arm64 Ubuntu 22.04 (its glibc 2.35 is older than ROCKNIX's), with the
# packages of docs/dev/PLATFORMS.md "Linux" installed:
#   packaging/rocknix/build.sh <build dir> <output dir>
set -euo pipefail
[ $# = 2 ] || { sed -n '2,5p' "$0"; exit 2; }
SRC=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=$1 OUT=$2 NAME=gt3-race-edition
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGT3R_FETCH_SDL=ON -DGT3R_DISCORD_STATUS=OFF \
  -DGT3R_BUILD_TOOLS=OFF -DGT3R_BUILD_TESTS=OFF -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc"
cmake --build "$BUILD" --target gt3r
STAGE=$BUILD/stage/$NAME
rm -rf "$BUILD/stage" && mkdir -p "$STAGE/licenses" "$OUT"
strip -o "$STAGE/gt3r" "$BUILD/gt3r"
cp "$SRC"/packaging/rocknix/{launch.sh,install.sh,config.default.ini} "$STAGE/"
chmod +x "$STAGE"/{launch.sh,install.sh}
cp "$SRC/packaging/icon_256.png" "$STAGE/icon.png"
cp "$SRC"/{LICENSE,THIRD-PARTY-NOTICES.md} "$STAGE/licenses/"
for f in barlow promptfont michroma; do cp "$SRC/third_party/fonts/$f/OFL.txt" "$STAGE/licenses/$f-OFL.txt"; done
sed -n 's/^project(GT3Revisited VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt" > "$STAGE/VERSION"
tar -C "$BUILD/stage" --owner=0 --group=0 -czf "$OUT/$NAME-rocknix-aarch64.tar.gz" "$NAME"
(cd "$OUT" && sha256sum "$NAME-rocknix-aarch64.tar.gz" > "$NAME-rocknix-aarch64.tar.gz.sha256")
