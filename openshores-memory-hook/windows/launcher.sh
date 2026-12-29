#!/usr/bin/env bash
# Builds the launcher and its starter for Windows. Runs in the container of Containerfile: launcher.sh LIVE_DISPLAYS OUTPUT
set -euo pipefail
LIVE="$1"; OUT="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"; SRC="$HERE/../src"
T="${MXE_TARGET:-x86_64-w64-mingw32.shared}"; CXX="${CXX:-$T-g++}"; WINDRES="${WINDRES:-${CXX%g++}windres}"
QT="${QT:-/opt/mxe/usr/$T/qt5}"; H="${QTHEADERS:-$QT/include}"
GEN="$(mktemp -d)"; trap 'rm -r "$GEN"' EXIT
cp "$HERE/openshores-hook-launcher.ico" "$GEN/icon.ico"; echo '1 ICON "icon.ico"' > "$GEN/icon.rc"; (cd "$GEN" && $WINDRES icon.rc icon.o)
mkdir -p "$OUT/app"
$CXX -std=c++17 -O2 -Wall -Wextra -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0601 -mwindows -I"$LIVE" -isystem "$H" -isystem "$H/QtCore" $(for m in Core Gui; do for d in "$H/Qt$m"/5.*; do echo "-isystem $d"; done; done) -isystem "$H/QtGui" -isystem "$H/QtWidgets" \
	"$SRC/main.cpp" "$SRC/voicepacks.cpp" "$SRC/stellaris.cpp" "$SRC/media.cpp" "$SRC/ffmpeg.cpp" "$SRC/music.cpp" "$GEN/icon.o" -o "$OUT/app/launcher.exe" -s -L"$QT/lib" -lQt5Widgets -lQt5Gui -lQt5Core -lwinhttp &
a=$!
"${STARTER_CXX:-x86_64-w64-mingw32-g++-win32}" -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -D_WIN32_WINNT=0x0601 -static -municode -mwindows "$HERE/starter.cpp" "$GEN/icon.o" -o "$OUT/OpenShores Hook Launcher.exe" -s -lcomdlg32 -lshell32 &
wait $!; wait $a
