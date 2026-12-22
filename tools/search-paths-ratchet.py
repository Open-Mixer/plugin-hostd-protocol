#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/search-paths-ratchet.py: a second list of default plugin search paths is red (CSD-02).

The lists are declared once, in the domain search-paths. This tool reads them (the domain of --domain, else the one of this
tree) and refuses any file of the trees it is given that holds TWO OR MORE distinct folders of one list: that is a list
written again, whatever its spelling (a C array, a JS array, a colon-joined string). One folder alone (a fixture's
/usr/lib/clap/x.clap, a doc sentence) is a mention, not a list. A file is skipped when it is under --skip (a substring of
its path, repeatable): the generated files of the declaration's owner, or a consumer's tests and prose. Source files
only: .git, node_modules, dist, build are never walked.

Installed (pkg-config --variable=searchpathsratchet plugin-hostd-protocol), it reads the installed domain: the first
directory of OMX_CONTRACT_PATH that holds search-paths/search-paths.json, else omx-contract's contract directory
(/usr/share/omx-contract/contract.d), the place plugin-hostd-protocol-contract installs it. Every repository that reads the
lists runs it over its own tree, so a list written again there is red where it is written.

  search-paths-ratchet.py [--domain <search-paths.json>] [--skip <part>]... <tree>...   exit 1 and name each file
  search-paths-ratchet.py --self-test                                                  the sabotage arm: a planted list is red
"""
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOMAIN_IN_DIR = os.path.join("search-paths", "search-paths.json")
INSTALLED_CONTRACT_DIR = "/usr/share/omx-contract/contract.d"
NEVER = {".git", "node_modules", "dist", "build", "__pycache__", ".nuxt", ".output", ".omx-preflight"}
MIN_FOLDERS = 2


def default_domain(env=None):
    """The domain the ratchet reads when --domain names none: this tree's when it is run from the source tree, else the
    installed one (OMX_CONTRACT_PATH's first holder, else omx-contract's contract directory).

    PRE: env is a mapping of environment variables (os.environ by default).
    POST: a path; it may not exist, and lists() refuses it by name then."""
    assert env is None or hasattr(env, "get"), "PRE: env is a mapping of environment variables"
    env = os.environ if env is None else env
    tree = os.path.join(HERE, "contract.d", DOMAIN_IN_DIR)
    if os.path.isfile(tree):
        return tree
    found = next((os.path.join(d, DOMAIN_IN_DIR) for d in (env.get("OMX_CONTRACT_PATH") or "").split(":")
                  if d and os.path.isfile(os.path.join(d, DOMAIN_IN_DIR))), os.path.join(INSTALLED_CONTRACT_DIR, DOMAIN_IN_DIR))
    assert found.endswith(DOMAIN_IN_DIR), "POST: a path of the domain's file"
    return found


def lists(domain):
    """The declared lists of the domain at `domain`, by kind (lv2, clap).

    PRE: domain is a readable search-paths.json.
    POST: a dict kind -> folders, in declared order."""
    assert os.path.isfile(domain), "PRE: the domain is a readable file: %s" % domain
    doc = json.load(open(domain))
    return {k: v["x-value"][k] for k, v in ((s.split("_")[-1].lower(), doc["components"]["schemas"][s]) for s in doc["components"]["schemas"])}


def scan(trees, domain, skip=()):
    """The (file, kind, folders) of every file holding MIN_FOLDERS or more distinct folders of one declared list.

    PRE: trees are directories, domain readable.
    POST: [] when no file writes a list again; one row per file and kind otherwise."""
    assert all(os.path.isdir(t) for t in trees), "PRE: every tree is a directory"
    found = []
    declared = lists(domain)
    for tree in trees:
        for root, dirs, files in os.walk(tree):
            dirs[:] = [d for d in dirs if d not in NEVER]
            for name in files:
                path = os.path.join(root, name)
                if any(s in path for s in skip):
                    continue
                try:
                    text = open(path, encoding="utf-8").read()
                except (OSError, UnicodeDecodeError):
                    continue
                for kind, folders in declared.items():
                    hit = sorted({f for f in folders if f in text})
                    # '~/.lv2' inside '/home/x/~/.lv2' never; a folder that is a prefix of another counts once each
                    if len(hit) >= MIN_FOLDERS:
                        found.append((path, kind, hit))
    return found


def self_test(domain):
    """The sabotage arm.

    PRE: the domain is readable.
    POST: 0 when a tree with one folder is green, a planted list red, and removing it green; 1 otherwise."""
    assert os.path.isfile(domain), "PRE: the domain is a readable file: %s" % domain
    folders = lists(domain)["lv2"]
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "one.ts"), "w").write('const where = "%s";\n' % folders[1])
        if scan([t], domain):
            print("self-test FAIL: a single folder is a mention, not a list")
            return 1
        planted = os.path.join(t, "list.ts")
        open(planted, "w").write("const dirs = [%s];\n" % ", ".join('"%s"' % f for f in folders[1:4]))
        if not scan([t], domain):
            print("self-test FAIL: a planted second list was not found")
            return 1
        os.remove(planted)
        if scan([t], domain):
            print("self-test FAIL: the tree is green again once the list is gone")
            return 1
    print("self-test ok: one folder green, a planted list red, removed green")
    return 0


def main(argv):
    """Run the ratchet or its self-test.

    PRE: argv is the command line without the program name.
    POST: 0 green, 1 a second list found or the self-test failed."""
    assert isinstance(argv, list), "PRE: argv is a list of strings"
    domain, skip, trees = default_domain(), [], []
    i = 0
    while i < len(argv):
        if argv[i] == "--domain":
            domain = argv[i + 1]; i += 2
        elif argv[i] == "--skip":
            skip.append(argv[i + 1]); i += 2
        elif argv[i] == "--self-test":
            return self_test(domain)
        else:
            trees.append(argv[i]); i += 1
    if not trees:
        sys.exit(__doc__)
    bad = scan(trees, domain, skip)
    for path, kind, hit in bad:
        print("search-paths-ratchet: %s writes a %s search path again (%d folders: %s ...): read the domain search-paths instead"
              % (path, kind, len(hit), ", ".join(hit[:2])))
    if not bad:
        print("search-paths-ratchet: no second list in %s" % ", ".join(trees))
    status = 1 if bad else 0
    assert status in (0, 1), "POST: 0 green or 1 red"
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
