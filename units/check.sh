#!/bin/bash
# Is this unit safe to leave on the drumlogue? Takes any finished unit, old or new, ours or not. No drumlogue needed.
# Usage: units/check.sh ~/Downloads/snap.drmlgunit [more files]      units/check.sh --prove   tests the check itself
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
[ $# -gt 0 ] || { sed -n 2,3p "$0"; exit 1; }
. "$here/lib/sdk.sh"
common="$sdk/platform/drumlogue/common"
if [ -z "${QEMU_ARM:-}" ]; then   # on Linux with the tools already there, QEMU_ARM says where, and Docker isn't needed
  need_docker
  image="drumlogue-check:$(cat "$here/check/Dockerfile" "$here/check/get-qemu.sh" | cksum | cut -d' ' -f1)"
  docker image inspect "$image" >/dev/null 2>&1 || { echo "Making the imitated drumlogue chip, once only. This takes a few minutes..."; docker build -q -t "$image" "$here/check" >/dev/null; }
fi
go() { # script, unit file or nothing
  local script="$1" file="${2:-}"
  if [ -n "${QEMU_ARM:-}" ]; then
    if [ -n "$file" ]; then "$here/check/$script" "$file" "$common" ${SOUND:-}; else "$here/check/$script" "$common"; fi
  elif [ -n "$file" ]; then
    docker run --rm -v "$here:/units:ro" -v "$common:/common:ro" -v "$(cd "$(dirname "$file")" && pwd):/file:ro" "$image" "/units/check/$script" "/file/$(basename "$file")" /common ${SOUND:-}
  else docker run --rm -v "$here:/units:ro" -v "$common:/common:ro" "$image" "/units/check/$script" /common; fi
}
if [ "$1" = --prove ]; then go test.sh; exit; fi
bad=0
for file in "$@"; do
  [ -s "$file" ] || { echo "No file called $file"; bad=1; continue; }
  echo "Checking $(basename "$file"): a day of being played hard and left alone. About a minute..."
  go inside.sh "$file" || bad=1
done
exit $bad
