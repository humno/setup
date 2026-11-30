#!/bin/sh
set -eu
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Debug -DHUMNO_SANITIZE=ON -DHUMNO_WARNINGS_AS_ERRORS=ON >/dev/null
cmake --build build/linux --parallel
if [ $# -gt 0 ]; then
    build/linux/tests/humno-setup-tests "--filter=$1"
else
    ctest --test-dir build/linux --output-on-failure
fi
