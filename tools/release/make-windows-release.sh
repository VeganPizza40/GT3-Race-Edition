#!/usr/bin/env bash
# Race Edition's public Windows package (64-bit, Windows 10 or later): dist/GT3-Race-Edition-<version>-windows.zip
# Built on a Mac or Linux with MinGW-w64 (brew install mingw-w64).
#
#   tools/release/make-windows-release.sh
#
# SDL, glslang, SPIRV-Cross and the compiler's libraries are built in, the Discord status and gt3tool are left out. Uploads nothing.
# build-mingw also gets gt3r_tests.exe, to run the tests on the released code (docs/dev/PLATFORMS.md "Windows").
set -euo pipefail
cd "$(dirname "$0")/../.."
extra=()
[ -d build/_deps/libchdr-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_LIBCHDR=$PWD/build/_deps/libchdr-src")
[ -d build/_deps/glslang-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_GLSLANG=$PWD/build/_deps/glslang-src")
[ -d build/_deps/spirv_cross-src ] && extra+=("-DFETCHCONTENT_SOURCE_DIR_SPIRV_CROSS=$PWD/build/_deps/spirv_cross-src")
cmake -S . -B build-mingw -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release \
  -DGT3R_FETCH_SDL=ON -DGT3R_DISCORD_STATUS=OFF -DGT3R_PACKAGE_TOOLS=OFF \
  "-DCMAKE_EXE_LINKER_FLAGS=-static -static-libgcc -static-libstdc++" ${extra[@]+"${extra[@]}"}
cmake --build build-mingw --target gt3r gt3r_tests gt3tool
version=$(sed -n 's/^project(GT3Revisited VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
name="GT3 Race Edition $version"
out="dist/windows"
rm -rf "$out" "dist/GT3-Race-Edition-$version-windows.zip"
cmake --install build-mingw --prefix "$PWD/$out/$name"
exe="$out/$name/GT3 Race Edition.exe"
x86_64-w64-mingw32-strip "$exe"
# The compiler's own runtime is built in too: its license, and winpthreads' (its header's opening comments).
gcc_root=$(cd "$(dirname "$(x86_64-w64-mingw32-gcc -print-file-name=libwinpthread.a)")/.." && pwd)
copying="$(brew --prefix mingw-w64 2>/dev/null || true)/COPYING"
[ -f "$copying" ] || copying=/usr/share/doc/mingw-w64-common/copyright
{ cat "$copying"; printf '\n\nwinpthreads\n-----------\n\n'
  sed -n '/^\/\*/,/\*\//p' "$gcc_root/include/pthread.h" | awk '{print} /\*\//{if(++n==2) exit}'
} > "$out/$name/Licenses/MinGW-w64 runtime.txt"
grep -q "Permission is hereby granted" "$out/$name/Licenses/MinGW-w64 runtime.txt"
# Only what Windows itself has may be linked.
if x86_64-w64-mingw32-objdump -p "$exe" | sed -n 's/.*DLL Name: //p' | grep -iE '^(lib|SDL|zlib)'; then
  echo "links something Windows does not have" >&2; exit 1; fi
(cd "$out" && zip -q -r -X "../GT3-Race-Edition-$version-windows.zip" "$name")
ls -l "dist/GT3-Race-Edition-$version-windows.zip"
