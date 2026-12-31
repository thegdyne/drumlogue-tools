#!/bin/bash
# Checks a unit on Linux without a drumlogue. Needs g++-arm-linux-gnueabihf and qemu-user-static. Usage: units/check/check.sh snap [preview.raw]
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"; unit="$1"; common="${LOGUE_SDK:-$HOME/src/logue-sdk}/platform/drumlogue/common"; t="$(mktemp -d)"
flags="-march=armv7-a -mtune=cortex-a7 -marm -mfloat-abi=hard -mfpu=neon-vfpv4 -Os -ftree-vectorize -funsafe-math-optimizations -ffast-math -fsigned-char -fPIC -W -Wall -Wextra -Werror -D__arm__ -D__cortex_a7__ -I$common -I$here/$unit"
arm-linux-gnueabihf-gcc -std=c11 $flags -Wno-error -c "$here/$unit/header.c" -o "$t/h.o"
arm-linux-gnueabihf-g++ -std=gnu++14 $flags -c "$here/$unit/unit.cc" -o "$t/u.o"
arm-linux-gnueabihf-g++ -shared "$t/h.o" "$t/u.o" -lm -o "$t/$unit.so"
arm-linux-gnueabihf-g++ -std=gnu++14 -mfpu=neon -I"$common" "$here/check/check.cc" -ldl -o "$t/check"
qemu-arm-static -L /usr/arm-linux-gnueabihf "$t/check" "$t/$unit.so" ${2:-}
arm-linux-gnueabihf-size "$t/$unit.so" | tail -1
