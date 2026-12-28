#!/usr/bin/env bash
# Race Edition's public Mac package (Apple chip, macOS 12 or later): dist/GT3-Race-Edition-<version>-mac.zip
#
#   tools/release/make-mac-release.sh
#
# SDL, glslang and SPIRV-Cross are built in (their sources are fetched from GitHub), the Discord status and gt3tool are left
# out. Uploads nothing. build-release also gets gt3r_tests, to run the tests on the released code.
set -euo pipefail
cd "$(dirname "$0")/../.."
extra=()
[ -d build/_deps/libchdr-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_LIBCHDR=$PWD/build/_deps/libchdr-src")
[ -d build/_deps/glslang-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_GLSLANG=$PWD/build/_deps/glslang-src")
[ -d build/_deps/spirv_cross-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_SPIRV_CROSS=$PWD/build/_deps/spirv_cross-src")
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DGT3R_FETCH_SDL=ON -DGT3R_DISCORD_STATUS=OFF -DGT3R_PACKAGE_TOOLS=OFF "${extra[@]}"
cmake --build build-release --target gt3r gt3r_tests gt3tool
version=$(sed -n 's/^project(GT3Revisited VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
name="GT3 Race Edition $version"
rm -rf "dist/$name" "dist/GT3-Race-Edition-$version-mac.zip"
cmake --install build-release --prefix "$PWD/dist/$name"
app="dist/$name/GT3 Race Edition.app"
strip -S -x "$app/Contents/MacOS/gt3r" && codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
# Only what macOS itself has may be linked, and it must start on macOS 12.
if otool -L "$app/Contents/MacOS/gt3r" | tail -n +2 | grep -vE '^\s+(/usr/lib/|/System/Library/)'; then
  echo "links something macOS does not have" >&2; exit 1; fi
otool -l "$app/Contents/MacOS/gt3r" | grep -A3 LC_BUILD_VERSION | grep -q 'minos 12.0'
ditto -c -k --norsrc --keepParent "dist/$name" "dist/GT3-Race-Edition-$version-mac.zip"
ls -l "dist/GT3-Race-Edition-$version-mac.zip"
