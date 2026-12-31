#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/home-ratchet.py: a host that finds the user's home or state directory with code of its own is red.

The home, the home in passwd, a folder under "~" and a path under the user's state directory are read by
plugin-hostd-protocol/home.h (phd_home, phd_home_passwd, phd_home_entry, phd_home_state_dir, phd_home_state_path). In the
C files it is given this tool refuses, by file and line:

  - a read of $HOME or of $XDG_STATE_HOME;
  - a lookup of the running user in passwd (getpwuid; a user looked up by name is another question);
  - ".local/state" typed in a string;
  - a "~" compared by hand.

home.h itself is left out, and so is a comment. Installed (pkg-config --variable=homeratchet plugin-hostd-protocol), so
that every host on this protocol judges its own sources with it.

  home-ratchet.py <C file>...     exit 1 and name each place
  home-ratchet.py --self-test     the sabotage arm: a planted case of each kind is red
"""
import os
import re
import sys

ONE_PLACE = os.path.join("plugin-hostd-protocol", "home.h")
MARKS = [
    (re.compile(r'\b(?:secure_)?getenv\s*\(\s*"HOME"\s*\)'), "$HOME is read by phd_home"),
    (re.compile(r'\b(?:secure_)?getenv\s*\(\s*"XDG_STATE_HOME"\s*\)'), "$XDG_STATE_HOME is read by phd_home_state_dir"),
    (re.compile(r"\bgetpwuid(?:_r)?\s*\("), "the user's entry in passwd is read by phd_home_passwd"),
    (re.compile(r'"[^"\n]*\.local/state'), "a path in the user's state directory is made by phd_home_state_path"),
    (re.compile(r"[!=]=\s*'~'|'~'\s*[!=]="), 'a "~" folder is read by phd_home_entry'),
]
# a string or a character stays, a comment goes, so that "http://" in a string opens none
TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|/\*.*?\*/|//[^\n]*', re.S)

PLANTED = [
    ("a read of $HOME", 'const char *f(void)\n{\n    return getenv("HOME");\n}\n', 3),
    ("a read of $XDG_STATE_HOME", 'const char *f(void)\n{\n    return getenv( "XDG_STATE_HOME" );\n}\n', 3),
    ("a lookup in passwd", "struct passwd *f(void) { return getpwuid(getuid()); }\n", 1),
    ("a state directory typed", '/* where */\nstatic const char *where = "/home/u/.local/state/host";\n', 2),
    ('a "~" compared', "int f(const char *c)\n{\n    return c[0] == '~' && c[1] == '/';\n}\n", 3),
]
GREEN = ('#include <plugin-hostd-protocol/home.h>\n/* getenv("HOME") in prose, ~/.local/state too */\n'
         'int f(char *o, size_t n) { return phd_home() ? phd_home_state_path(o, n, "http://x") : getenv("PATH") != 0; }\n')


def judge(texts):
    """The (file, line, what) of every home found by hand.

    PRE: texts is {path: text}. POST: in the order of the files and their lines; none for home.h."""
    assert isinstance(texts, dict), "PRE: texts maps a path to its text"
    found = []
    for path, text in texts.items():
        if os.path.abspath(path).endswith(os.sep + ONE_PLACE):
            continue
        code = TOKEN.sub(lambda m: m[0] if m[0][0] in "\"'" else re.sub(r"[^\n]", " ", m[0]), text)
        hits = [(code.count("\n", 0, m.start()) + 1, what) for mark, what in MARKS for m in mark.finditer(code)]
        found += [(path, line, what) for line, what in sorted(hits)]
    assert all(line > 0 for _, line, _ in found), "POST: every place has its line"
    return found


def self_test():
    """Each planted case is found at its line, a file that calls home.h and home.h itself are clean.

    PRE: none. POST: 0, or 1 with each failure said."""
    failures = []
    for what, text, line in PLANTED:
        found = judge({"green.c": GREEN, "planted.c": text})
        if [(p, n) for p, n, _ in found] != [("planted.c", line)]:
            failures.append("%s, planted at line %d: %s" % (what, line, found or "not found"))
    if judge({ONE_PLACE: PLANTED[0][1]}):
        failures.append("home.h is the one place")
    for failure in failures:
        print("self-test FAIL: " + failure)
    if not failures:
        print("self-test ok: %d planted cases red, each at its line, a clean file and home.h green" % len(PLANTED))
    status = 1 if failures else 0
    assert status == 0 or failures, "POST: red only with a failure said"
    return status


def main(argv):
    """Judge the files, or run the self-test.

    PRE: argv is the command line without the program name.
    POST: 0 green, 1 a home found by hand, or the self-test failed."""
    assert isinstance(argv, list), "PRE: argv is a list of strings"
    if argv == ["--self-test"]:
        return self_test()
    if not argv or any(a.startswith("-") for a in argv):
        sys.exit(__doc__)
    texts = {}
    for path in argv:
        with open(path, encoding="utf-8", errors="replace") as f:
            texts[path] = f.read()
    found = judge(texts)
    for path, line, what in found:
        print("home-ratchet: %s:%d: %s" % (path, line, what))
    if not found:
        print("home-ratchet: %d files, no home found by hand" % len(texts))
    status = 1 if found else 0
    assert status in (0, 1), "POST: a verdict"
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
