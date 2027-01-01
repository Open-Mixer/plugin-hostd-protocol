#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# The declared type of controller_set's word (protocol/plugin-hostd-protocol.json arg_types.node-group) takes what the
# daemon takes: node_group= and 1 to 63 bytes of [A-Za-z0-9._-], or node_group=- for none; nothing else.
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = json.load(open(os.path.join(ROOT, "protocol/plugin-hostd-protocol.json")))
PATTERN = re.compile("^(?:" + TABLE["arg_types"]["node-group"]["pattern"] + ")$")
VERB = next(v for v in TABLE["commands"] if v["verb"] == "controller_set")

CASES = [
    ("node_group=" + "a" * 63, True),
    ("node_group=" + "a" * 64, False),
    ("node_group=", False),
    ("node_group=-", True),
    ("node_group=--", True),
    ("node_group=dsp.1_x-y", True),
    ("node_group=a b", False),
    ("node_group=a/b", False),
    ("node_group=" + "a" * 62 + ":", False),
    ("node_group=gróp", False),
    ("group=dsp", False),
]

failed = 0
for text, want in CASES:
    got = bool(PATTERN.match(text))
    if got != want:
        print(f"FAIL {text[:40]!r}: {got}, wanted {want}")
        failed += 1
if VERB["forms"][0]["args"] != ["node-group"]:
    print("FAIL controller_set's one form is not typed node-group")
    failed += 1
sys.exit(1 if failed else print("node-group pattern: all passed"))
