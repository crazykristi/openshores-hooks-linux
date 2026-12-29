#!/usr/bin/env bash
# Tests the hook inside the client's own program (it does not open the game):
#   ./hooktest.sh ship.SoH FOLDER      FOLDER: for pictures of what was drawn
#   MEDIA=folder-of-the-launcher ./hooktest.sh building.SoH FOLDER      only the pictures on buildings
#   CORNERS=1 MEDIA=folder of cornermedia.py: also whether they are the right way up
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"
CLIENT="${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}"
export XDG_CONFIG_HOME="$(mktemp -d)" XDG_STATE_HOME="$(mktemp -d)" XDG_CACHE_HOME="$(mktemp -d)"	# The client's own settings and the log stay out of it.
trap 'cat "$XDG_STATE_HOME"/openshores-live-displays/{hook,fight}.log 2>/dev/null; rm -rf "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME"' EXIT
timeout 60 env LD_PRELOAD="$HERE/build/liblive-displays.so:$HERE/build/libhooktest.so" "$CLIENT" "$@"
