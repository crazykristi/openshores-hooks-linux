#!/usr/bin/env bash
# Tests the hook inside the client's own program (it does not open the game):
#   test/run.sh ship.SoH ...               each ship's count with the hook and the game's way
#   HOOKTEST_FAST_ONLY=1 test/run.sh ...   with the hook only (big ships: the game's way takes minutes)
# A client in another place: OPENSHORES=/path/bin/OpenShores
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CLIENT="${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}"
export XDG_CONFIG_HOME="$(mktemp -d)"	# The client's own settings stay out of it.
trap 'rm -rf "$XDG_CONFIG_HOME"' EXIT
env OPENSHORES_HOOK_TEST_ANY_BUILD=1 LD_PRELOAD="$ROOT/build/libopenshores-hook.so:$ROOT/build/libclienttest.so" "$CLIENT" "$@"
