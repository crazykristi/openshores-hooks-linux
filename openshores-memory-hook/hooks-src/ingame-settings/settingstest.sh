#!/usr/bin/env bash
# Builds the hook and settingstest.cpp and runs them in the client's program: settingstest.sh FOLDER (gets a picture of the tab)
set -euo pipefail
mkdir -p "$1"; PICTURES="$(readlink -f "$1")"
cd "$(dirname "$(readlink -f "$0")")/../.."
OUT="$(mktemp -d)"; trap 'sleep 1; rm -rf "$OUT" || true' EXIT
podman run --rm --network=none --security-opt label=disable -v "$PWD:/work:ro" -v "$OUT:/out" -w /work "${IMAGE:-localhost/hazeron-linux-qt5}" bash -euc '
	hooks-src/ingame-settings/build.sh /out/hook.so & a=$!
	g++ -std=gnu++11 -O1 -fPIC -shared -Wall $(pkg-config --cflags Qt5Widgets) hooks-src/ingame-settings/settingstest.cpp -o /out/t.so $(pkg-config --libs Qt5Widgets); wait $a'
mkdir -p "$OUT/openshores-hook-launcher/media" "$OUT/voices/Mine" "$OUT/home"
printf 'a\nb\n' > "$OUT/openshores-hook-launcher/media/list"
printf '#!/bin/sh\necho "$1, preload:$LD_PRELOAD" > %s/called\n' "$PICTURES" > "$OUT/launcher"; chmod +x "$OUT/launcher"; rm -f "$PICTURES/called"
printf '[General]\ngame=/kept\n[options]\nlive-displays\\voice-packs=%s\n' "$OUT/voices" > "$OUT/openshores-hook-launcher/settings.ini"
python3 - "$OUT" <<'P'
import json,os,sys
hooks=[]
for h in sorted(os.listdir("hooks")):
    o=json.load(open(f"hooks/{h}/hook.json")); o["id"]=h; o["launched"]=h!="civilian-traffic"; hooks.append(o)
json.dump({"launcher":sys.argv[1]+"/launcher","hooks":hooks},open(sys.argv[1]+"/openshores-hook-launcher/ingame.json","w"))
P
# With kwin_wayland on a hidden screen of a usual size, through X11 as the launcher starts the game.
cat > "$OUT/run" <<'R'
#!/bin/sh
exec unshare -rn env QT_QPA_PLATFORM="$PLATFORM" LD_PRELOAD="$HOOKS" "$GAME"
R
chmod +x "$OUT/run"
SCREEN=(); PLATFORM=offscreen
if command -v kwin_wayland >/dev/null; then
	SCREEN=(dbus-run-session kwin_wayland --virtual --width 1920 --height 1080 --xwayland --no-lockscreen --socket "wayland-test-$$" --exit-with-session); PLATFORM=xcb
fi
timeout 60 env HOME="$OUT/home" PLATFORM="$PLATFORM" XDG_CACHE_HOME="$OUT" XDG_STATE_HOME="$OUT" XDG_CONFIG_HOME="$OUT" XDG_DATA_HOME="$OUT" TEST_OUT="$PICTURES" HOOKS="$OUT/t.so:$OUT/hook.so" GAME="${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}" "${SCREEN[@]}" "$OUT/run" > "$OUT/said" 2>&1 || true
grep -E "^ok|^BAD|^     |bad$" "$OUT/said" || true
grep -q "^0 bad" "$OUT/said" || { tail -20 "$OUT/said"; cat "$OUT"/openshores-ingame-settings/hook.log; exit 1; }
cat "$OUT"/openshores-ingame-settings/hook.log
