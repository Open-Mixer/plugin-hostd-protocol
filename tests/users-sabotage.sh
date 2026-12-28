#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# who the ports serve (tests/users-test.c): each arm breaks one rule in a scratch copy of the sources, and the test built
# over that copy must fail on the check named. The arms of a second user need root, as the test does. No arm breaks the last
# look of peer_user (the connection still up after the answer): the reset it is for would have to come between two calls.
#
#   users-sabotage.sh "<cc>" "<cflags>"
set -eu
cc=$1
cflags=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
failed=0

# <the check that must fail> <the code> <a mutant> [sock_diag: only where the kernel finds sockets by it]
sabotage() {
    rm -rf "$work/tree"
    mkdir -p "$work/tree"
    cp -r src include tests "$work/tree/"
    FIXED=$2 MUTANT=$3 python3 - "$work/tree/src/socket.c" <<'PY' || { echo "FAIL $1: the code is not in src/socket.c"; failed=1; return; }
import os, sys
text = open(sys.argv[1]).read()
if text.count(os.environ["FIXED"]) != 1:
    sys.exit(1)
open(sys.argv[1], "w").write(text.replace(os.environ["FIXED"], os.environ["MUTANT"]))
PY
    # shellcheck disable=SC2086
    (cd "$work/tree" && $cc $cflags -o users-test tests/users-test.c) \
        || { echo "FAIL $1: the sabotaged tree does not build"; failed=1; return; }
    (cd "$work/tree" && ./users-test) >"$work/log" 2>/dev/null || true
    if grep -qF "FAILED   $1" "$work/log"; then
        echo "ok   red: $1"
    elif [ "${4-}" = sock_diag ] && grep -q "^SKIP the arm of a sock_diag" "$work/log"; then
        echo "SKIP $1: this kernel has no sock_diag that finds sockets"
    else
        echo "FAIL still green: $1"
        failed=1
    fi
}

sabotage "an HTTP request is closed and the command in its body" 'if (is_http_request(buffer, used))' 'if (0)'
sabotage "an HTTP request that comes in pieces" 'if (first && (memchr' 'if (first && (first = 0, 1) && (memchr'
sabotage "a request line its client ends there" 'used > 0 && !(first && is_http_request(buffer, used))' 'used > 0'
sabotage "a command that names HTTP" "if (i == 0 || i == size || bytes[i] != ' ')" 'if (i == size)'
if [ "$(id -u)" = 0 ]; then
    sabotage "another user's connection is closed" 'if (!served)' 'served = 1; if (0)'
    sabotage "another user's feedback connection" 'fbclientfd = accept_served(' 'fbclientfd = accept4(g_fbserverfd, NULL, NULL, 0); (void)('
    sabotage "the process's own user is served" 'uid == (unsigned int) geteuid()' '0'
    sabotage "root is served" '(uid == 0 || ' '(0 || '
    sabotage "a user of socket_serve_user is served" 'served = g_users[i] == uid' 'served = 0'
    sabotage "on a socket that does not wait" '        errno = EACCES;
' ''
    sabotage "on an address that is not loopback" '>> 24 == IN_LOOPBACKNET' '!= 1'
else
    echo "SKIP the arms with a second user: they need root"
fi
sabotage "user 0 of a socket no process holds" 'uid != 0 || inode != 0' '1 || inode'
sabotage "a row no process owns" 'uid != 0 || inode != 0' '1 || inode'
sabotage "the user at the other end is named (no sock_diag)" 'else if (asked == DIAG_ABSENT)' 'else if (0)'
sabotage "the user at the other end is named (no TCP in sock_diag)" '        asked = DIAG_ABSENT;' '        asked = DIAG_NO_SOCKET;' sock_diag
sabotage "a socket sock_diag does not find" ' && ask_diag(&here, &there, &(struct inet_diag_msg) { 0 }) == DIAG_NO_SOCKET)' ')' sock_diag
sabotage "a row with another port of the client" 'from_port == ntohs(own->sin_port)' '1'
sabotage "a row with another port of the server" 'to_port == ntohs(other->sin_port)' '1'
sabotage "a row with another address of the client" 'from == own->sin_addr.s_addr' '1'
sabotage "a row with another address of the server" 'to == other->sin_addr.s_addr' '1'
sabotage "a row cut short" "strchr(row, '\\n') == NULL ||" ''
sabotage "a row without its inode" '&inode) != 6)' '&inode) < 5)'
sabotage "a missing table" '    if (table == NULL)
        return -1;' '    if (table == NULL)
        return 0;'
sabotage "SOCKET_USERS_MAX users are taken" '        if (g_users[i] == uid)
            return 0;' ';'

exit $failed
