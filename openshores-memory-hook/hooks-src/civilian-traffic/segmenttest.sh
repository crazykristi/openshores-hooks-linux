#!/usr/bin/env bash
# Builds segmenttest.cpp in the build container and runs it in the client's program.
#   segmenttest.sh [building.SoH ...]      also past these buildings
set -euo pipefail
FILES=(); for f in "$@"; do FILES+=("$(readlink -f "$f")"); done; set -- "${FILES[@]}"
cd "$(dirname "$(readlink -f "$0")")/../.."
OUT="$(mktemp -d)"; trap 'rm -r "$OUT"' EXIT
podman run --rm --network=none --security-opt label=disable -v "$PWD:/work:ro" -v "$OUT:/out" -w /work "${IMAGE:-localhost/hazeron-linux-qt5}" \
	bash -c 'mkdir /tmp/t; sed "s/civilian_traffic.cpp\"/segmenttest.cpp\"/; s/ -Wl,-Bsym/ -ldl -fno-access-control -Wl,-Bsym/" hooks-src/civilian-traffic/build.sh > /tmp/t/build.sh
	cp hooks-src/civilian-traffic/*.cpp hooks-src/civilian-traffic/*.h /tmp/t/; bash /tmp/t/build.sh build/game-source-1c3109d /out/t.so'
timeout 80 env XDG_STATE_HOME="$OUT" XDG_CONFIG_HOME="$OUT" LD_PRELOAD="$OUT/t.so" "${OPENSHORES:-$HOME/.local/share/OpenShores/bin/OpenShores}" "$@" || { cat "$OUT"/*/hook.log; exit 1; }
