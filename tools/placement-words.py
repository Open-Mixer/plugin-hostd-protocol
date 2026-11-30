#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/placement-words.py: PlacementMode and PlacementReason of both clients, written from this package's own domain
plugin-hostd-protocol (contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json, its items PLUGIN_HOSTD_PROTOCOL_PLACEMENTS
and PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS, the owner's ruling of 2026-11-30). The two blocks sit between BEGIN and END
GENERATED placement-words markers in clients/python/plugin_hostd_protocol/__init__.py and clients/typescript/codec/src/index.ts,
never edited by hand, so a controller reads the placement words from the contract and retypes none.

  placement-words.py            write both regions
  placement-words.py --check    exit 1 when a region is missing or is not what the domain gives
"""
import json
import os
import re
import sys

ROOT = os.environ.get("PLACEMENT_WORDS_ROOT") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOMAIN = "contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json"
PY = "clients/python/plugin_hostd_protocol/__init__.py"
TS = "clients/typescript/codec/src/index.ts"
NAME = "placement-words"
ITEMS = (("PlacementMode", "PLUGIN_HOSTD_PROTOCOL_PLACEMENTS", "a placement mode of add's place=, place and a rack's placement="),
         ("PlacementReason", "PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS",
          "a reason a placement reply gives, a value after ':' where the word has one"))


def fail(msg):
    sys.exit("placement-words: " + msg)


def words(doc, item):
    try:
        rows = doc["components"]["schemas"][item]["oneOf"]
    except (KeyError, TypeError):
        fail("the domain %s lacks %s" % (DOMAIN, item))
    out = []
    for w in sorted(rows, key=lambda w: w["x-code"]):
        if not re.fullmatch(r"[a-z]+(-[a-z]+)*", w["const"]) or not re.fullmatch(r"[a-z][A-Za-z]*", w["title"]):
            fail("%s: %r is no placement word" % (item, w["const"]))
        out.append((w["title"], w["const"]))
    if not out:
        fail("%s of the domain %s has no word" % (item, DOMAIN))
    return out


def banner(comment):
    return "%s BEGIN GENERATED %s (tools/placement-words.py, from this package's domain plugin-hostd-protocol): do not edit" % (comment, NAME)


def python_region(doc):
    o = [banner("#")]
    for cls, item, what in ITEMS:
        o += ["class %s:" % cls, '    """Each word of %s: %s. A controller compares against these and writes none of its own."""' % (item, what), ""]
        o += ['    %s = "%s"' % (w.upper().replace("-", "_"), w) for _, w in words(doc, item)]
        o += ["", ""]
    o = o[:-2] + ["# END GENERATED %s" % NAME]
    return "\n".join(o) + "\n"


def ts_region(doc):
    o = [banner("//")]
    for cls, item, what in ITEMS:
        o += ["/** Each word of %s: %s. A controller compares against these and writes none of its own. */" % (item, what),
              "export const %s = {" % cls]
        o += ["  %s: '%s'," % (k, w) for k, w in words(doc, item)]
        o += ["} as const;", "/** One word of %s. */" % item,
              "export type %sWord = (typeof %s)[keyof typeof %s];" % (cls, cls, cls)]
    o += ["// END GENERATED %s" % NAME]
    return "\n".join(o) + "\n"


def splice(text, region, comment, path, after):
    pat = re.compile(r"^%s BEGIN GENERATED %s.*?^%s END GENERATED %s\n" % (re.escape(comment), NAME, re.escape(comment), NAME), re.S | re.M)
    found = len(pat.findall(text))
    if found == 1:
        return pat.sub(lambda _: region, text)
    if found > 1:
        fail("%s: more than one %s region" % (path, NAME))
    # the first write: the region goes after the grouping reasons' region
    end = "%s END GENERATED %s\n" % (comment, after)
    if text.count(end) != 1:
        fail("%s: no %s region and no single %s region to put it after" % (path, NAME, after))
    return text.replace(end, end + "\n\n" + region if comment == "#" else end + "\n" + region)


def main():
    with open(os.path.join(ROOT, DOMAIN), encoding="utf-8") as f:
        doc = json.load(f)
    bad = []
    for path, region, comment in ((PY, python_region(doc), "#"), (TS, ts_region(doc), "//")):
        full = os.path.join(ROOT, path)
        text = open(full, encoding="utf-8").read()
        new = splice(text, region, comment, path, "grouping-reasons")
        if new != text:
            bad.append(path)
            if "--check" not in sys.argv:
                open(full, "w", encoding="utf-8").write(new)
    if "--check" in sys.argv and bad:
        print("placement-words: %s is not what the domain %s gives: run make gen" % (", ".join(bad), DOMAIN))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
