#!/bin/bash
# The load check itself, on Linux or inside the container. check.sh calls it. Usage: inside.sh <unit file> <Korg's common folder> [sound]
# Needs g++-arm-linux-gnueabihf, python3, and a qemu-arm built with plugins (see Dockerfile): QEMU_ARM and QEMU_PLUGIN_H say where.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; file="$(realpath "$1")"; common="$2"; facts="$here/../lib/machine.json"
qemu="${QEMU_ARM:-qemu-arm}"; t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
python3 "$here/../lib/make.py" --check
gcc -shared -fPIC -O2 -Wall -Wextra -I"${QEMU_PLUGIN_H:-/usr/local/include}" $(pkg-config --cflags glib-2.0) "$here/count.c" -o "$t/count.so"
arm-linux-gnueabihf-g++ -std=gnu++14 -O2 -Wall -Wextra -mfpu=neon-vfpv4 -I"$common" "$here/load.cc" -ldl -lpthread -o "$t/load"
if [ "${3:-}" = sound ]; then   # a unit made like Snap: does each of its types sound, and end in silence
  arm-linux-gnueabihf-g++ -std=gnu++14 -mfpu=neon -I"$common" "$here/check.cc" -ldl -o "$t/check"
  "$qemu" -cpu cortex-a7 -L /usr/arm-linux-gnueabihf "$t/check" "$file" || { echo "REFUSED: its sound isn't right"; exit 1; }
fi
run() { local name="$1"; shift; timeout 1200 "$qemu" -cpu cortex-a7 -L /usr/arm-linux-gnueabihf -plugin "$t/count.so,out=$t/$name.count" "$t/load" "$file" "$@" > "$t/$name.said" 2> "$t/$name.err" || true; touch "$t/$name.count"; }
run day
if python3 "$here/judge.py" "$facts" "$t/day.said" "$t/day.count" > "$t/first"; then
  run on "$(python3 -c "import json,sys; print(json.load(open(sys.argv[1]))['limits']['left_on_hours']['value'])" "$facts")"   # only worth doing for one that rests
  python3 "$here/judge.py" "$facts" "$t/day.said" "$t/day.count" "$t/on.said" "$t/on.count"
else cat "$t/first"; exit 1; fi
