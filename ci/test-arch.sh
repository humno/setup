#!/bin/sh
set -eu
cmake -S . -B build/arch -DCMAKE_BUILD_TYPE=Release -DHUMNO_WARNINGS_AS_ERRORS=ON >/dev/null
cmake --build build/arch --parallel
sh tests/integration/arch.sh build/arch/src/humno-setup
