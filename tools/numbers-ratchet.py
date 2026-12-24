#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/numbers-ratchet.py: a number read or written in the language of the process is red.

A plugin may give its host's whole process the user's language, and on a desktop with a decimal comma strtod then reads
"0.5" as 0 and printf writes 0.5 as "0,5". So the numbers of a host's own texts are read by phd_number_read and printed by
phd_number_print (plugin-hostd-protocol/numbers.h). In the C files it is given this tool refuses, by file and line:

  - a function that reads a number in the language of the process (atof, strtod, strtof and their like);
  - a format with %f, %e, %g or %a in a call of anything but phd_number_print: a printf, a scanf, a function of the host's
    own that prints. A literal, or a macro of any file given whose text holds one (OUTPUT_SET). Not a format: a word
    compared, and the form of a command given to protocol_add_command or standing in a table;
  - setlocale and its like: the process's language is its user's, and the thread's is numbers.h's alone.

numbers.h itself is left out. Installed (pkg-config --variable=numbersratchet plugin-hostd-protocol), so that every host on
this protocol judges its own source list with it; give it the protocol's installed headers too, for their macros.

  numbers-ratchet.py <C file>...     exit 1 and name each place
  numbers-ratchet.py --self-test     the sabotage arm: a planted case of each kind is red
