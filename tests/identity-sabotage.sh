#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The identity grammar's guards, each sabotaged in a scratch copy of what it guards and required to turn red:
#   1. the C face's address writer leaving '%' bare (the escape skipped): tests/identity_test.py fails;
#   2. the C face's reader splitting at the FIRST '#' (a path holding '#' loses its tail): tests/identity_test.py fails;
#   3. the C face's key reader passing a non-key through (the second clapIdOf contract the console carried): identity_test fails;
#   4. the domain's address prefix changed with no render: tools/identity-gen.py --check fails.
#
#   CC=cc identity-sabotage.sh
set -eu
CC=${CC:-cc}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0
c_arm() {  # c_arm <what> <sed script over surface.h>
    mkdir -p "$work/inc/plugin-hostd-protocol"; cp include/plugin-hostd-protocol/*.h "$work/inc/plugin-hostd-protocol/"
    sed -i "$2" "$work/inc/plugin-hostd-protocol/surface.h"
    if cmp -s include/plugin-hostd-protocol/surface.h "$work/inc/plugin-hostd-protocol/surface.h"; then
        echo "FAIL $1: the sabotage changed nothing"; failed=1; return; fi
    $CC -std=gnu99 -D_GNU_SOURCE -I"$work/inc" -o "$work/dump" tests/identity_dump.c
    if IDENTITY_DUMP="$work/dump" python3 tests/identity_test.py >"$work/log" 2>&1; then
        echo "FAIL $1: identity_test passes"; failed=1
    else
        echo "ok   $1: identity_test fails ($(grep -m1 '^AssertionError' "$work/log" | head -c 90))"
    fi
}
c_arm "the escape skipped" 's/c == PHD_PIN_PATH_ESCAPE\[0\] || //'
c_arm "the id read at the first separator" 's/hash = strrchr(rest, PHD_CLAP_ID_SEPARATOR\[0\]);/hash = strchr(rest, PHD_CLAP_ID_SEPARATOR[0]);/'
c_arm "a non-key passed through" 's/? NULL : key + n;/? key : key + n;/'
mkdir -p "$work/tree"; cp -r tools contract.d include clients "$work/tree/"
sed -i 's/"addressPrefix": "clap:"/"addressPrefix": "clap-file:"/' "$work/tree/contract.d/identity/identity.json"
if python3 "$work/tree/tools/identity-gen.py" --check >"$work/log" 2>&1; then
    echo "FAIL the domain moved with no render: identity-gen --check passes"; failed=1
else
    echo "ok   the domain moved with no render: identity-gen --check fails ($(head -c 90 "$work/log"))"
fi
[ "$failed" = 0 ] && echo "identity sabotage ok" || { echo "identity sabotage FAILED"; exit 1; }
