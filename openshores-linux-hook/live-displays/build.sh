#!/usr/bin/env bash
# Builds build/liblive-displays.so, the tests and the preview, in the container of the
# hook launcher project (podman).
#   GAME_SOURCE=...  the client's source at the commit of its build (1c3109d for 2.0.9.1)
#   IMAGE=...        a container image with g++ and the Qt 5, OpenAL and SDL 2 headers
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
IMAGE="${IMAGE:-localhost/hazeron-linux-qt5}"
GAME_SOURCE="$(readlink -f "${GAME_SOURCE:-../../openshores-memory-hook/build/game-source-1c3109d}")"
mkdir -p build
podman run --rm --network=none --security-opt label=disable -v "$PWD:/work" -v "$GAME_SOURCE:/game:ro" -w /work "$IMAGE" bash -euc '
	mkdir /tmp/gen; echo "#define AUGL32" > /tmp/gen/AuGLVer.h
	INCLUDES="$(find /game/src/lib -name "*.h" -printf "-isystem %h\n" | sort -u)"
	FLAGS="-std=gnu++11 -O2 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -Wall -DQT_NO_DEBUG"
	GAME="-shared -isystem /tmp/gen $INCLUDES $(pkg-config --cflags Qt5Widgets Qt5Network Qt5Sql Qt5OpenGL openal sdl2)"
	LIBS="-Wl,-Bsymbolic -Wl,--no-undefined $(pkg-config --libs Qt5Widgets Qt5Gui Qt5Core) -ldl"
	pids=()
	./compile.sh /game build/liblive-displays.so & pids+=($!)
	g++ $FLAGS $GAME findtest.cpp -o build/libfindtest.so $LIBS & pids+=($!)
	g++ $FLAGS $GAME hooktest.cpp starmap.cpp -o build/libhooktest.so $LIBS & pids+=($!)
	g++ $FLAGS $(pkg-config --cflags Qt5Gui) preview.cpp panel.cpp -o build/preview-panels $(pkg-config --libs Qt5Gui Qt5Core) & pids+=($!)
	g++ $FLAGS $(pkg-config --cflags Qt5Gui) "-DLIVE_VOICES=\"voices/voices.pak\"" announcertest.cpp announcer.cpp -o build/announcertest \
		$(pkg-config --libs Qt5Gui Qt5Core) -ldl & pids+=($!)
	g++ $FLAGS $(pkg-config --cflags Qt5Gui) mediatest.cpp media.cpp -o build/mediatest $(pkg-config --libs Qt5Gui Qt5Core) -pthread & pids+=($!)
	g++ $FLAGS $(pkg-config --cflags Qt5Gui) musictest.cpp music.cpp -o build/musictest $(pkg-config --libs Qt5Gui Qt5Core) -ldl -pthread & pids+=($!)
	for p in "${pids[@]}"; do wait "$p"; done'
echo "built build/liblive-displays.so"
