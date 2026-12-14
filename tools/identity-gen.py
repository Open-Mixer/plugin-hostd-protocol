#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/identity-gen.py: the grammar of a plugin's identity (contract.d/identity/identity.json, IDENTITY_GRAMMAR)
written into its three faces, each between BEGIN and END GENERATED IDENTITY_GRAMMAR markers:

  include/plugin-hostd-protocol/surface.h                       PHD_CLAP_KEY_PREFIX, PHD_CLAP_URI_PREFIX, PHD_CLAP_ID_SEPARATOR,
                                                        PHD_IDENTITY_ESCAPE
  clients/typescript/codec/src/identity.ts                 CLAP_KEY_PREFIX, CLAP_PREFIX, ID_SEPARATOR, ESCAPE
  clients/python/plugin_hostd_protocol/__init__.py      CLAP_KEY_PREFIX, CLAP_PREFIX, ID_SEPARATOR, ESCAPE

The codecs beside them (phd_clap_key_*/phd_clap_address_*, clapKey/clapAddress and their readers, clap_key/clap_address
and theirs) read only these names, so the domain is the one place the four marks are written (contract audit
2026-12-10, CSD-03/CSD-04).

  identity-gen.py            write the three files
  identity-gen.py --check    exit 1 when a file is not what the domain says
"""
import json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOMAIN = os.path.join(ROOT, "contract.d", "identity", "identity.json")
SRC = "tools/identity-gen.py, from contract.d/identity/identity.json"
# (name in the sheet, C name, TS/Python name, meaning)
ROWS = (("keyPrefix", "PHD_CLAP_KEY_PREFIX", "CLAP_KEY_PREFIX", "the prefix of a CLAP plugin's key: urn:clap:<id>"),
        ("addressPrefix", "PHD_CLAP_URI_PREFIX", "CLAP_PREFIX",
         "the prefix of a CLAP plugin's address: clap:<percent-encoded path>[#<id>]"),
        ("idSeparator", "PHD_CLAP_ID_SEPARATOR", "ID_SEPARATOR",
         "separates an address's path from its id: the last one in the address"),
        ("escape", "PHD_IDENTITY_ESCAPE", "ESCAPE", "starts a percent-encoded byte of a path: two uppercase hex digits"))


def faces(sheet):
    """The three faces of the sheet. PRE: sheet IDENTITY_GRAMMAR's x-value, with keyPrefix, addressPrefix, idSeparator
    and escape. POST: {path: (comment opener, closer, body)} for protocol.h, identity.ts and __init__.py."""  # noqa: D205, D209
    missing = [k for k, _, _, _ in ROWS if not isinstance(sheet.get(k), str) or not sheet.get(k)]
    if missing:
        raise SystemExit("identity-gen: IDENTITY_GRAMMAR has no %s" % ", ".join(missing))
    def lit(v):
        return json.dumps(v)
    def dox(m):
        # doxygen reads <id> as an HTML tag (a warning the doxygen gate refuses): \< and \> print the angle brackets
        return m.replace("<", "\\<").replace(">", "\\>")
    c = ["/** @brief %s */\n#define %s %s" % (dox(m), cn, lit(sheet[k])) for k, cn, _, m in ROWS]
    ts = ["/** %s%s */\n%sconst %s = %s;" % (m[0].upper(), m[1:], "export " if n in ("CLAP_KEY_PREFIX", "CLAP_PREFIX") else "",
                                           n, "'%s'" % sheet[k]) for k, _, n, m in ROWS]
    py = ["%s = %s  # %s" % (n, lit(sheet[k]), m) for k, _, n, m in ROWS]
    return {
        os.path.join(ROOT, "include", "plugin-hostd-protocol", "surface.h"): ("/* ", " */", "\n".join(c)),
        os.path.join(ROOT, "clients", "typescript", "codec", "src", "identity.ts"): ("// ", "", "\n".join(ts)),
        os.path.join(ROOT, "clients", "python", "plugin_hostd_protocol", "__init__.py"): ("# ", "", "\n".join(py)),
    }


def render(text, path, opener, closer, body):
    """A file with its generated block replaced. PRE: text holds the block's markers once. POST: text with body
    between them; exits naming the file when the markers are not there once."""  # noqa: D205, D209
    if not isinstance(text, str):
        raise SystemExit("identity-gen: %s did not read as text" % path)
    begin = "%sBEGIN GENERATED IDENTITY_GRAMMAR: %s%s" % (opener, SRC, closer)
    end = "%sEND GENERATED IDENTITY_GRAMMAR%s" % (opener, closer)
    marked = re.compile(re.escape(opener) + r"BEGIN GENERATED IDENTITY_GRAMMAR:.*?" + re.escape(end), re.S)
    out, n = marked.subn(lambda m: "%s\n%s\n%s" % (begin, body, end), text)
    if n != 1:
        sys.exit("identity-gen: the generated block IDENTITY_GRAMMAR is not once in %s" % os.path.relpath(path, ROOT))
    return out


def main():
    """Write or check the three faces. PRE: none. POST: 0 when they are written or current, 1 naming the stale ones
    under --check."""  # noqa: D205, D209
    sheet = json.load(open(DOMAIN))["components"]["schemas"]["IDENTITY_GRAMMAR"]["x-value"]
    stale = []
    for path, (opener, closer, body) in faces(sheet).items():
        text = open(path, encoding="utf-8").read()
        out = render(text, path, opener, closer, body)
        if out == text:
            continue
        if "--check" in sys.argv:
            stale.append(os.path.relpath(path, ROOT))
        else:
            open(path, "w", encoding="utf-8").write(out)
    if stale:
        print("identity-gen: %s is not the render of contract.d/identity/identity.json: run make gen" % ", ".join(stale))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
