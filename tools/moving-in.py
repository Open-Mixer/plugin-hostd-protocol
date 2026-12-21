#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""The files of the installed omx-contract package whose every item a domain of this tree now declares (W12).

While an item moves here between releases (W12: the resource profile), the served
omx-contract still installs its copy, <contractdir>/omx-contract/<file>, and a read of the whole contract directory
refuses the second home (contract.item.duplicate). The checks that read the whole directory (check-contract-dir,
check-catalogs) stage omx-contract's package without these files ahead of the installed one, so each definition has
one home in the read. Once omx-contract has dropped them this prints nothing and the staged package is the installed
one less nothing.

    python3 tools/moving-in.py <contractdir> <contract.d of this tree>     one package-relative file per line

A file only part of whose items a domain here declares is no move: it is not printed, and the read names the duplicate.
Exit 0 printed (possibly nothing); 2 usage.
"""
import json
import os
import sys


def own_items(tree):
    """The item names every domain document of `tree` declares.

    PRE: tree is a directory (a contract.d).
    POST: the set of components.schemas names over <tree>/<d>/<d>.json, empty when none."""
    assert os.path.isdir(tree), "PRE: tree is a directory: %s" % tree
    names = set()
    for d in sorted(os.listdir(tree)):
        doc = os.path.join(tree, d, f'{d}.json')
        if os.path.isfile(doc):
            with open(doc, encoding='utf-8') as f:
                names.update(json.load(f).get('components', {}).get('schemas', {}))
    assert all(isinstance(n, str) for n in names), "POST: item names are strings"
    return names


def moving_in(contractdir, tree):
    """The installed omx-contract files whose every item a domain of `tree` declares.

    PRE: contractdir and tree are directories (a contract directory, a contract.d).
    POST: the sorted files of contractdir/omx-contract, relative to it and never MANIFEST.json, whose top-level items
    (at least one) are all declared by a domain of tree; [] when that package is absent."""
    assert os.path.isdir(contractdir) and os.path.isdir(tree), "PRE: both are directories: %s %s" % (contractdir, tree)
    pkg = os.path.join(contractdir, 'omx-contract')
    if not os.path.isdir(pkg):
        return []
    mine = own_items(tree)
    out = []
    for base, _, files in os.walk(pkg):
        for name in files:
            if not name.endswith('.json') or name == 'MANIFEST.json':
                continue
            path = os.path.join(base, name)
            with open(path, encoding='utf-8') as f:
                doc = json.load(f)
            items = [k for k in doc if not k.startswith('$') and k != 'render'] if isinstance(doc, dict) else []
            if items and all(k in mine for k in items):
                out.append(os.path.relpath(path, pkg))
    out.sort()
    assert 'MANIFEST.json' not in out and not any(os.path.isabs(r) for r in out), "POST: package-relative data files: %s" % out
    return out


if __name__ == '__main__':
    if len(sys.argv) != 3:
        print(__doc__.split('\n\n')[2], file=sys.stderr)
        sys.exit(2)
    for rel in moving_in(sys.argv[1], sys.argv[2]):
        print(rel)
