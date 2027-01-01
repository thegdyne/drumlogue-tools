#!/bin/bash
# Proves the check can tell good from bad. Run it after changing anything in lib/ or check/. Usage: test.sh <Korg's common folder>
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"; common="$1"; t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT; wrong=0
for one in "HEAVY Too heavy" "RESTLESS never rests" "SNEAKY thread" "GROWING memory" "ECHO never rests" "RESTED PASSED"; do
  name="${one%% *}"; want="${one#* }"
  arm-linux-gnueabihf-g++ -std=gnu++14 -O2 -Wno-missing-field-initializers -marm -mfpu=neon-vfpv4 -fPIC -shared -D"$name" -I"$common" "$here/examples.cc" -lm -lpthread -o "$t/$name.drmlgunit"
  said="$("$here/inside.sh" "$t/$name.drmlgunit" "$common")" && result=passed || result=refused
  right=refused; [ "$name" = RESTED ] && right=passed
  if [ "$result" = "$right" ] && grep -q "$want" <<<"$said"; then echo "right: $name $result ($want)"; else echo "WRONG: $name $result, wanted $right for: $want"; echo "$said"; wrong=1; fi
done
[ $wrong = 0 ] && echo "The check works"; exit $wrong
