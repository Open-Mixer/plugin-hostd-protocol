#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""The resource domain is omx-contract's data/resource-profile.json moved here, word for word (W12).

The owner ruled on 2026-12-21 (W12) that RESOURCE_KINDS, RESOURCE_UNITS,
RESOURCE_BASES and RESOURCE_HINTS leave omx-contract for this package, as the domain `resource` that omx-contract#189
(V28) prepared the format for. A move, not a change: the golden is omx-contract's data/resource-profile.json and its
catalogs' RESOURCE_* entries at a027e6b2 (release 0.29.4), frozen under tests/golden/resource/, and every item, word,
doc, English text, group, figure unit, basis, extension and translation must be the golden's, in the golden's order.
The one field the domain rules write anew is each item's `x-since`: a domain's own version (0.1.0), never
omx-contract's (#123).

    python3 tests/resource_domain_test.py [--self-test] [<repo root>]

--self-test first perturbs a scratch copy of the domain eight ways and requires each to be refused, then checks the
tree. Exit 0 equal; 1 a difference, each named; 2 usage.
"""
import copy
import json
import os
import sys

ITEMS = ['RESOURCE_KINDS', 'RESOURCE_UNITS', 'RESOURCE_BASES', 'RESOURCE_HINTS']
LANGS = ['ca', 'de', 'es', 'fr', 'it', 'pt']
ITEM_KEYS = [('groups', 'x-groups'), ('units', 'x-units'), ('bases', 'x-bases'), ('extension', 'x-extension')]
WORD_KEYS = [('group', 'x-group'), ('figureUnit', 'x-figure-unit'), ('basis', 'x-basis')]


def load(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


def problems(doc, catalogs, golden, golden_catalogs):
    """Every difference between the domain (and its catalogs) and the frozen data form, one line each."""
    out = []
    say = out.append
    if doc.get('$id') != 'https://openmixer.org/contract/resource':
        say(f'$id is {doc.get("$id")!r}, not the resource domain\'s')
    info = doc.get('info', {})
    if info.get('x-owner') != 'plugin-hostd-protocol':
        say(f'info.x-owner is {info.get("x-owner")!r}, not plugin-hostd-protocol')
    schemas = doc.get('components', {}).get('schemas', {})
    if list(schemas) != ITEMS:
        say(f'the items are {list(schemas)}, not {ITEMS} in that order')
    for name in ITEMS:
        g, d = golden[name], schemas.get(name)
        if d is None:
            continue
        if d.get('description') != g['doc']:
            say(f'{name}: description is not the doc it had')
        if d.get('x-since') != '0.1.0':
            say(f'{name}: x-since is {d.get("x-since")!r}: the domain was created with it, at its first version 0.1.0')
        for gk, dk in ITEM_KEYS:
            if g.get(gk) != d.get(dk):
                say(f'{name}: {dk} is {d.get(dk)!r}, the data form\'s {gk} was {g.get(gk)!r}')
        words = d.get('oneOf', [])
        keys = list(g['words'])
        if [w.get('title') for w in words] != keys:
            say(f'{name}: the words are {[w.get("title") for w in words]}, not {keys} in that order')
            continue
        for i, (k, gw) in enumerate(g['words'].items()):
            w = words[i]
            for want, got, what in [(gw['word'], w.get('const'), 'const'), (gw['doc'], w.get('description'), 'description'),
                                    (gw['text']['en'], w.get('x-text'), 'x-text'), (i, w.get('x-code'), 'x-code')]:
                if want != got:
                    say(f'{name}.{k}: {what} is {got!r}, the data form held {want!r}')
            for gk, dk in WORD_KEYS:
                if gw.get(gk) != w.get(dk):
                    say(f'{name}.{k}: {dk} is {w.get(dk)!r}, the data form\'s {gk} was {gw.get(gk)!r}')
    for lang in LANGS:
        want = golden_catalogs[lang]['messages']
        got = catalogs.get(lang, {}).get('messages', {})
        if list(got) != list(want):
            say(f'catalogs/{lang}.json: the keys are not the {len(want)} RESOURCE_* keys omx-contract\'s catalog held, in its order')
        for key, entry in want.items():
            if got.get(key) != entry:
                say(f'catalogs/{lang}.json: {key} is not the entry omx-contract\'s catalog held')
    return out


def read_tree(root):
    dom = os.path.join(root, 'contract.d/resource')
    doc = load(os.path.join(dom, 'resource.json'))
    catalogs = {lang: load(os.path.join(dom, 'catalogs', f'{lang}.json')) for lang in LANGS if os.path.exists(os.path.join(dom, 'catalogs', f'{lang}.json'))}
    gdir = os.path.join(root, 'tests/golden/resource')
    golden = load(os.path.join(gdir, 'resource-profile.json'))
    golden_catalogs = {lang: load(os.path.join(gdir, f'{lang}.json')) for lang in LANGS}
    return doc, catalogs, golden, golden_catalogs


def self_test(doc, catalogs, golden, golden_catalogs):
    """Each perturbation of a scratch copy must be refused: a guard that never fires is decoration."""
    def swap_words(d, c):
        o = d['components']['schemas']['RESOURCE_KINDS']['oneOf']
        o[0], o[1] = o[1], o[0]

    def swap_items(d, c):
        s = d['components']['schemas']
        d['components']['schemas'] = {k: s[k] for k in [ITEMS[1], ITEMS[0], *ITEMS[2:]]}

    def set_word(key, value):
        return lambda d, c: d['components']['schemas']['RESOURCE_HINTS']['oneOf'][0].__setitem__(key, value)

    def drop_catalog_key(d, c):
        m = c['ca']['messages']
        m.pop(next(iter(m)))

    cases = [
        ('two words swapped', swap_words),
        ('two items swapped', swap_items),
        ('a word renamed', set_word('const', 'footprint-at-ease')),
        ('a doc changed', set_word('description', 'Changed.')),
        ('an English text changed', set_word('x-text', 'Changed.')),
        ('a figure unit changed', set_word('x-figure-unit', 'frames')),
        ('the extension changed', lambda d, c: d['components']['schemas']['RESOURCE_HINTS'].__setitem__('x-extension', {'clap': 'x'})),
        ('a translation dropped', drop_catalog_key),
    ]
    bad = 0
    for what, f in cases:
        d, c = copy.deepcopy(doc), copy.deepcopy(catalogs)
        f(d, c)
        if not problems(d, c, golden, golden_catalogs):
            print(f'resource_domain_test: self-test: {what} was not refused', file=sys.stderr)
            bad = 1
        else:
            print(f'resource_domain_test: self-test: {what}: refused')
    return bad


def main(argv):
    args = [a for a in argv if a != '--self-test']
    if len(args) > 1:
        print(__doc__.split('\n\n')[2], file=sys.stderr)
        return 2
    root = args[0] if args else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    try:
        doc, catalogs, golden, golden_catalogs = read_tree(root)
    except FileNotFoundError as e:
        print(f'resource_domain_test: {e.filename} is missing: the resource domain is not here', file=sys.stderr)
        return 1
    if '--self-test' in argv and self_test(doc, catalogs, golden, golden_catalogs):
        return 1
    found = problems(doc, catalogs, golden, golden_catalogs)
    for p in found:
        print(f'resource_domain_test: {p}', file=sys.stderr)
    if found:
        return 1
    print(f'resource_domain_test: contract.d/resource holds omx-contract\'s {len(ITEMS)} resource items and their {len(LANGS)} catalogs word for word')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
