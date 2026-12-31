#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The framing of the command socket: tests/socket_conformance.py against tests/socket-server, the library's socket_run
# and nothing else. Split writes, many commands in one write, a command of exactly the receive buffer size, clients
# that leave mid-command, the size limit, a random chunking fuzz.
#
#   socket_conformance.sh [script arguments]     (--seed N repeats a fuzz run; --only case,case)
#
# SOCKET_SERVER: the server (default tests/socket-server)   SOCKET_CONFORMANCE_PORT: its port (default 15571)
# SOCKET_CONFORMANCE_SCRIPT: the script (default tests/socket_conformance.py; the sabotage run points it at a copy)
set -u
here=$(cd "$(dirname "$0")" && pwd)
server=${SOCKET_SERVER:-$here/socket-server}
script=${SOCKET_CONFORMANCE_SCRIPT:-$here/socket_conformance.py}
port=${SOCKET_CONFORMANCE_PORT:-15571}

log=$(mktemp)
"$server" "$port" >"$log" 2>&1 &
pid=$!
trap 'kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; rm -f "$log"' EXIT
for _ in $(seq 50); do grep -q ready "$log" && break; sleep 0.1; done
grep -q ready "$log" || { echo "socket-server did not come up" >&2; cat "$log" >&2; exit 2; }

python3 -I "$script" --port "$port" --pid "$pid" --answer '^resp 0$' "$@"
status=$?
kill -0 "$pid" 2>/dev/null || { echo "socket-server is gone:"; tail -5 "$log"; status=1; }
exit $status
