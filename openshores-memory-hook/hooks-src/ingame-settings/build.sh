#!/usr/bin/env bash
# Builds libingame-settings.so. Runs in the Ubuntu 22.04 build container: build.sh OUTPUT
set -euo pipefail
g++ -std=gnu++11 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -Wall -Wextra \
	$(pkg-config --cflags Qt5Widgets) "$(cd "$(dirname "$0")" && pwd)/ingame_settings.cpp" -o "$1" \
	-Wl,-Bsymbolic -Wl,--no-undefined $(pkg-config --libs Qt5Widgets)
