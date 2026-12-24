#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The runs of tests/decimal-point.sh can fail: in a scratch copy of the headers phd_number_read, and then phd_number_print,
# works in the language it finds, and each must turn all three runs red.
#
#   decimal-point-sabotage.sh "<golden input>..." <compiler> <its flags>...
set -eu
inputs=$1 cc=$2
shift 2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0
mkdir "$work/bin"
for arm in phd_number_read phd_number_print; do
    rm -rf "$work/include"; cp -r include "$work/include"
    header=$work/include/plugin-hostd-protocol/numbers.h
    sed -i "/$arm(/,/^}/s/uselocale(point)/uselocale((locale_t)0)/" "$header"
    if [ "$(diff include/plugin-hostd-protocol/numbers.h "$header" | grep -c '^>')" != 1 ]; then
        echo "FAIL $arm: the sabotage did not change its one line"; failed=1; continue
    fi
    $cc -I"$work/include" "$@" -o "$work/bin/decimal_point_test" tests/decimal_point_test.c
    $cc -I"$work/include" "$@" -o "$work/bin/golden-run" tests/golden.c src/*.c -lpthread -lm
    $cc -I"$work/include" "$@" -o "$work/bin/protocol_test" tests/protocol_test.c src/*.c -lpthread -lm
    status=0
    # shellcheck disable=SC2086
    sh tests/decimal-point.sh "$work/bin" $inputs > "$work/log" 2>&1 || status=$?
    if [ "$status" = 1 ] && [ "$(grep -c '^FAIL .* in a language' "$work/log")" = 3 ]; then
        echo "ok   $arm in the language it finds: all three runs are red"
    else
        echo "FAIL $arm in the language it finds (exit $status):"; grep -a '^ok\|^FAIL\|^NOT RUN' "$work/log" | head -n 5; failed=1
    fi
done
if [ "$failed" != 0 ]; then echo "decimal point sabotage FAILED"; exit 1; fi
echo "decimal point sabotage ok"
