#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2027 Pau Aliagas <linuxnow@gmail.com>
"""find() of the Python client on tests/find-cases.json, the cases the TypeScript client runs too (find_test.mjs): each
runs a real stand-in for plugin-hostd. Then what the cases cannot hold: the environment and PATH the caller gives.

  find_test.py              (make test-client)
"""
import json
import os
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "clients", "python"))
import plugin_hostd_client  # noqa: E402

with open(os.path.join(HERE, "find-cases.json"), encoding="utf-8") as f:
    CASES = json.load(f)["cases"]


def group_lives(pgid):
    """True while a process of the group runs: one that is ended and not yet reaped by init counts for none."""
    for p in filter(str.isdigit, os.listdir("/proc")):
        try:
            with open("/proc/%s/stat" % p) as s:
                state, _, group = s.read().rpartition(")")[2].split()[:3]
        except OSError:
            continue
        if int(group) == pgid and state != "Z":
            return True
    return False


class Find(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.dir = d.name

    def stand_in(self, body):
        path = os.path.join(self.dir, "plugin-hostd")
        with open(path, "w") as s:
            s.write("#!/bin/sh\n" + body + "\n")
        os.chmod(path, 0o755)
        return path

    def test_cases(self):
        for case in CASES:
            with self.subTest(case["name"]):
                program = case.get("program") or self.stand_in(case["script"])
                start = time.monotonic()
                got = plugin_hostd_client.find(program, timeout=case.get("timeout", 5.0))
                took = time.monotonic() - start
                want = dict(case["want"], message=case["want"]["message"].replace("{program}", program))
                self.assertEqual(got._asdict(), want)
                if case.get("ends"):
                    self.assertLess(took, 5)
                    with open(program + ".pid") as s:
                        pgid = int(s.read())
                    end = time.monotonic() + 5
                    while group_lives(pgid) and time.monotonic() < end:
                        time.sleep(0.02)
                    self.assertFalse(group_lives(pgid), "the stuck program or its child still runs")

    def test_environment(self):
        """The environment given is the program's whole environment, and its PATH is where the default name is looked for."""
        self.stand_in('[ -z "$FIND_TEST_OWN" ] && [ "$PIPEWIRE_REMOTE" = other ] && echo 7 5555 5556')
        os.environ["FIND_TEST_OWN"] = "1"
        self.addCleanup(os.environ.pop, "FIND_TEST_OWN")
        env = {"PATH": self.dir, "PIPEWIRE_REMOTE": "other"}
        self.assertEqual(plugin_hostd_client.find(env=env).pid, 7)
        self.assertEqual(plugin_hostd_client.find(env={"PATH": "/nonexistent"}).status, "unsupported")


if __name__ == "__main__":
    unittest.main()
