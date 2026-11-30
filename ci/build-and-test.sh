#!/bin/sh
set -eu

sh ci/test-linux.sh
sh tests/integration/settings.sh build/linux/src/humno-setup /usr/local/bin/chezmoi
HUMNO_CARRIED_DRIVES=/dev/shm/humno-carried-drives sh tests/integration/carried.sh build/linux/src/humno-setup \
    /usr/local/bin/chezmoi

cmake -S . -B build/windows -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=installer/cmake/toolchains/mingw-w64.cmake \
      -DHUMNO_STATIC=ON -DHUMNO_WARNINGS_AS_ERRORS=ON
cmake --build build/windows --parallel
ctest --test-dir build/windows --output-on-failure
HUMNO_TEST_RUNNER=wine sh tests/integration/settings.sh build/windows/src/humno-setup.exe "$HUMNO_TEST_CHEZMOI_WINDOWS"

cmake -S . -B build/musl -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=installer/cmake/toolchains/musl.cmake \
      -DHUMNO_STATIC=ON -DHUMNO_WARNINGS_AS_ERRORS=ON
if ! grep -q 'set(CMAKE_C_COMPILER ".*musl-gcc")' build/musl/CMakeFiles/*/CMakeCCompiler.cmake; then
    echo "build/musl was not configured with musl-gcc (delete build/musl and rebuild)" >&2
    exit 1
fi
cmake --build build/musl --parallel
ctest --test-dir build/musl --output-on-failure
if readelf --dynamic build/musl/src/humno-setup | grep -q NEEDED; then
    echo "humno-setup links shared libraries, it must be static" >&2
    exit 1
fi
