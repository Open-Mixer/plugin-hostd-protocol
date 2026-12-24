#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Every number of the protocol keeps its point in a process whose language writes a comma (numbers.h): the golden
# transcript, each command answered nine ways, is byte for byte the one of the ordinary run, the exchanges and the feedback
# lines of tests/protocol_test.c hold, and tests/decimal_point_test.c finds a plugin's own numbers as they were. The
# language is the one tools/comma-language.sh makes.
#
#   decimal-point.sh <directory of golden-run, protocol_test and decimal_point_test> <golden input>...
#
# Exit 1 on a difference; exit 2 with "NOT RUN: <why>" where no such language can be made.
set -eu
programs=$1
shift
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
sh tools/comma-language.sh "$work" || exit 2
export GOLDEN_PORT=15572 PROTOCOL_TEST_PORT=15558
failed=0

# <what> <program> [<argument>...]: its output in $work/out, its exit code in $status. It counts only when the program
# itself says that its decimal sign is a comma
run() {
    what=$1 program=$2; shift 2
    status=0
    LOCPATH="$work" LC_ALL=comma "$programs/$program" "$@" > "$work/out" 2> "$work/err" || status=$?
    grep -qx 'decimal sign ,' "$work/err" || { echo "NOT RUN: $what: the program did not speak the language made for it" >&2; exit 2; }
}
# <0 or 1>: the run's line, and on 1 the differences after it
judge() {
    if [ "$1" = 0 ]; then echo "ok   $what in a language with a decimal comma"; return; fi
    echo "FAIL $what in a language with a decimal comma (exit $status):"
    head -n 20 "$work/differences"
    failed=1
}

run "the golden transcript" golden-run "$@"
differ=0
diff tests/golden/plugin-hostd-protocol.txt "$work/out" > "$work/differences" || differ=1
[ "$status" = 0 ] || differ=1
judge $differ
for program in protocol_test decimal_point_test; do
    run "tests/$program.c" $program
    grep '^FAIL' "$work/out" > "$work/differences" || true
    differ=0
    [ "$status" = 0 ] || differ=1
    judge $differ
done
exit $failed
