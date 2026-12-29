#!/usr/bin/env bash
# Starts the installed OpenShores client with the hook. Nothing in the game's
# folder is changed. A client in another place: OPENSHORES=/path/bin/OpenShores
set -euo pipefail
ROOT="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
CLIENT="${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}"
HOOK="$ROOT/build/libopenshores-hook.so"
[ -e "$HOOK" ] || { echo "Build the hook first: $ROOT/build.sh" >&2; exit 1; }
cd "$(dirname "$CLIENT")/.."
exec env LD_PRELOAD="$HOOK${LD_PRELOAD:+:$LD_PRELOAD}" "$CLIENT" "$@"
