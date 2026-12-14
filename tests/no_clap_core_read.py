#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tests/no_clap_core_read.py: this tree's build reads nothing of omx-clap-core (#67).

The release chain publishes inside out: this protocol first, omx-clap-core after it, reading it. A build of this tree
that reads omx-clap-core is a cycle the chain can only bootstrap from an already-served release, so what the two share
(the domain host, the hosts a verb names, the verbs both hosts answer) is this tree's, and omx-clap-core reads it from
here. Refused, by file and line:
  - a package of omx-clap-core (omx-clap-*) among the relations of the spec (BuildRequires, Requires) or of
    debian/control (Build-Depends, Depends);
  - an info.x-requires of a domain under contract.d that names a domain this tree does not ship, or that is no
    non-empty list of names (the old map of floors, or []);
  - a Makefile line (not a comment) or a workflow line that names omx-clap-core, its package or its contract
    (omx-clap, omx_clap, contract.d/omx-clap, CLAP_CORE_REF, clap-core-ref); the worker's name omx-clap-host is a
    word of the protocol, not a read, and so is this check's own name;
  - a header rendered from omx-clap's package (include/plugin-hostd-protocol/omx_clap_*.h), or a C file that includes one;
  - a source of the table protocol/plugin-hostd-protocol.json that is no file of this tree.
