#!/usr/bin/env bash
# Starts the installed OpenShores client with the live displays and the hull volume hook.
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"
HOOK="$HERE/build/liblive-displays.so"
[ -e "$HOOK" ] || { echo "Build it first: $HERE/build.sh" >&2; exit 1; }
exec env LD_PRELOAD="$HOOK${LD_PRELOAD:+:$LD_PRELOAD}" "$HERE/../start-openshores.sh" "$@"
