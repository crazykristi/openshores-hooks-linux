#!/usr/bin/env bash
# Lists the live displays of blueprints, read by the client's own code:  ./list.sh ship.SoH ...
# A client in another place: OPENSHORES=/path/bin/OpenShores
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"
CLIENT="${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}"
export XDG_CONFIG_HOME="$(mktemp -d)"	# The client's own settings stay out of it.
trap 'rm -rf "$XDG_CONFIG_HOME"' EXIT
env LD_PRELOAD="$HERE/build/libfindtest.so" "$CLIENT" "$@"
