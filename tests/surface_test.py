#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tests/surface_test.py: protocol/plugin-hostd.json's surface section is the compiler's (CSD-08).

A reader of the protocol reads that section in place of the headers, so it must hold what cc makes of them:
  - every name tools/surface_names.h lists is in defines or not_values (nothing left out silently);
  - a probe compiled against the same headers prints a sample of the defines (an octal number, a string joined from
    macros, an integer, the protocol version), the first row of PHD_ERRORS and an _INIT list's length, and the JSON
    holds exactly those values (PHD_DIR_MODE 0700 is 448: the console's old header expander read it as 700);
  - sabotage: a value changed in a copy of the JSON is found by the same comparison.

  surface_test.py <protocol-gen binary>
"""
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROBE = r'''
#include <stdio.h>
#include <plugin-hostd-protocol/surface.h>
#define FIRST(n, c, ...) printf("PHD_ERRORS0 %s %d\n", #n, (int)(c));
static int first_done;
#define ONCE(...) if (!first_done) { first_done = 1; FIRST(__VA_ARGS__) }
int main(void)
{
    static const char *const ext[] = OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_INIT;
    printf("PHD_DIR_MODE %d\n", (int)(PHD_DIR_MODE));
    printf("PHD_LINE_MAX %d\n", (int)(PHD_LINE_MAX));
    printf("PLUGIN_HOSTD_PROTOCOL_VERSION %d\n", (int)(PLUGIN_HOSTD_PROTOCOL_VERSION));
    printf("PHD_PLACEMENT_SYNTAX %s\n", PHD_PLACEMENT_SYNTAX);
    printf("EXTENSIONS %d\n", (int)(sizeof(ext) / sizeof(ext[0])));
    PHD_ERRORS(ONCE)
    return 0;
}
'''


def probe(tmp):
    """What cc makes of the sampled names.

    PRE: tmp is a writable directory.
    POST: a dict name -> value as printed (strings), or SystemExit when the probe does not build."""
    assert os.path.isdir(tmp), "PRE: tmp is a directory"
    src, exe = os.path.join(tmp, "probe.c"), os.path.join(tmp, "probe")
    open(src, "w").write(PROBE)
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu99", "-I" + os.path.join(ROOT, "include"), "-o", exe, src], check=True)
    out = {}
    for line in subprocess.run([exe], capture_output=True, text=True, check=True).stdout.splitlines():
        name, value = line.split(" ", 1)
        out[name] = value
    assert out, "POST: the probe printed its sample"
    return out


def problems(doc, seen):
    """Each way the JSON's surface differs from the probe or the names.

    PRE: doc is the parsed JSON, seen probe()'s answer.
    POST: a list of sentences, [] when the surface is the compiler's."""
    assert isinstance(doc, dict) and isinstance(seen, dict), "PRE: a document and a probe"
    s = doc.get("surface", {})
    defs, nv, lib = dict(s.get("defines", [])), dict(s.get("not_values", [])), dict(s.get("library", []))
    tables = dict(s.get("tables", []))
    bad = []
    listed = re.findall(r"^    X\((\w+)\) \\$", open(os.path.join(ROOT, "tools", "surface_names.h")).read(), re.M)
    for name in listed:
        if not name.startswith(("OMX_VERB_", "OMX_REPLY_", "OMX_PLUGIN_HOSTD")) \
                and name not in defs and name not in nv and name not in tables:
            bad.append("%s is listed and in no member of the surface" % name)
    for name in ("PHD_DIR_MODE", "PHD_LINE_MAX", "PLUGIN_HOSTD_PROTOCOL_VERSION"):
        if defs.get(name) != int(seen[name]):
            bad.append("%s: the JSON holds %r, cc makes %s" % (name, defs.get(name), seen[name]))
    if defs.get("PHD_PLACEMENT_SYNTAX") != seen["PHD_PLACEMENT_SYNTAX"]:
        bad.append("PHD_PLACEMENT_SYNTAX: the JSON holds %r, cc makes %r" % (defs.get("PHD_PLACEMENT_SYNTAX"), seen["PHD_PLACEMENT_SYNTAX"]))
    name, code = seen["PHD_ERRORS0"].split(" ")
    row = (tables.get("PHD_ERRORS") or [[None, None]])[0]
    if row[:2] != [name, int(code)]:
        bad.append("PHD_ERRORS row 1: the JSON holds %r, cc makes %s %s" % (row[:2], name, code))
    if len(lib.get("OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_INIT", [])) != int(seen["EXTENSIONS"]):
        bad.append("OMX_PLUGIN_HOSTD_PROTOCOL_EXTENSIONS_INIT: not the %s the compiler counts" % seen["EXTENSIONS"])
    assert all(isinstance(b, str) for b in bad), "POST: sentences"
    return bad


def main(argv):
    """Generate, compare, sabotage.

    PRE: argv[0] is the protocol-gen binary.
    POST: 0 when the surface is the compiler's and a changed value is found; 1 otherwise."""
    assert len(argv) == 1, "PRE: usage surface_test.py <protocol-gen>"
    doc = json.loads(subprocess.run([argv[0], "json"], capture_output=True, text=True, check=True).stdout)
    with tempfile.TemporaryDirectory() as tmp:
        seen = probe(tmp)
    bad = problems(doc, seen)
    for b in bad:
        print("FAIL surface: " + b)
    moved = json.loads(json.dumps(doc))
    moved["surface"]["defines"] = [[n, (v + 1 if n == "PHD_DIR_MODE" else v)] for n, v in moved["surface"]["defines"]]
    caught = bool(problems(moved, seen))
    print(("ok   " if caught else "FAIL ") + "surface sabotage: PHD_DIR_MODE moved in a copy is %s" % ("red" if caught else "STAYED GREEN"))
    if not bad:
        print("ok   surface: %d defines, %d tables, %d library words, the compiler's; PHD_DIR_MODE %s" %
              (len(doc["surface"]["defines"]), len(doc["surface"]["tables"]), len(doc["surface"]["library"]), seen["PHD_DIR_MODE"]))
    status = 0 if (not bad and caught) else 1
    assert status in (0, 1), "POST: 0 or 1"
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
