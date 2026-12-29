#!/usr/bin/env bash
# Tells whether the game code the hook relies on is still as it was when the hook
# was made:   ./check-source.sh [source checkout] [git ref]
# It fetches first. --record writes the present state as the known one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RECORD=0; [ "${1:-}" = --record ] && { RECORD=1; shift; }
SRC="${1:-$HOME/coding/openshores-source/OpenShoresMain-git}"; REF="${2:-origin/stable}"
git -C "$SRC" fetch -q origin || echo "(could not fetch; checking what is here)"
show() { git -C "$SRC" show "$REF:src/lib/$1" | tr -d '\r'; }
sum() { # file, start of a function ("" for the whole file)
	local text
	if [ -z "$2" ]; then text="$(show "$1")"; else
		text="$(show "$1" | awk -v s="$2" 'index($0,s)==1{p=1} p{print} p&&/^}/{exit}')"; fi
	[ -n "$text" ] && printf '%s' "$text" | sha256sum | cut -c1-16 || echo missing
}
state() {
	while IFS='|' read -r file name; do echo "$(sum "$file" "$name")|$file|$name"; done <<'L'
data/designs/auscparts.cpp|quint32 AuScHull::HullVolumeVoxels(
data/designs/auscparts.cpp|quint32 AuScParts::HullVolume() const
data/designs/auscparts.cpp|quint32 AuScParts::HullVolume(QProgressDialog
data/designs/auscparts.cpp|bool AuScHull::HullExtents(AuPoint& min, AuPoint& max) const
data/designs/auscdesign.cpp|void AuScDesign::FinalizePreview()
math/auscsilhouette.h|
math/auscsilhouette.cpp|
math/aupoint.h|
math/aumatrix4x4.h|
L
}
echo "source: $(git -C "$SRC" log -1 --format='%h %ad %s' --date=short "$REF")"
if [ $RECORD = 1 ]; then state > "$HERE/source-state.txt"; echo recorded; exit; fi
if diff "$HERE/source-state.txt" <(state); then echo "unchanged: the hook matches this source"
else echo "CHANGED: read the changes before trusting the hook with a client built from this"; exit 1; fi
