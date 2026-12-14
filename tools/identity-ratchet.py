#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""identity-ratchet.py: refuses a plugin's key (urn:clap:<id>) or address (clap:<path>#<id>) built or read by hand
outside plugin-hostd-protocol's codec, the one implementation of the domain identity's grammar (contract audit
2026-12-10, CSD-03 and CSD-04). Installed beside the protocol's data (pkg-config --variable=identityratchet
plugin-hostd-protocol); every repository that names a plugin runs it over its tree, with no allow-list.

What it refuses, in source files (.ts .mts .cts .mjs .cjs .js .py .c .h, and the single-file components of a Vue web UI), tests included:
  prefix     a quoted string that is a prefix of the grammar as it is, 'clap:' or "urn:clap:" (a prefix constant, a
             startsWith/strncmp test, a concatenation): read the name with clapKeyId / clapAddressParts instead;
  partial    a quoted prefix with the start of an id ending in '.', 'urn:clap:org.openmixer.' (a vendor test spelled
             as a key prefix): test the id clapKeyId gives;
  regex      a pattern anchored at a prefix, /^clap:(.+?)#/ or "^urn:clap:": a hand parser (it took the first '#' and
             kept the path encoded): read the name with clapAddressParts / clapKeyId;
  template   a template, f-string or format string that puts a value after a prefix, `clap:${path}#${id}`,
             f"urn:clap:{id}", "clap:%s#%s": format the name with clapKey / clapAddress.
