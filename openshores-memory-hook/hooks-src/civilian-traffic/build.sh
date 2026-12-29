#!/usr/bin/env bash
# Builds libcivilian-traffic.so. Runs in the Ubuntu 22.04 build container.
#   build.sh GAME_SOURCE OUTPUT      GAME_SOURCE: the client's source at the commit of its build
set -euo pipefail
GAME="$1"; OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
GEN="$(mktemp -d)"; trap 'rm -r "$GEN"' EXIT
echo '#define AUGL32' > "$GEN/AuGLVer.h"
INCLUDES="$(find "$GAME/src/lib" -name '*.h' -printf '-isystem %h\n' | sort -u)"
g++ -std=gnu++11 -O2 -fPIC -shared -pthread -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -Wall -DQT_NO_DEBUG \
	-isystem "$GEN" $INCLUDES $(pkg-config --cflags Qt5Widgets Qt5Network Qt5Sql Qt5OpenGL openal sdl2) \
	"$HERE/civilian_traffic.cpp" -o "$OUT" -Wl,-Bsymbolic -Wl,--no-undefined $(pkg-config --libs Qt5Widgets Qt5OpenGL Qt5Gui Qt5Core)
