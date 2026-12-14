#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/search-paths.py: the default plugin search paths, declared once and read from there.

The lists are the items SEARCH_PATHS_LV2 and SEARCH_PATHS_CLAP of this package's domain search-paths
(contract.d/search-paths/search-paths.json). This tool writes PHD_DEFAULT_LV2_PATH and PHD_DEFAULT_CLAP_PATH of
include/plugin-hostd-protocol/search_paths.h from it, between BEGIN and END GENERATED markers, and prints a list for the scripts
that need folders and not a header.

  search-paths.py                  write search_paths.h
  search-paths.py --check          exit 1 when search_paths.h is not what the domain says
  search-paths.py --print lv2|clap one folder a line, in the order they are searched (a leading ~ as declared)
  search-paths.py --print lv2 --expand-home   the same with ~ the home of whoever runs it
"""
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "include", "plugin-hostd-protocol", "search_paths.h")
DOMAIN = os.path.join(ROOT, "contract.d", "search-paths", "search-paths.json")
# the kind of a list, its item of the domain, the define the header writes it as and the line it is documented by
KINDS = {"lv2": ("SEARCH_PATHS_LV2", "PHD_DEFAULT_LV2_PATH", "the default lv2_path: the LV2 folders, ':' separated, in the order they are searched"),
         "clap": ("SEARCH_PATHS_CLAP", "PHD_DEFAULT_CLAP_PATH", "the default clap_path: the CLAP folders, ':' separated; a leading ~ is the home of whoever reads the list")}


def folders(doc, kind):
    """The folders of one kind, in the order the domain declares them.

    PRE: kind is a key of KINDS and doc is the parsed domain.
    POST: the non-empty list of folders as declared."""
    assert kind in KINDS, "PRE: kind is lv2 or clap"
    return doc["components"]["schemas"][KINDS[kind][0]]["x-value"][kind]


def define(doc, kind):
    """The #define of one kind with its doc line.

    PRE: kind is a key of KINDS.
    POST: C text, one adjacent string literal a folder."""
    assert kind in KINDS, "PRE: kind is lv2 or clap"
    item, macro, brief = KINDS[kind]
    lines = [('"%s"' if i == 0 else '":%s"') % f for i, f in enumerate(folders(doc, kind))]
    return "/** @brief %s */\n#define %s \\\n    %s" % (brief, macro, " \\\n    ".join(lines))


def render(text, doc):
    """The header text with its generated block written from the domain.

    PRE: text holds the BEGIN/END GENERATED search-paths markers once.
    POST: text with the block replaced; exits when the markers are not once."""
    assert isinstance(text, str), "PRE: text is the header as a string"
    body = "\n\n".join(define(doc, k) for k in KINDS)
    block = ("/* BEGIN GENERATED search-paths: tools/search-paths.py, from contract.d/search-paths/search-paths.json */\n%s\n"
             "/* END GENERATED search-paths */" % body)
    out, n = re.subn(r"/\* BEGIN GENERATED search-paths:.*?/\* END GENERATED search-paths \*/", lambda m: block, text, flags=re.S)
    if n != 1:
        sys.exit("search-paths: the generated block is not once in %s" % HEADER)
    return out


def main(argv):
    """Write, check or print.

    PRE: argv is the command line without the program name.
    POST: 0 done, 1 --check found the header stale."""
    assert isinstance(argv, list), "PRE: argv is a list of strings"
    doc = json.load(open(DOMAIN))
    if "--print" in argv:
        kind = argv[argv.index("--print") + 1]
        if kind not in KINDS:
            sys.exit("search-paths: --print takes lv2 or clap")
        home = os.path.expanduser("~")
        for f in folders(doc, kind):
            print(home + f[1:] if "--expand-home" in argv and f.startswith("~") else f)
        return 0
    text = open(HEADER).read()
    out = render(text, doc)
    if "--check" in argv:
        if out != text:
            print("search-paths: include/plugin-hostd-protocol/search_paths.h is not the render of contract.d/search-paths/search-paths.json: run make gen")
            return 1
        return 0
    open(HEADER, "w").write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
