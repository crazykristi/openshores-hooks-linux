#!/usr/bin/env bash
# Builds build/libopenshores-hook.so and the test library. Needs g++ and Qt 5 headers.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p build
FLAGS="-std=c++17 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -ffp-contract=off -Wall -Wno-deprecated-declarations $(pkg-config --cflags Qt5Gui)"
LINK="-Wl,-Bsymbolic $(pkg-config --libs Qt5Gui Qt5Core)"
g++ $FLAGS -Isrc -isystem src/game src/openshores_hook.cpp -o build/libopenshores-hook.so $LINK &
g++ $FLAGS -Isrc -isystem src/game test/clienttest.cpp -o build/libclienttest.so $LINK -ldl &
wait -n; wait -n
echo "built build/libopenshores-hook.so"