Usage: no_clap_core_read.py [root]. Each fault is planted in memory, and must be seen, as a finding the tree itself does not have, before the tree is
trusted.
"""
import glob
import json
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLAP_PACKAGE = re.compile(r"(?<![\w-])omx-clap(?:-[a-z0-9]+)*")
# the check's own name (test-no-clap-core-read, tests/no_clap_core_read.py) is no read of omx-clap-core
CLAP_WORD = re.compile(r"omx[-_]clap(?!-host\b)|(?<!no-)clap-core|(?<!no_)clap_core|CLAP_CORE")
failures = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def live(text):
    """(number, line) of each line that is not a comment, numbered as the file numbers it"""
    return [(n, line) for n, line in enumerate(text.splitlines(), 1) if not line.lstrip().startswith("#")]


def tree():
    """the files the checks read, {relative path: text}"""
    files = {}
    for rel in ["packaging/plugin-hostd-protocol.spec", "debian/control", "Makefile",
                "protocol/plugin-hostd-protocol.json"]:
        files[rel] = read(rel)
    for pattern in ["contract.d/*/*.json", ".github/workflows/*.yml", "src/*.c", "src/*.h", "include/*.h",
                    "include/plugin-hostd-protocol/*.h", "tests/*.c", "tools/*.c", "fuzz/*.c"]:
        for path in sorted(glob.glob(os.path.join(ROOT, pattern))):
            files[os.path.relpath(path, ROOT)] = read(os.path.relpath(path, ROOT))
    return files


def problems(files):
    out = []
    for n, line in live(files["packaging/plugin-hostd-protocol.spec"]):
        if re.match(r"(BuildRequires|Requires)\b", line) and CLAP_PACKAGE.search(line.replace("omx-clap-host", "")):
            out.append("packaging/plugin-hostd-protocol.spec:%d: a relation to omx-clap-core's: %s" % (n, line.strip()))
    relation = None
    for n, line in enumerate(files["debian/control"].splitlines(), 1):
        if re.match(r"[A-Za-z-]+:", line):
            relation = line.split(":", 1)[0]
        if relation in ("Build-Depends", "Depends") and CLAP_PACKAGE.search(line.split(":", 1)[-1]):
            out.append("debian/control:%d: a relation to omx-clap-core's: %s" % (n, line.strip()))
    domains = {rel.split("/")[1] for rel in files if re.match(r"contract\.d/[^/]+/[^/]+\.json$", rel)}
    for rel in sorted(files):
        if re.match(r"contract\.d/[^/]+/[^/]+\.json$", rel):
            req = required_names(json.loads(files[rel]))
            if req is None:
                out.append("%s: info.x-requires is %s, not a non-empty list of names"
                           % (rel, json.dumps(json.loads(files[rel])["info"]["x-requires"])[:60]))
                continue
            for name in req:
                if name not in domains:
                    out.append("%s: info.x-requires names %s, a domain this tree does not ship" % (rel, name))
    for rel in ["Makefile"] + sorted(r for r in files if r.startswith(".github/workflows/")):
        for n, line in live(files[rel]):
            if CLAP_WORD.search(line):
                out.append("%s:%d: names omx-clap-core: %s" % (rel, n, line.strip()[:160]))
    for rel in sorted(files):
        if re.match(r"include/plugin-hostd-protocol/omx_clap_[^/]*\.h$", rel):
            out.append("%s: a header rendered from omx-clap's package" % rel)
        elif rel.endswith((".c", ".h")):
            for n, line in enumerate(files[rel].splitlines(), 1):
                if re.match(r"\s*#\s*include\s*[<\"][^>\"]*omx_clap_", line):
                    out.append("%s:%d: includes a header of omx-clap's: %s" % (rel, n, line.strip()))
    for source in json.loads(files["protocol/plugin-hostd-protocol.json"]).get("sources", []):
        if source not in files and not os.path.isfile(os.path.join(ROOT, source)):
            out.append("protocol/plugin-hostd-protocol.json: the source %s is no file of this tree" % source)
    return out


def planted(files, rel, text):
    """a copy of files with rel set to text"""
    copy = dict(files)
    copy[rel] = text
    return copy


def required_names(doc):
    """the names of a domain's info.x-requires: [] when it is absent, None when it is not a non-empty list of names
    (the old map of floors, [] or anything else), so nothing indexes a field that is not a list"""
    info = doc.get("info", {})
    if "x-requires" not in info:
        return []
    req = info["x-requires"]
    if not isinstance(req, list) or not req or not all(isinstance(n, str) for n in req):
        return None
    return req


# the refusal comes first: a domain whose x-requires is no list of names is named before any planted copy reads it
check(required_names({"info": {"x-requires": {"host": ">= 1.0.0"}}}) is None
      and required_names({"info": {"x-requires": []}}) is None and required_names({"info": {}}) == [],
      "a map and [] are no list of names, an absent x-requires is none")
files = tree()
domain = "contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json"
names = required_names(json.loads(files[domain]))
if names is None:
    check(False, "%s: info.x-requires is %s, not a non-empty list of names"
          % (domain, json.dumps(json.loads(files[domain])["info"]["x-requires"])[:60]))
    sys.exit(1)
table = json.loads(files["protocol/plugin-hostd-protocol.json"])
table["sources"] = table.get("sources", []) + ["contract.d/omx-clap/omx-clap.json"]
requires = json.loads(files[domain])
requires.setdefault("info", {})["x-requires"] = sorted(names + ["omx-clap"])
as_map = json.loads(files[domain])
as_map.setdefault("info", {})["x-requires"] = {n: ">= 1.0.0" for n in (names or ["host"])}
as_empty = json.loads(files[domain])
as_empty.setdefault("info", {})["x-requires"] = []
faults = {
    "a BuildRequires": planted(files, "packaging/plugin-hostd-protocol.spec",
                               "BuildRequires: omx-clap-contract\n" + files["packaging/plugin-hostd-protocol.spec"]),
    "a Build-Depends": planted(files, "debian/control", files["debian/control"].replace(
        "Build-Depends: ", "Build-Depends: omx-clap-contract, ", 1)),
    "an x-requires": planted(files, domain, json.dumps(requires)),
    "an x-requires map": planted(files, domain, json.dumps(as_map)),
    "an empty x-requires": planted(files, domain, json.dumps(as_empty)),
    "a Makefile render": planted(files, "Makefile", files["Makefile"]
                                 + "\t$(OMX_CONTRACT) render --target c --package omx-clap --installed --out x\n"),
    "a workflow clone": planted(files, ".github/workflows/ci.yml", files.get(".github/workflows/ci.yml", "")
                                + "          url=https://github.com/Open-Mixer/omx-clap\n"),
    "a rendered header": planted(files, "include/plugin-hostd-protocol/omx_clap_vocabulary.h", "/* rendered */\n"),
    "an include": planted(files, "src/protocol.c", '#include "plugin-hostd-protocol/omx_clap_host_verbs.h"\n'
                          + files["src/protocol.c"]),
    "a table source": planted(files, "protocol/plugin-hostd-protocol.json", json.dumps(table)),
}
bad = problems(files)
for what, copy in faults.items():
    check(bool(set(problems(copy)) - set(bad)), "the check sees %s that reads omx-clap-core" % what)
for b in bad:
    check(False, b)
if not bad:
    check(True, "the build reads nothing of omx-clap-core: no floor, relation, domain, render, clone, header or source")
sys.exit(1 if failures else 0)
