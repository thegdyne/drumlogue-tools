#!/bin/bash
# Builds the imitated chip, qemu-arm, with its plugins switched on: the packaged ones can't count. Once only, a few minutes.
# Usage: get-qemu.sh <folder to put bin/qemu-arm and include/qemu-plugin.h in>
# Needs git, python3 with venv, ninja, pkg-config, gcc and glib (see Dockerfile).
set -euo pipefail
to="${1:?where to?}"; commit=b2995afed254e4804611df52210067a4d5dbdf0b   # v9.2.4
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
git -c advice.detachedHead=false clone -q --depth 1 -b v9.2.4 https://github.com/qemu/qemu.git "$work/qemu"
cd "$work/qemu"
[ "$(git rev-parse HEAD)" = "$commit" ] || { echo "That isn't the qemu we expect"; exit 1; }
sed -i "/subdir('fp')/d" tests/meson.build   # a test of its own that fetches more code, and isn't needed
mkdir b && cd b
../configure --target-list=arm-linux-user --enable-plugins --without-default-features --disable-docs --disable-tools --disable-system > log 2>&1 || { tail -20 log; exit 1; }
ninja qemu-arm >> log 2>&1 || { tail -20 log; exit 1; }
mkdir -p "$to/bin" "$to/include"
cp qemu-arm "$to/bin/"; cp ../include/qemu/qemu-plugin.h "$to/include/"
echo "Ready: $to/bin/qemu-arm"
