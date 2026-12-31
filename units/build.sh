#!/bin/bash
# Builds one of our units with Korg's SDK, and puts it in Downloads. Usage: units/build.sh snap
set -euo pipefail
unit="${1:?which unit? for example: units/build.sh snap}"
here="$(cd "$(dirname "$0")" && pwd)"
sdk="${LOGUE_SDK:-$HOME/src/logue-sdk}"
commit=e78b16c6068b1c30fc072f2aebb8da5eef6c005c
out="${OUT:-$HOME/Downloads}"
[ -f "$here/$unit/config.mk" ] || { echo "No unit called $unit in $here"; exit 1; }
command -v docker >/dev/null || { echo "Docker isn't installed. Get Docker Desktop, open it once, then run this again."; exit 1; }
docker info >/dev/null 2>&1 || { echo "Docker is installed but not running. Open Docker Desktop, wait until it says running, then try again."; exit 1; }
if [ ! -d "$sdk/.git" ]; then
  echo "Getting Korg's SDK, once only..."
  git clone -q https://github.com/korginc/logue-sdk.git "$sdk"
  git -C "$sdk" checkout -q "$commit"
fi
if ! docker image inspect logue-sdk-dev-env:latest >/dev/null 2>&1; then
  echo "Making Korg's build tools, once only. This is a big download..."
  "$sdk/docker/build_image.sh"
fi
work="$sdk/platform/drumlogue/$unit"
rm -rf "$work"
cp -R "$here/$unit" "$work"
cp "$sdk/platform/drumlogue/dummy-synth/Makefile" "$work/Makefile"
"$sdk/docker/run_cmd.sh" build "drumlogue/$unit"
built="$work/$unit.drmlgunit"
[ -s "$built" ] || { echo "It didn't build. The reason is above."; exit 1; }
cp "$built" "$out/"
echo "Done: $out/$unit.drmlgunit"
