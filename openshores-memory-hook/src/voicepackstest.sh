#!/usr/bin/env bash
# Tests the voice packs of the launcher, in a folder of its own: voicepackstest.sh FOLDER (gets pictures of the windows)
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
IMAGE="${IMAGE:-localhost/hazeron-linux-qt5}"; HOOK="$(readlink -f ../openshores-linux-hook)"
mkdir -p "$1" build/test/bin build/test/share; T="$(mktemp -d "$1/run.XXXX")"
podman run --rm --network=none --security-opt label=disable -v "$PWD:/work" -v "$HOOK:/hook:ro" -w /work "$IMAGE" bash -euc '
	g++ -std=c++17 -O1 -g -fPIC -Wall -Wextra -Wno-deprecated-declarations -I/hook/live-displays $(pkg-config --cflags Qt5Widgets) src/voicepackstest.cpp src/voicepacks.cpp src/stellaris.cpp src/media.cpp src/ffmpeg.cpp src/music.cpp \
		-o build/test/bin/voicepackstest $(pkg-config --libs Qt5Widgets) -ldl -pthread'
rm -rf build/test/share/openshores-hooks; cp -r hooks build/test/share/openshores-hooks
for h in build/test/share/openshores-hooks/*/; do touch "$h$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["library"])' "$h/hook.json")"; done
tone="sine=f=500:r=44100:d=1"
for f in a.wav a.mp3 a.flac a.ogg a.opus; do ffmpeg -v error -y -f lavfi -i "$tone" -ac 2 $([ $f = a.ogg ] && echo -c:a libvorbis) "$T/$f"; done
ffmpeg -v error -y -f lavfi -i "$tone" -af volume=0.2 -c:a pcm_s24le "$T/a24.wav"
ffmpeg -v error -y -f lavfi -i "$tone" -c:a libmp3lame -f wav "$T/mp3.wav"
ffmpeg -v error -y -f lavfi -i "sine=f=500:r=8000:d=70" "$T/long.wav"
for k in mp3 wav ogg flac; do head -c 3000 /dev/urandom > "$T/junk.$k"; done
for k in mp3 ogg flac; do head -c 6000 "$T/a.$k" > "$T/cut.$k"; done; : > "$T/empty.wav"
printf OggS | dd of="$T/junk.ogg" conv=notrunc status=none; printf fLaC | dd of="$T/junk.flac" conv=notrunc status=none
printf RIFF | dd of="$T/junk.wav" conv=notrunc status=none
mkdir -p "$T/home/data" "$T/media" "$T/music/city"; status=0; cp "$T/a.mp3" "$T/junk.ogg" "$T/music/city/"
m="$T/media"
ffmpeg -v error -y -f lavfi -i testsrc2=s=1920x1080:r=30:d=4 -c:v libx264 -pix_fmt yuv420p "$m/wide film.mp4" 2>/dev/null || ffmpeg -v error -y -f lavfi -i testsrc2=s=1920x1080:r=30:d=4 -c:v mpeg4 "$m/wide film.mp4"
ffmpeg -v error -y -f lavfi -i testsrc2=s=720x1280:r=25:d=3 -c:v libvpx "$m/tall.webm" 2>/dev/null || ffmpeg -v error -y -f lavfi -i testsrc2=s=720x1280:r=25:d=3 -c:v mpeg4 "$m/tall.mkv"
ffmpeg -v error -y -f lavfi -i testsrc=s=320x240:r=10:d=2 "$m/small.gif"
ffmpeg -v error -y -f lavfi -i mandelbrot=s=3000x2000 -frames:v 1 "$m/large.jpg"
ffmpeg -v error -y -f lavfi -i "color=red@0.5:s=400x400,format=rgba" -frames:v 1 "$m/clear.png"
cp "$m/large.jpg" "$m/twice.jpg"; head -c 9000 /dev/urandom > "$m/junk.png"; head -c 9000 /dev/urandom > "$m/junk.mp4"; echo text > "$m/notes.txt"
v="$T/mods/one/sound"; mkdir -p "$v/vo/Voice" "$T/mods/123/sound/vo" "$T/mods/none/gfx"
for n in advisor_notification_hostile_fleet_engaged_01 odd1 odd2 advisor_notification_enemy_fleet_approaching_01; do cp "$T/a.wav" "$v/vo/Voice/$n.wav"; done
cp "$T/a.wav" "$T/mods/123/sound/vo/advisor_notification_fleet_detected_01.wav"; cp "$T/long.wav" "$T/mods/123/sound/vo/advisor_notification_hostile_fleet_engaged_01.wav"
cp "$T/a.wav" "$T/outside.wav"; echo 'name="Voice: 1/2"' > "$T/mods/123/descriptor.mod"
mkdir "$T/mods/plain"; for n in "Base defenses offline 2" warning_enemy_fleet_detected_ holiday; do cp "$T/a.wav" "$T/mods/plain/$n.wav"; done
cat > "$v/a.asset" <<'A'
sound = { name = "S1" file = "vo/voice/ODD1.wav" } # not = { this }
sound = { name = "S2" file = "vo\\Voice\\odd2.wav" }
sound = { name = "S3" file = "../../../outside.wav" }
soundeffect = { name = my_effect sounds = { weighted_sound = { sound = S1 weight = 5 } sound = S2 sound = S3 sound = gone } volume = 1 }
soundgroup =
{
	name = my_voice
	soundeffectoverrides = { advisor_notification_hostile_fleet_detected = my_effect advisor_notification_alien_vessel_encountered_01 = nothing }
	soundoverride = { name = "advisor_notification_hostile_fleet_engaged_01" file = "vo/Voice/advisor_notification_hostile_fleet_engaged_01.wav" }
	soundoverride = { name = "advisor_notification_hostile_fleet_engaged_02" file = "vo/Voice/missing.wav" }
}
A
printf '#EXTM3U\n#EXTINF:1,\nhttp://127.0.0.1:9/x.ts\n' > "$m/away.mp4"
HOME="$T/home" XDG_DATA_HOME="$T/home/data" XDG_CONFIG_HOME="$T/home/config" XDG_STATE_HOME="$T/home/state" XDG_CACHE_HOME="$T/home/cache" STELLARIS="${STELLARIS:-}" QT_QPA_PLATFORM=offscreen timeout 60 build/test/bin/voicepackstest "$T" || status=$?
mv "$T"/*.png "$1/" 2>/dev/null || true; rm -rf "$1/media-made"; cp -r "$T/home/cache/openshores-hook-launcher/media" "$1/media-made" 2>/dev/null || true; rm -r "$T"; exit $status
