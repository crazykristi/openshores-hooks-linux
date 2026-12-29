#!/usr/bin/env bash
# Builds OpenShores-Hook-Launcher-x86_64.AppImage.
# Compiles in an Ubuntu 22.04 container, so it runs wherever the game does (glibc 2.35).
#   IMAGE=...        a container image with g++, pkg-config and Qt 5 headers
#   LINUX_HOOK=...   the source folder of the hull volume hook, with the live displays in it
#   GAME_REPO=...    a clone of the client's source, for the civilian traffic and live displays hooks
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
IMAGE="${IMAGE:-localhost/hazeron-linux-qt5}"
LINUX_HOOK="$(readlink -f "${LINUX_HOOK:-../openshores-linux-hook}")"
GAME_REPO="${GAME_REPO:-../openshores-source/OpenShoresMain-git}"
GAME_COMMIT=1c3109d		# The source of client 2.0.9.1, the build that both of those hooks know.
GAME_SOURCE=build/game-source-$GAME_COMMIT
APPDIR=build/AppDir
SHARE=$APPDIR/usr/share

mkdir -p build/tools
fetch() { [ -s "build/tools/$1" ] || { curl -sSfL -o "build/tools/$1.part" "$2" && mv "build/tools/$1.part" "build/tools/$1"; }; }
fetch appimagetool https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
fetch runtime https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64
chmod +x build/tools/appimagetool

rm -rf "$APPDIR"
mkdir -p $APPDIR/usr/bin $SHARE/openshores-hooks $SHARE/applications $SHARE/icons/hicolor/256x256/apps
cp -r hooks/. $SHARE/openshores-hooks/

if [ ! -d "$GAME_SOURCE" ]; then
	mkdir -p "$GAME_SOURCE.part"
	git -C "$GAME_REPO" archive "$GAME_COMMIT" src/lib | tar -x -C "$GAME_SOURCE.part"
	mv "$GAME_SOURCE.part" "$GAME_SOURCE"
fi

# The hull volume hook is built from its own project, with that project's flags; its folder isn't changed.
podman run --rm --network=none --security-opt label=disable \
	-v "$PWD:/work" -v "$LINUX_HOOK:/hook:ro" -w /work "$IMAGE" bash -euc '
	g++ -std=c++17 -O2 -fPIC -Wall -Wextra -I/hook/live-displays $(pkg-config --cflags Qt5Widgets) src/main.cpp src/voicepacks.cpp src/stellaris.cpp src/media.cpp src/ffmpeg.cpp src/music.cpp \
		-o build/AppDir/usr/bin/openshores-hook-launcher -s $(pkg-config --libs Qt5Widgets) -ldl -pthread &
	mkdir /tmp/hook && cp -r /hook/src /hook/test /hook/build.sh /tmp/hook/ && /tmp/hook/build.sh
	cp /tmp/hook/build/libopenshores-hook.so build/AppDir/usr/share/openshores-hooks/hull-volume/
	hooks-src/civilian-traffic/build.sh '"$GAME_SOURCE"' build/AppDir/usr/share/openshores-hooks/civilian-traffic/libcivilian-traffic.so
	hooks-src/ingame-settings/build.sh build/AppDir/usr/share/openshores-hooks/ingame-settings/libingame-settings.so
	/hook/live-displays/compile.sh '"$GAME_SOURCE"' build/AppDir/usr/share/openshores-hooks/live-displays/liblive-displays.so
	wait $!'
for hook in hull-volume civilian-traffic live-displays ingame-settings; do
	cp "$LINUX_HOOK/LICENSE-Shores-of-Hazeron.txt" $SHARE/openshores-hooks/$hook/
done

cp packaging/AppRun $APPDIR/
cp packaging/openshores-hook-launcher.desktop $APPDIR/
cp packaging/openshores-hook-launcher.desktop $SHARE/applications/
cp packaging/openshores-hook-launcher.png $APPDIR/
cp packaging/openshores-hook-launcher.png $SHARE/icons/hicolor/256x256/apps/
ln -sf openshores-hook-launcher.png $APPDIR/.DirIcon

ARCH=x86_64 build/tools/appimagetool --appimage-extract-and-run --no-appstream \
	--runtime-file build/tools/runtime $APPDIR OpenShores-Hook-Launcher-x86_64.AppImage
