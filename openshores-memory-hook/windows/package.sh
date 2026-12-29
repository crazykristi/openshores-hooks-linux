#!/usr/bin/env bash
# Puts the built files together as the folder and the zip that players get: package.sh HOOKS LAUNCHER OUTPUT_FOLDER
#   HOOKS: what hooks.sh made; LAUNCHER: what launcher.sh made
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; TOP="$HERE/.."; LICENCE="${LINUX_HOOK:-$TOP/../openshores-linux-hook}/LICENSE-Shores-of-Hazeron.txt"
OUT="$3"; mkdir -p "$OUT/app/plugins/generic"
cp "$2/OpenShores Hook Launcher.exe" "$OUT/"; cp "$2/app/launcher.exe" "$OUT/app/"
cp "$1/openshoreshooks.dll" "$OUT/app/plugins/generic/"
cp "$TOP/packaging/openshores-hook-launcher.png" "$OUT/app/"
for h in hull-volume civilian-traffic live-displays ingame-settings; do
	mkdir -p "$OUT/app/hooks/$h"; cp "$1/$h.dll" "$OUT/app/hooks/$h/"; cp "$LICENCE" "$OUT/app/hooks/$h/"
	sed "s/\"library\": \"[^\"]*\"/\"library\": \"$h.dll\"/" "$TOP/hooks/$h/hook.json" > "$OUT/app/hooks/$h/hook.json"
	grep -q "\"$h.dll\"" "$OUT/app/hooks/$h/hook.json"
done
sed 's/$/\r/' "$HERE/README.txt" > "$OUT/README.txt"; cp "$LICENCE" "$OUT/"
