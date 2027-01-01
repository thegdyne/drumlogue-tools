#!/bin/bash
# Builds one of our units with Korg's SDK, checks it, and puts it in Downloads. No pass, no file. Usage: units/build.sh snap
set -euo pipefail
unit="${1:?which unit? for example: units/build.sh snap}"
here="$(cd "$(dirname "$0")" && pwd)"
out="${OUT:-$HOME/Downloads}"
[ -f "$here/$unit/config.mk" ] || { echo "No unit called $unit in $here"; exit 1; }
. "$here/lib/sdk.sh"
need_docker
if ! docker image inspect logue-sdk-dev-env:latest >/dev/null 2>&1; then
  echo "Making Korg's build tools, once only. This is a big download..."
  "$sdk/docker/build_image.sh"
fi
work="$sdk/platform/drumlogue/$unit"
rm -rf "$work"
cp -R "$here/$unit" "$work"
cp -R "$here/lib" "$work/lib"
cp "$sdk/platform/drumlogue/dummy-synth/Makefile" "$work/Makefile"
"$sdk/docker/run_cmd.sh" build "drumlogue/$unit"
built="$work/$unit.drmlgunit"
[ -s "$built" ] || { echo "It didn't build. The reason is above."; exit 1; }
sound=""; if grep -q '^SOUND_CHECK := yes' "$here/$unit/config.mk"; then sound=sound; fi
SOUND="$sound" "$here/check.sh" "$built" || { echo "Not put in $out. The reason is above."; exit 1; }
cp "$built" "$out/"
echo "Done: $out/$unit.drmlgunit"
