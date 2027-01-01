#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The framing of the command socket (tests/socket_conformance.py over tests/socket-server): each arm breaks one rule in a
# scratch copy of src/socket.c, and the script run against the server built over that copy must fail the case that holds
# the rule. An arm that passes is a case that guards nothing.
#
#   socket-conformance-sabotage.sh "<cc>" "<cflags>"
set -eu
cc=$1
cflags=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0
here=$(cd "$(dirname "$0")" && pwd)

# <what> <case the script must fail> <the code, as sed matches it> <a mutant>
sabotage() {
    what=$1 case=$2 fixed=$3 mutant=$4
    rm -rf "$work/tree"
    mkdir -p "$work/tree"
    cp -r src include tests "$work/tree/"
    grep -qF "$(printf '%s' "$fixed" | sed 's/\\//g')" "$work/tree/src/socket.c" || { echo "FAIL $what: the code is not in src/socket.c"; failed=1; return; }
    sed -i "s/$fixed/$mutant/" "$work/tree/src/socket.c"
    # shellcheck disable=SC2086
    (cd "$work/tree" && $cc $cflags -o socket-server tests/socket-server.c -lpthread) \
        || { echo "FAIL $what: the sabotaged tree does not build"; failed=1; return; }
    if SOCKET_SERVER="$work/tree/socket-server" "$here/socket_conformance.sh" --only "$case" >"$work/log" 2>&1; then
        echo "FAIL $what: the conformance passes"
        failed=1
    elif grep -q "^FAIL $case " "$work/log"; then
        echo "ok   $what: $case fails ($(grep -m1 "^FAIL $case " "$work/log" | head -c 100))"
    else
        echo "FAIL $what: it failed, but not in $case: $(grep -m1 '^FAIL' "$work/log" | head -c 100)"
        failed=1
    fi
}

sabotage "the unfinished tail is kept for the next read" fuzz \
    'memmove(buffer, command, used);' ''
sabotage "every command of one read is handed over" many-per-write \
    'while ((end = memchr(scan' 'if ((end = memchr(scan'
sabotage "a command longer than the buffer is read on" fuzz \
    'if (used == buffer_size - 1)' 'if (0)'
sabotage "a command that reaches the limit closes the connection" oversize \
    'if (used >= SOCKET_MSG_MAX_SIZE)' 'if (used > 2 * SOCKET_MSG_MAX_SIZE)'
sabotage "a last command the client did not terminate still runs" close-unterminated \
    'if (used > 0 \&\& !(first' 'if (0 \&\& !(first'
sabotage "a client that left in the middle of a command is done with" partial-disconnect \
    'else \/\* Client disconnected \*\/' 'else if (used > 0) continue; else'

exit $failed
