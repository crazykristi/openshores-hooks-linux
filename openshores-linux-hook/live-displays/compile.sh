#!/usr/bin/env bash
# Compiles the hook alone. Runs in the build container; build.sh and the hook launcher use it.
#   compile.sh GAME_SOURCE OUTPUT      GAME_SOURCE: the client's source at the commit of its build
set -euo pipefail
GAME="$1"; OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
GEN="$(mktemp -d)"; trap 'rm -r "$GEN"' EXIT
echo '#define AUGL32' > "$GEN/AuGLVer.h"
INCLUDES="$(find "$GAME/src/lib" -name '*.h' -printf '-isystem %h\n' | sort -u)"
g++ -std=gnu++11 -O2 -fPIC -shared -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -Wall -DQT_NO_DEBUG \
	-isystem "$GEN" $INCLUDES $(pkg-config --cflags Qt5Widgets Qt5Network Qt5Sql Qt5OpenGL openal sdl2) \
	"$HERE/hook.cpp" "$HERE/panel.cpp" "$HERE/starmap.cpp" "$HERE/announcer.cpp" "$HERE/privacy.cpp" "$HERE/media.cpp" "$HERE/music.cpp" "-DLIVE_VOICES=\"$HERE/voices/voices.pak\"" -o "$OUT" \
	-Wl,-Bsymbolic -Wl,--no-undefined $(pkg-config --libs Qt5Widgets Qt5Gui Qt5Core) -ldl -pthread