A whole key or address written as data ('urn:clap:org.openmixer.comp' in a table, an address in a test's expected line)
is a value, not a grammar, and is not refused. A Markdown code span in a comment (`clap:`) is not a quoted string here.

  identity-ratchet.py [--owner] [<tree>...]   exit 1 naming each refused line, 0 when none
  identity-ratchet.py --self-test             each rule planted in a scratch tree must be refused, a clean one passed

--owner: the tree is plugin-hostd-protocol itself, where the codec and the generated marks live (the GENERATED
IDENTITY_GRAMMAR blocks and the codec files are its, and are skipped there only).
"""
import os
import re
import subprocess
import sys
import tempfile

EXTS = (".ts", ".mts", ".cts", ".mjs", ".cjs", ".js", ".v" "ue", ".py", ".c", ".h")  # a Vue component's suffix, from parts
PREFIX = r"(?:urn:)?clap:"
RULES = (
    ("prefix", re.compile(r"""(?<![\w`])(['"])%s\1""" % PREFIX)),
    ("partial", re.compile(r"""(['"])%s[A-Za-z0-9_-]+(?:\.[A-Za-z0-9_-]+)*\.\1""" % PREFIX)),
    ("regex", re.compile(r"""[/'"`]\^%s""" % PREFIX)),
    ("template", re.compile(r"""`[^`\n]*?%s[^`\n]*?\$\{|\bf(['"])[^'"\n]*?%s[^'"\n]*?\{|(['"])%s[^'"\n]*?%%[sd]""" % (PREFIX, PREFIX, PREFIX))),
)
# the owner's own: the codec and its generator, where the grammar is implemented once
OWNER_FILES = {
    "include/plugin-hostd-protocol/surface.h", "clients/typescript/codec/src/identity.ts",
    "clients/python/plugin_hostd_protocol/__init__.py", "tools/identity-gen.py", "tools/identity-ratchet.py",
}


def files_of(tree):
    """The source files of a tree the ratchet reads. PRE: tree a directory. POST: its git-tracked (else walked) files
    with a source suffix, none under node_modules or dist, sorted."""  # noqa: D205, D209
    if not os.path.isdir(tree):
        raise SystemExit("identity-ratchet: %s is no directory" % tree)
    try:
        out = subprocess.run(["git", "-C", tree, "ls-files", "-z"], capture_output=True, check=True).stdout
        names = [n.decode("utf-8", "surrogateescape") for n in out.split(b"\0") if n]
    except (subprocess.CalledProcessError, FileNotFoundError):
        names = [os.path.relpath(os.path.join(d, f), tree) for d, _, fs in os.walk(tree) for f in fs]
    return sorted(n for n in names if n.endswith(EXTS) and "node_modules/" not in n and "/dist/" not in n
                  and not n.startswith("dist/"))


def scan(tree, owner=False):
    """Every refused line of a tree. PRE: tree a directory. POST: one "file:line: rule: text" per line a rule matches
    (the first rule only), the owner's codec files skipped when owner."""  # noqa: D205, D209
    if not os.path.isdir(tree):
        raise SystemExit("identity-ratchet: %s is no directory" % tree)
    refused = []
    for name in files_of(tree):
        if owner and name in OWNER_FILES:
            continue
        try:
            with open(os.path.join(tree, name), encoding="utf-8", errors="replace") as f:
                lines = f.read().split("\n")
        except OSError:
            continue
        for n, line in enumerate(lines, 1):
            for rule, rx in RULES:
                if rx.search(line):
                    refused.append("%s:%d: %s: %s" % (name, n, rule, line.strip()[:160]))
                    break
    return refused


PLANTS = (
    ("prefix", "a.ts", "export const CLAP_URI_PREFIX = 'urn:clap:';\n"),
    ("prefix", "b.py", 'if uri.startswith("clap:"):\n    pass\n'),
    ("prefix", "c.c", 'if (!strncmp(t, "clap:", 5)) return 1;\n'),
    ("partial", "d.ts", "const OWN = 'urn:clap:org.openmixer.';\n"),
    ("regex", "i.ts", "const m = /^clap:(.+?)(#.*)?$/.exec(uri);\n"),
    ("regex", "j.py", 'm = re.match(r"^urn:clap:(.*)", key)\n'),
    ("template", "e.ts", "const uri = `clap:${path}#${id}`;\n"),
    ("template", "f.py", 'url = f"clap:{plugin[\'path\']}#{plugin[\'id\']}"\n'),
    ("template", "g.c", 'snprintf(out, size, "urn:clap:%s", id);\n'),
    ("template", "h.mjs", "const k = `urn:clap:${id}`;\n"),
)
CLEAN = ("/** A key is `urn:clap:<id>`; the address `clap:<path>#<id>`. */\n"
         "export const COMP = 'urn:clap:org.openmixer.comp';\n"
         "const line = 'add clap:/usr/lib/clap/omx-comp.clap#org.openmixer.comp 3';\n"
         "parser.add_argument('--builds', help='clap: the CLAP builds');\n")


def self_test():
    """Each rule planted must be refused and a clean tree passed. PRE: none. POST: 0 when all hold, else 1."""
    failed = 0
    with tempfile.TemporaryDirectory() as work:
        for rule, name, text in PLANTS:
            d = os.path.join(work, rule + "-" + name)
            os.mkdir(d)
            with open(os.path.join(d, name), "w") as f:
                f.write(text)
            got = scan(d)
            if any((": %s: " % rule) in g for g in got):
                print("ok   %s planted in %s: refused" % (rule, name))
            else:
                print("FAIL %s planted in %s: not refused (%s)" % (rule, name, got))
                failed = 1
        d = os.path.join(work, "clean")
        os.mkdir(d)
        with open(os.path.join(d, "clean.ts"), "w") as f:
            f.write(CLEAN)
        got = scan(d)
        if got:
            print("FAIL a tree with only data and comments is refused: %s" % got)
            failed = 1
        else:
            print("ok   a tree with only data and comments passes")
    print("identity ratchet self-test %s" % ("FAILED" if failed else "ok"))
    return failed


def main(argv):
    """The ratchet over trees, or its self-test. PRE: argv a list of argument strings. POST: 0 when no line is refused (or the
    self-test holds), 1 naming each refused line."""  # noqa: D205, D209
    if not isinstance(argv, list):
        raise SystemExit("identity-ratchet: the arguments are a list")
    if "--self-test" in argv:
        return self_test()
    owner = "--owner" in argv
    trees = [a for a in argv if not a.startswith("--")] or ["."]
    refused = [r for t in trees for r in scan(t, owner)]
    for r in refused:
        print("identity-ratchet: %s" % r)
    if refused:
        print("identity-ratchet: %d line(s) build or read a plugin's key or address by hand: use plugin-hostd-protocol's "
              "clapKey/clapKeyId/clapAddress/clapAddressParts (C phd_clap_*, Python clap_*)" % len(refused))
        return 1
    print("identity-ratchet: no hand-built plugin key or address in %s" % " ".join(trees))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
