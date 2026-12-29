#!/usr/bin/env bash
# Builds the hooks for Windows. Runs in the container of Containerfile: hooks.sh GAME_SOURCE LIVE_DISPLAYS OUTPUT
#   GAME_SOURCE: the client's source as its Windows build has it (3be114c); LIVE_DISPLAYS: that hook's folder
set -euo pipefail
GAME="$1"; LIVE="$2"; OUT="$3"
HULL="${HULL:-$LIVE/../src}"
HERE="$(cd "$(dirname "$0")" && pwd)"; TOP="$HERE/.."
T="${MXE_TARGET:-x86_64-w64-mingw32.shared}"; CXX="${CXX:-$T-g++}"
QT="${QT:-/opt/mxe/usr/$T/qt5}"; MOC="${MOC:-$QT/bin/moc}"; INC="${INC:-$(dirname "$QT")/include}"
GEN="$(mktemp -d)"; trap 'rm -r "$GEN"' EXIT
echo '#define AUGL32' > "$GEN/AuGLVer.h"
GAMEINC="$(find "$GAME/src/lib" -name '*.h' -printf '-isystem %h\n' | sort -u)"
QTINC="-isystem ${QTHEADERS:-$QT/include}"; for m in Core Gui Widgets Network Sql OpenGL; do QTINC="$QTINC -isystem ${QTHEADERS:-$QT/include}/Qt$m"; done
QTLIB="-L$QT/lib -lQt5Widgets -lQt5Gui -lQt5Core"
FLAGS="-O2 -shared -Wall -DQT_NO_DEBUG -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0601 -D_POSIX_THREAD_SAFE_FUNCTIONS -fno-keep-inline-dllexport"
mkdir -p "$OUT"
"$MOC" -I"${QTHEADERS:-$QT/include}" "$HERE/plugin.cpp" -o "$GEN/plugin.moc"
pids=()
$CXX -std=gnu++11 $FLAGS -I"$GEN" $QTINC "$HERE/plugin.cpp" -o "$OUT/openshoreshooks.dll" $QTLIB -s & pids+=($!)
$CXX -std=gnu++11 $FLAGS $QTINC "$TOP/hooks-src/ingame-settings/ingame_settings.cpp" -o "$OUT/ingame-settings.dll" $QTLIB -s & pids+=($!)
$CXX -std=gnu++11 $FLAGS -I"$HERE/shim" -include "$HERE/shim/compat.h" -isystem "$GEN" $GAMEINC $QTINC -isystem "$INC/AL" -isystem "$INC/SDL2" \
	"$TOP/hooks-src/civilian-traffic/civilian_traffic.cpp" -o "$OUT/civilian-traffic.dll" $QTLIB -lpsapi -s & pids+=($!)
$CXX -std=gnu++11 $FLAGS -I"$HERE/shim" -include "$HERE/shim/compat.h" -isystem "$GEN" $GAMEINC $QTINC -isystem "$INC/AL" -isystem "$INC/SDL2" \
	"$LIVE/hook.cpp" "$LIVE/panel.cpp" "$LIVE/starmap.cpp" "$LIVE/announcer.cpp" "$LIVE/privacy.cpp" "$LIVE/media.cpp" "$LIVE/music.cpp" \
	"-DLIVE_VOICES=\"$LIVE/voices/voices.pak\"" -o "$OUT/live-displays.dll" $QTLIB -lpsapi -s & pids+=($!)
$CXX -std=gnu++17 $FLAGS -Wno-deprecated-declarations -ffp-contract=off -I"$HERE/shim" -include "$HERE/shim/compat.h" -I"$HULL" -isystem "$HULL/game" $QTINC \
	"$HULL/openshores_hook.cpp" -o "$OUT/hull-volume.dll" $QTLIB -lpsapi -s & pids+=($!)
bad=0; for p in "${pids[@]}"; do wait $p || bad=1; done; exit $bad
