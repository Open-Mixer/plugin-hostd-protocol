# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""The identity grammar's C face (protocol.h: phd_clap_key_format, phd_clap_key_id, phd_clap_address_format,
phd_clap_address_parse, phd_clap_address_plain) on the cases both clients answer (clients/fixtures/codec.json, every clap_* op), through
tests/identity_dump.c: the three faces give one answer, a key and an address round-trip a path with spaces, a '#', a '%'
and non-ASCII bytes, and the C face refuses what the clients refuse (an escaped NUL, a bare '%', an empty path or id).

  IDENTITY_DUMP=<binary> python3 tests/identity_test.py"""  # noqa: D205, D209
import json
import os
import re
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
DUMP = os.environ.get("IDENTITY_DUMP") or os.path.join(HERE, "identity_dump")
FIXTURES = os.path.join(HERE, "..", "clients", "fixtures", "codec.json")
US = "\x1f"  # the field separator of identity_dump: a path may hold a tab
OPS = ("clap_key", "clap_key_id", "clap_address", "clap_address_parts", "pin_key")


def ask(cases):
    lines = []
    for c in cases:
        args = c["in"] if isinstance(c["in"], list) else [c["in"]]
        lines.append(US.join([c["op"]] + [a for a in args if a is not None]))
    out = subprocess.run([DUMP], input="\n".join(lines) + "\n", capture_output=True, text=True, check=True).stdout
    return out.splitlines()


def expected(case):
    if case.get("error"):
        return "error"
    e = case["expect"]
    if e is None:
        return "none"
    if isinstance(e, dict):
        return US.join(["ok", e["path"]] + ([e["id"]] if "id" in e else []))
    return "ok" + US + e


class CFace(unittest.TestCase):
    def test_the_c_face_answers_every_identity_case_as_the_clients_do(self):
        with open(FIXTURES, encoding="utf-8") as f:
            cases = [c for c in json.load(f)["cases"] if c["op"] in OPS]
        self.assertGreaterEqual(len(cases), 20, "the identity cases of codec.json are gone")
        got = ask(cases)
        self.assertEqual(len(got), len(cases))
        for case, line in zip(cases, got):
            with self.subTest(op=case["op"], arg=case["in"]):
                self.assertEqual(line, expected(case))

    def test_a_path_round_trips_through_its_address(self):
        paths = ["/home/a b/My  Synth.clap", "/opt/#1/x#y.clap", "/x/100%.clap", "/usr/lib/clap/Café Délai ß.clap",
                 "/x/%41.clap", "/x/tab\there.clap"]
        cases = [{"op": "clap_address", "in": [p, "org.example.synth"]} for p in paths]
        addresses = [line.split(US, 1)[1] for line in ask(cases)]
        back = ask([{"op": "clap_address_parts", "in": a} for a in addresses])
        self.assertEqual(back, [US.join(["ok", p, "org.example.synth"]) for p in paths])


class NodeFree(unittest.TestCase):
    def test_the_typescript_face_imports_no_node_builtin(self):
        """The package's ./identity export is what a browser bundle imports (a console's catalog, its web UI): it
        and what it imports read nothing but each other, never node:fs, the table or the contract directory."""
        src = os.path.join(HERE, "..", "clients", "typescript", "codec", "src")
        seen, todo = set(), ["identity.ts"]
        while todo:
            name = todo.pop()
            if name in seen:
                continue
            seen.add(name)
            with open(os.path.join(src, name), encoding="utf-8") as f:
                for spec in re.findall(r"""^\s*(?:import|export)\b[^'"]*?from\s+['"]([^'"]+)['"]""", f.read(), re.M):
                    self.assertTrue(spec.startswith("./"), "%s imports %s: the identity face must be node-free" % (name, spec))
                    todo.append(spec[2:].replace(".js", ".ts"))
        self.assertEqual(seen, {"identity.ts", "errors.ts"})


if __name__ == "__main__":
    sys.exit(unittest.main())
