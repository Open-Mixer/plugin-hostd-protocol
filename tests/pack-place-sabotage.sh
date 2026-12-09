#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# A packed worker's place, pack:<k>, is a place the codec reads (worker_list): in a scratch copy of the table whose place
# pattern does not take pack:[0-9]+, tests/codec_test.py must turn red on the fixture of a packed worker_list record.
#
#   pack-place-sabotage.sh     (PLUGIN_HOSTD_PROTOCOL_TABLE and the rest as test-codec sets them)
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
table=${PLUGIN_HOSTD_PROTOCOL_TABLE:?}
sed 's/|pack:\[0-9\]+"/"/' "$table" >"$work/table.json"
if cmp -s "$table" "$work/table.json"; then echo "FAIL the sabotage changed nothing"; exit 1; fi
if PLUGIN_HOSTD_PROTOCOL_TABLE="$work/table.json" python3 tests/codec_test.py >"$work/log" 2>&1; then
    echo "FAIL a place pattern without pack:<k> passes codec_test"; exit 1
fi
echo "ok   a place pattern without pack:<k> fails codec_test ($(grep -m1 'pack:' "$work/log" | head -c 100))"