"""
import os
import re
import sys

ONE_PLACE = os.path.join("plugin-hostd-protocol", "numbers.h")
READERS = {"atof", "atoff", "strtod", "strtof", "strtold", "strtod_l", "strtof_l", "strtold_l", "wcstod", "wcstof", "wcstold"}
LANGUAGE = {"setlocale", "uselocale", "newlocale", "duplocale", "freelocale"}
PRINTER, READER = "phd_number_print", "phd_number_read"
TAKES_A_WORD = {"strcmp", "strncmp", "strstr", "protocol_add_command"}
NOT_A_CALL = {"if", "while", "for", "switch", "return", "sizeof", "defined"}
FLOAT = re.compile(r"%(?:%|[-+ #0']*(?:\*|\d+)?(?:\.(?:\*|\d*))?(?:hh|h|ll|l|L|q|j|z|t)?([a-zA-Z\[]))")
TOKEN = re.compile(r'''/\*.*?\*/|//[^\n]*|L?"(?:[^"\\\n]|\\.)*"|L?'(?:[^'\\\n]|\\.)*'|[A-Za-z_]\w*|\n|[(){}\[\];#]|[^\s]''', re.S)


def is_float_format(literal):
    """Whether the text of a string literal holds a conversion of a floating number.

    PRE: literal is a string.
    POST: a text with one has a % sign; %% is none."""
    assert isinstance(literal, str), "PRE: literal is a string"
    found = any(m.group(1) in tuple("aAeEfFgG") for m in FLOAT.finditer(literal) if m.group(1))
    assert not found or "%" in literal, "POST: a text with a conversion has a % sign"
    return found


def tokens(text):
    """The (line, token) of a C text without its comments; a line that ends in a backslash goes on in the next.

    PRE: text is a string.
    POST: a list; a newline is a token of its own only where a preprocessor line ends."""
    assert isinstance(text, str), "PRE: text is a string"
    out, line, directive = [], 1, False
    for m in TOKEN.finditer(text.replace("\\\n", "\x00")):
        token = m.group(0)
        at, line = line, line + token.count("\n") + token.count("\x00")
        if token == "\n":
            if directive:
                out.append((at, token))
            directive = False
        elif not token.startswith(("/*", "//")) and token != "\x00":
            directive = directive or (token == "#" and not (out and out[-1][0] == at))
            out.append((at, token))
    assert all(n >= 1 for n, _ in out), "POST: every token has its line"
    return out


def judge(files):
    """The (file, line, what) of every number that follows the language of the process, and how many go through numbers.h.

    PRE: files maps a path to its text.
    POST: a list, empty when there is none, and a count."""
    assert all(isinstance(t, str) for t in files.values()), "PRE: every file has its text"
    found, through, forms = [], 0, {}
    read = {path: tokens(text) for path, text in files.items() if not path.endswith(ONE_PLACE)}
    for path, toks in read.items():       # the macros whose text holds a float: formats where they are used
        for k in range(len(toks) - 2):
            if toks[k][1] == "#" and toks[k + 1][1] == "define":
                name, value = toks[k + 2][1], []
                for _, token in toks[k + 3:]:
                    if token == "\n":
                        break
                    value.append(token)
                if value and all(v.startswith('"') or re.match(r"[A-Z_]\w*$", v) for v in value) and any(v.startswith('"') and is_float_format(v) for v in value):
                    forms[name] = path
    for path, toks in read.items():
        calls, form = [], False           # the open brackets, each with the function it calls, and a macro's own line
        for k, (line, token) in enumerate(toks):
            before = toks[k - 1][1] if k else ""
            if token == "\n":
                calls, form = [], False
            elif before == "define" and token in forms:
                form = True
            elif token in "([{":
                name = before if token == "(" and re.match(r"[A-Za-z_]\w*$", before) and before not in NOT_A_CALL else ""
                calls.append(name or (calls[-1] if token == "(" and calls else ""))
            elif token in ")]}":
                calls = calls[:-1]
            elif token in READERS:
                found.append((path, line, "%s reads a number in the language of the process: %s" % (token, READER)))
            elif token in LANGUAGE:
                found.append((path, line, "%s: the process's language is its user's, and the thread's is numbers.h's alone" % token))
            elif token in (PRINTER, READER):
                through += 1
            elif (token.startswith('"') and is_float_format(token) and not form) or (token in forms and before != "define"):
                call = calls[-1] if calls else ""
                if call != PRINTER and call not in TAKES_A_WORD and (call or token.startswith('"')):
                    found.append((path, line, "%s in %s follows the language of the process: %s" % (token[:60], call or "no call", PRINTER)))
    assert through >= 0 and all(len(f) == 3 for f in found), "POST: every place has its file, its line and its reason"
    return found, through


PLANTED = [
    ("a reader", "double v(const char *t) { return atof(t); }\n", 1),
    ("a printf", "void p(double v)\n{\n    printf(\"%.4f\\n\", v);\n}\n", 3),
    ("a printer of the host's own", "void say(const char *f, ...);\nvoid p(double v) { say(\"cost %.9g\", v); }\n", 2),
    ("a scanf", "int s(const char *t, float *v) { return sscanf(t, \"%*s %f\", v); }\n", 1),
    ("a macro's text", "#define ONE \\\n    \"set %s %f\"\nvoid p(char *b, double v) { snprintf(b, 9, ONE, \"a\", v); }\n", 3),
    ("a format kept in a variable", "const char *f = \"%g\";\n", 1),
    ("a choice of two formats", "void p(char *b, double v, int s) { snprintf(b, 9, (s ? \"%e\" : \"x\"), v); }\n", 1),
    ("the process's language", "void l(void) { setlocale(6, \"C\"); }\n", 1),
]
GREEN = """/* atof and "%f" in a comment; */ // strtod
#define SET "set %s %f"
#define TWICE(x) ((x) * 2)
static const char *const forms[] = { SET, "100%% full", "%d" };
void g(char *b, const char *t, double v)
{
    phd_number_print(b, 9, t[0] ? "%g" : "%.4f", phd_number_read(t, 0));
    phd_number_print(b, 9, SET, t, v);
    protocol_add_command(SET, 0);
    if (!strcmp(t, "%f")) snprintf(b, 9, "%d%%, %5s %c", TWICE(3), t, 'f');
}
"""


def self_test():
    """The sabotage arm.

    PRE: none.
    POST: 0 when the clean file is green and each planted case is red at its line, else 1 and each one said."""
    failures = []
    found, through = judge({"green.c": GREEN})
    if found or through != 3:
        failures.append("a file that has its numbers through numbers.h: %s, %d calls" % (found, through))
    for what, text, line in PLANTED:
        found, _ = judge({"green.c": GREEN, "planted.c": text})
        if [(p, n) for p, n, _ in found] != [("planted.c", line)]:
            failures.append("%s, planted at line %d: %s" % (what, line, found or "not found"))
    found, _ = judge({ONE_PLACE: "double v(const char *t) { return strtod(t, 0); }\n"})
    if found:
        failures.append("numbers.h is the one place: %s" % found)
    for failure in failures:
        print("self-test FAIL: " + failure)
    if not failures:
        print("self-test ok: %d planted cases red, each at its line, a clean file and numbers.h green" % len(PLANTED))
    status = 1 if failures else 0
    assert status == 0 or failures, "POST: red only with a failure said"
    return status


def main(argv):
    """Judge the files, or run the self-test.

    PRE: argv is the command line without the program name.
    POST: 0 green, 1 a number that follows the language of the process, or the self-test failed."""
    assert isinstance(argv, list), "PRE: argv is a list of strings"
    if argv == ["--self-test"]:
        return self_test()
    if not argv or any(a.startswith("-") for a in argv):
        sys.exit(__doc__)
    found, through = judge({path: open(path, encoding="utf-8").read() for path in argv})
    for path, line, what in found:
        print("numbers-ratchet: %s:%d: %s" % (path, line, what))
    if not found:
        print("numbers-ratchet: %d files, every number of theirs through numbers.h, %d calls of it" % (len(argv), through))
    status = 1 if found else 0
    assert status in (0, 1), "POST: 0 green or 1 red"
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
