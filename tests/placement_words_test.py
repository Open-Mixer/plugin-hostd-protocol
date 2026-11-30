#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tests/placement_words_test.py: PlacementMode and PlacementReason of both clients are the domain's words, and
tools/placement-words.py --check goes red on a copy whose domain changed a word, dropped one or added one, and on a
client region edited by hand (plugin-hostd-protocol#216)."""
import json
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(ROOT, "tools", "placement-words.py")
DOMAIN = "contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json"
CLIENTS = ("clients/python/plugin_hostd_protocol/__init__.py", "clients/typescript/codec/src/index.ts")
bad = 0


def check(root):
    env = dict(os.environ, PLACEMENT_WORDS_ROOT=root)
    return subprocess.run([sys.executable, TOOL, "--check"], env=env, capture_output=True, text=True).returncode


def copy():
    tmp = tempfile.mkdtemp()
    for p in (DOMAIN,) + CLIENTS:
        os.makedirs(os.path.dirname(os.path.join(tmp, p)), exist_ok=True)
        shutil.copy(os.path.join(ROOT, p), os.path.join(tmp, p))
    return tmp


def arm(name, mutate, want):
    global bad
    tmp = copy()
    try:
        mutate(tmp)
        rc = check(tmp)
        ok = (rc == 0) == (want == "green")
        print("%s %s: --check %s" % ("ok  " if ok else "FAIL", name, "exit %d" % rc))
        bad += not ok
    finally:
        shutil.rmtree(tmp)


def domain_edit(fn):
    def mutate(tmp):
        p = os.path.join(tmp, DOMAIN)
        d = json.load(open(p))
        fn(d["components"]["schemas"])
        open(p, "w").write(json.dumps(d, indent=2) + "\n")
    return mutate


def client_edit(tmp):
    p = os.path.join(tmp, CLIENTS[0])
    s = open(p).read()
    open(p, "w").write(s.replace('NEEDS_ISOLATION = "needs-isolation"', 'NEEDS_ISOLATION = "isolated"'))


arm("the tree as it is", lambda tmp: None, "green")
arm("a mode renamed in the domain", domain_edit(lambda s: s["PLUGIN_HOSTD_PROTOCOL_PLACEMENTS"]["oneOf"][2].update(const="segment")), "red")
arm("a reason dropped from the domain", domain_edit(lambda s: s["PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS"]["oneOf"].pop()), "red")
arm("a reason added to the domain", domain_edit(lambda s: s["PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS"]["oneOf"].append(
    {"const": "made-up", "title": "madeUp", "x-code": 99})), "red")
arm("a client word retyped by hand", client_edit, "red")
sys.exit(1 if bad else 0)
