#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# The grammar against the lines it describes, read by an ABNF parser that is not ours (python `abnf`, RFC 5234 and
# RFC 7405):
#   - every command of the scenario corpus (tests/host-scenarios.txt) is a `request` (a command, tagged or not), and
#     every reply it accepts an `answer`;
#   - every line the library answered in the golden transcript (tests/golden/plugin-hostd-protocol.txt) is an `answer`;
#   - hello and its reply, tags and tagged lines take the shapes the grammar gives them, and no other;
#   - every verb of the table, written with a value of each of its types, is its own rule and a `command`; with one
#     word short it is not;
#   - lines that are wrong in a way the grammar names are refused: no verb, a word that is not a verb, a word that is
#     not an int or a float where the format types one;
#   - the float rule takes what param_info writes for a value that is not finite.
#
#   python3 tests/grammar_test.py [<grammar>]       needs the abnf module (pip install abnf)
import json
import os
import re
import sys

try:
    from abnf.parser import Rule as _Rule, ParseError, GrammarError
except ImportError:
    sys.exit("grammar test: no python abnf module (pip install abnf); the grammar is not checked")

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GRAMMAR = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "grammar", "plugin-hostd-protocol.abnf")
TABLE = os.path.join(ROOT, "protocol", "plugin-hostd-protocol.json")

# the values the scenario runner puts in place of its words
SCENARIO_VALUES = {"$URI": "urn:golden:amp", "$BAD_URI": "urn:golden:missing", "$PARAM": "gain", "$DIR": "/tmp/state",
                   "$PORT_A": "system:capture_1", "$PORT_B": "effect_3:in"}
SAMPLE = {"int": "3", "float": "0.25", "word": '"a word"'}



class Samples(dict):
    """a sample word of an argument's type: the core types' own; a named type of the table's arg_types is one word
    to the grammar (its pattern is the table's, tests/feedback_args.py checks it); literal words a|b, the first"""

    def __missing__(self, kind):
        return kind.split("|")[0] if "|" in kind or kind not in ARG_TYPES else SAMPLE["word"]


ARG_TYPES = {}

failed = 0
checked = 0


def fail(what):
    global failed
    print("FAIL grammar: " + what)
    failed += 1


class Rule(_Rule):
    pass


with open(GRAMMAR, encoding="utf-8") as f:
    text = f.read()
# RFC 5234 ends a line with CRLF; the file is written with LF
Rule.load_grammar(text.replace("\r\n", "\n").replace("\n", "\r\n"), strict=False)


def parses(rule, line):
    global checked
    checked += 1
    try:
        Rule(rule).parse_all(line)
        return True
    except ParseError:
        return False
    except GrammarError as e:
        # a rule the grammar does not define: named, never a crash that hides the failures after it
        fail(f"{rule}: {e}")
        return False


def must(rule, line, where):
    if not parses(rule, line):
        fail(f"{where}: {line!r} is not {'an' if rule[0] in 'aeiou' else 'a'} {rule}")


def must_not(rule, line, where):
    if parses(rule, line):
        fail(f"{where}: {line!r} is {'an' if rule[0] in 'aeiou' else 'a'} {rule}, and must not be")


# ---- the scenario corpus ----
scenarios = 0
with open(os.path.join(ROOT, "tests", "host-scenarios.txt"), encoding="utf-8") as f:
    for n, line in enumerate(f, 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        command, _, replies = line.partition(" => ")
        command = re.sub(r"^@\w+ ", "", command)
        for k in sorted(SCENARIO_VALUES, key=len, reverse=True):
            command = command.replace(k, SCENARIO_VALUES[k])
        # a line of a session may carry a tag; one whose first word starts with "@" but is no tag is not a request
        if re.match(r"@[^ ]* ", command) and not parses("tag", command.split(" ", 1)[0]):
            must_not("request", command, f"host-scenarios.txt:{n}")
        else:
            must("request", command, f"host-scenarios.txt:{n}")
        for r in replies.split(" | "):
            if not r.startswith("$"):
                must("answer", r.strip(), f"host-scenarios.txt:{n}")
        scenarios += 1

# ---- what the library answered ----
def table_version():
    with open(TABLE, encoding="utf-8") as f:
        return json.load(f)["version"]


hello_answers = error_answers = 0
answers = set()
with open(os.path.join(ROOT, "tests", "golden", "plugin-hostd-protocol.txt"), encoding="utf-8") as f:
    for line in f:
        if line.startswith("< "):
            # the transcript escapes a backslash as \\ and a byte outside printable ASCII as \xNN
            raw = line[2:].rstrip("\n")
            raw = re.sub(r"\\x([0-9a-f]{2})", lambda m: chr(int(m.group(1), 16)), raw).replace("\\\\", "\\")
            answers.add(raw)
for a in sorted(answers):
    must("answer", a, "golden transcript")
    if a.startswith("resp 0 ") and a.split()[2:3] == [str(table_version())] and all(
            w in [e["word"] for e in json.load(open(TABLE, encoding="utf-8"))["extensions"]] for w in a.split()[3:]):
        hello_answers += 1

# ---- every verb of the table ----
with open(TABLE, encoding="utf-8") as f:
    table = json.load(f)
ARG_TYPES.update(table.get("arg_types", {}))
SAMPLE = Samples(SAMPLE)
forms = 0
for c in table["commands"]:
    rule = "cmd-" + c["verb"].replace("_", "-")
    # the numbers of arguments the word takes in any of its forms: a line short of one form may be another
    taken = {len(f["args"]) for f in c["forms"]}
    tails = [len(f["args"]) for f in c["forms"] if f["tail"]]
    for f in c["forms"]:
        forms += 1
        line = " ".join([c["verb"]] + [SAMPLE[a] for a in f["args"]])
        where = f"the table's {c['verb']} ({f['origin']})"
        must(rule, line, where)
        must("command", line, where)
        if f["tail"]:
            must("command", line + " more words", where + ", with its tail")
        if f["args"]:
            short = len(f["args"]) - 1
            if short not in taken and not any(short >= t for t in tails):
                must_not(rule, " ".join([c["verb"]] + [SAMPLE[a] for a in f["args"][:-1]]), where + ", short")
            for kind, wrong in (("int", "x3"), ("float", "loud")):
                if kind in f["args"]:
                    bad = [SAMPLE[a] for a in f["args"]]
                    bad[f["args"].index(kind)] = wrong
                    # another form of the same length may take a word there
                    if not any(len(g["args"]) == len(f["args"]) and g is not f for g in c["forms"]):
                        must_not(rule, " ".join([c["verb"]] + bad), where + ", a word for an " + kind)
# a word with two forms takes both, and is told apart by the number of its arguments
must("cmd-preset-show", 'preset_show "urn:preset:a"', "mod-host's preset_show <uri>")
must("cmd-preset-show", "preset_show 3 factory:1", "plugin-hostd's preset_show <instance> <key>")
must_not("cmd-preset-show", "preset_show x3 factory:1", "preset_show <instance> <key> with a word for the instance")
for f_ in table["feedback"]:
    must("feedback", " ".join([f_["line"]] + [SAMPLE[a] for a in (f_["args"] or [])]), f"the table's {f_['line']}")
for word in table["refused"]:
    must_not("command", word, f"the refused {word}")

# each typed reply (#19) parses as its rule and as typed-reply: resp, 0 or a count, a sample word of each argument, a
# repeated last one twice; a reply a word short of every form of its verb does not
typed_replies = 0
for c in table["commands"]:
    for form in c.get("reply_forms") or []:
        typed_replies += 1
        rule = "rp-" + c["verb"].replace("_", "-")
        words = [SAMPLE[a] for a in form["args"]] + ([SAMPLE[form["args"][-1]]] if form["repeat"] else [])
        line = " ".join(["resp", "0" if form["resp"] == "0" else str(len(words))] + words)
        must(rule, line, f"the table's reply of {c['verb']}")
        must("typed-reply", line, f"the table's reply of {c['verb']}")
        shorter = [len(f["args"]) for f in c["reply_forms"]]
        rest = bool(form["args"]) and ARG_TYPES.get(form["args"][-1], {}).get("rest", False)
        # another form that repeats its last word takes "resp <count> <words>", a count of 0 and words after it: the
        # grammar types the words of a repeated form as words, so a short "resp 0 ..." is not refused where one exists
        counted = any(g["repeat"] for g in c["reply_forms"] if g is not form)
        if form["args"] and not form["repeat"] and not rest and not counted and len(form["args"]) - 1 not in shorter:
            must_not(rule, " ".join(["resp", "0"] + [SAMPLE[a] for a in form["args"][:-1]]), f"{c['verb']}'s reply, short")

# ---- hello and request tags ----
version = table["version"]
words = [e["word"] for e in table["extensions"]]
must("cmd-hello", f"hello {version}", "hello with no extension")
must("cmd-hello", f"hello {version} " + " ".join(words) + " no_such_extension", "hello with an unknown extension")
must_not("cmd-hello", "hello", "hello with no version")
must_not("cmd-hello", "hello x", "hello with a word for the version")
must("hello-reply", f"resp 0 {version}", "hello's reply granting nothing")
must("hello-reply", f"resp 0 {version} " + " ".join(words), "hello's reply granting every extension")
must("reply", f"resp 0 {version} " + " ".join(words), "hello's reply is a reply")
must_not("hello-reply", f"resp 0 {version} no_such_extension", "hello's reply granting what no table has")
must_not("hello-reply", f"resp 0 {version} " + " ".join(words + words), "hello's reply granting one twice")
for line in ("@a7 param_get 3 gain", "@t.2-x_Y param_get 3 gain", "param_get 3 gain"):
    must("request", line, "a request")
for line in ("@ param_get 3 gain", "@a@b param_get 3 gain", "@a7  param_get 3 gain", "@a7"):
    must_not("request", line, "not a request")
for line in ("@a7 resp 0 0.2500", "@a8 few arguments", "resp -3"):
    must("answer", line, "an answer")
for line in ("@ resp 0", "@a7resp 0"):
    must_not("answer", line, "not an answer")
fb0 = " ".join([table["feedback"][0]["line"]] + [SAMPLE[a] for a in (table["feedback"][0]["args"] or [])])
must_not("feedback", "@a7 " + fb0, "a tagged feedback line")
must_not("event", "@a7 " + fb0, "a tagged event")
for n in ("1", "17", "4294967296"):
    must("event", f"#{n} " + fb0, "a numbered feedback line")
must("event", fb0, "a feedback line without a number")
for n in ("#0", "#", "#x", "#-1", "#01"):
    must_not("event", f"{n} " + fb0, "not a numbered feedback line")
must_not("request", "#1 " + fb0.split(" ")[0], "a numbered request")

codes = table["reply_codes"]
for c in codes:
    must("error-reply", f"resp {c['resp']} {c['code']}", "a refusal with its error word")
    must("reply", f"resp {c['resp']} {c['code']}", "a refusal with its error word is a reply")
must_not("error-reply", f"resp {codes[0]['resp']} {codes[1]['code']}", "a refusal with another number's word")
must_not("error-reply", f"resp {codes[0]['resp']}", "a refusal without its word")
for a in answers:
    words_ = a.split(" ")
    if len(words_) == 3 and words_[0] == "resp" and words_[2].startswith("reply."):
        must("error-reply", a, "golden transcript, a refusal with its error word")
        error_answers += 1
if error_answers == 0:
    fail("the golden transcript holds no refusal with its error word")

# ---- the curve verbs' words (core.abnf, curve-binding) ----
# the role and shape words are omx-dsp's: the grammar's alternatives, the words omx-dsp/curve_words.h holds, one for one; a
# unit is a word, and every id of omx-dsp's CURVE_UNITS (OMX_CURVE_UNIT_WORDS, omx-dsp/curve_words.h: the PARAM_UNITS ids) is one
def header_words(table_name, header="curve_words.h"):
    import subprocess
    try:
        flags = subprocess.run(["pkg-config", "--cflags-only-I", "omx-dsp"], capture_output=True, text=True,
                               check=True).stdout.split()
    except (OSError, subprocess.CalledProcessError):
        fail("no omx-dsp for pkg-config: the curve words cannot be held to omx-dsp/%s" % header)
        return []
    for d in [f[2:] for f in flags] + ["/usr/include"]:
        h = os.path.join(d, "omx-dsp", header)
        if os.path.exists(h):
            text = open(h, encoding="utf-8").read()
            m = re.search(table_name + r"\[[A-Z_]+\] = \{([^}]*)\}", text)
            if m:
                return re.findall(r'"([^"]*)"', m.group(1))
    fail(f"omx-dsp/{header} declares no {table_name}")
    return []


def grammar_words(rule):
    m = re.search(r"^" + rule + r" += ((?:.*\n)(?:  +.*\n)*)", text, re.M)
    return re.findall(r'"([^"]*)"', m.group(1)) if m else []


for rule, table_name in (("curve-role", "OMX_CURVE_ROLE_WORDS"), ("curve-shape", "OMX_CURVE_SHAPE_WORDS")):
    have, want = grammar_words(rule), header_words(table_name)
    if sorted(have) != sorted(want) or not want:
        fail(f"{rule} is {have}, omx-dsp/curve_words.h's {table_name} is {want}")
units = header_words("OMX_CURVE_UNIT_WORDS")
if not units:
    fail("omx-dsp/curve_words.h's OMX_CURVE_UNIT_WORDS holds no unit")
for unit in units:
    if not parses("curve-unit", unit):
        fail(f"curve-unit refuses {unit!r}, an id of omx-dsp's OMX_CURVE_UNIT_WORDS")
for line in ("clear", "transfer_curve dynamics threshold=thr:dBFS ratio=ratio:ratio knee=k:dB makeup=g:dB",
             "eq_response eq band_freq.0=f_0:Hz band_gain.0=g_0:coef band_q.0=w_0:oct band_type.0=ft_0@off|peaking|lowShelf|highShelf",
             "eq_response eq band_type.31=t-31@-|peaking band_freq.31=f.31:kHz@notch hpf_on=:bypass",
             "eq_response eq band_type.0=t@peaking|allpass1|allpass2 band_freq.0=f:Hz hpf_slope=s@12|24 lpf_slope=l:dB",
             "transfer_curve gate threshold=t:dB range=r:dB knee_start=a:dB knee_end=b:dB ratio=q:coef",
             "transfer_curve drive drive=d:dB tone=t:coef mix=m:percent output=o:dB model=k:none",
             "time_response reverb size=s:coef mix=m:coef algorithm=a:none predelay=p:ms decay=d:s damping=g:coef width=w:coef",
             "time_response delay time=t:ms feedback=f:coef tone=o:coef mix=m:coef pingpong=p:none sync=s:none division=d:none",
             "time_response reverb low_cut=l:Hz high_cut=h:kHz"):
    must("curve-binding", line, "a curve binding")
    must("cmd-curve-bind", "curve_bind 3 0 " + line, "a curve_bind line")
for line in ("", "clear threshold=t:dB", "bar_graph dynamics threshold=t:dB", "transfer_curve dynamics",
             "transfer_curve dynamics threshold", "transfer_curve dynamics attack=a:ms", "eq_response eq band_freq.x=f:Hz",
             "eq_response eq band_freq.=f:Hz", "transfer_curve dynamics threshold=", "transfer_curve dynamics threshold=t:",
             "eq_response eq band_type.0=t@peaking|wobble", "eq_response eq band_type.0=t@peaking||notch",
             # one word per shape, omx-contract's PARAM_FILTER_RESPONSES spelling: the old curve words are no shape
             "eq_response eq band_type.0=t@bell", "eq_response eq band_type.0=t@off|lowshelf|highshelf",
             "eq_response eq band_freq.0=f:Hz@bell",
             "transfer_curve dynamics threshold=t/x:dB", "transfer_curve Dynamics threshold=t:dB",
             "time_response", "time_response reverb", "time_response reverb size", "Time_response reverb size=s:coef",
             "eq_response eq hpf_slope=s@0|24", "eq_response eq hpf_slope=s@12|", "eq_response eq hpf_slope=s@1234"):
    must_not("curve-binding", line, "not a curve binding")
curve_replies = 0
for a in answers:
    if re.match(r"resp 0 \d+ \S+ \S+,", a):
        must("curve-points-reply", a, "golden transcript, curve_points' reply")
        curve_replies += 1
if curve_replies == 0:
    fail("the golden transcript holds no curve_points reply")
# the marks follow the count as one word, `-` when none, else each `<freq>,<depth>,<q>,<origin>` joined by `;`; a
# reverb at mix 0 draws no point (resp 0 0 -); a delay's reply carries its taps after the points:
# `stems <count> <t>,<level>,<shade>,<leg> ...`
for line in ("resp 0 0 -", "resp 0 3 - 20.00,1.00 40.0,2.00 80.0,0.00",
             "resp 0 3 1000,-6.00,2.00,fbs-fixed 20.00,1.00 40.0,2.00 80.0,0.00",
             "resp 0 2 1000,-6.00,2.00,fbs-live;250.0,-3.50,4.50,room-mode 20.00,1.00 80.0,0.00",
             "resp 0 1 63.00,-12.00,8.00,hrp 20.00,1.00",
             "resp 0 0 - stems 2 0,-4.44,1.000,both 250.0,-8.00,0.870,left",
             "resp 0 2 - 0,-80.00 500.0,-80.00 stems 1 0,0.00,1.000,right"):
    must("curve-points-reply", line, "a curve_points reply")
for line in ("resp 0 0", "resp 0 3 20.00,1.00 40.0,2.00 80.0,0.00", "resp 0 1 - 20,0.0", "resp 0 2 - 20.00,1",
             "resp 0 3 - x,0.00", "resp 0 0 - stems", "resp 0 0 - stems 0",
             "resp 0 0 - stems 1 0,0.00,1.000", "resp 0 0 - stems 1 0,0.00,1.000,middle",
             "resp 0 0 - stems 1 0,0.00,1.0,both", "resp 0 0 - stems 1 0,0.00,1.000,both 5",
             "resp 0 1 1000,-6.00,2.00,user 20.00,1.00", "resp 0 1 1000,-6.00,2.00 20.00,1.00",
             "resp 0 1 1000,-6.00,2.00,hrp; 20.00,1.00", "resp 0 1 1000,-6.00,2.00,hrp;- 20.00,1.00", "resp 0 0 - -"):
    must_not("curve-points-reply", line, "not a curve_points reply")
with open(os.path.join(ROOT, "tests", "golden", "plugin-hostd-protocol.txt"), encoding="utf-8") as f:
    golden = f.read().split("\n")
for i, line in enumerate(golden[:-1]):
    if line.startswith("> curve_bind ") and golden[i + 1] == "< resp 0":
        must("curve-binding", line[2:].split(" ", 3)[3], "golden transcript, a curve_bind answered resp 0")

# ---- the descriptions store's ask words (#128; omx-panel docs/descriptions-store.md section 7) ----
# add's optional last word ask | no-ask, after any placement and client name; description_get <uri> and its typed
# reply <sha256> <lv2|clap> <uri> <base|system|user>, refused -529 when no layer holds the plugin and -530 while its
# ask runs; the event description_changed <uri>. Each in the table and in the grammar, named, and no looser.
SHA = "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"
for line in ("add urn:a 3 ask", "add urn:a 3 no-ask", "add urn:a 3 own ask", "add urn:a 3 client_a no-ask",
             "add urn:a 3 pool:fx client_a ask"):
    must("cmd-add", line, "add with its ask word")
    must("command", line, "add with its ask word")
must("cmd-description-get", "description_get urn:a", "description_get <uri>")
must("command", 'description_get "clap:/usr/lib/clap/a b.clap#org.a"', "description_get <uri>, quoted")
must_not("cmd-description-get", "description_get", "description_get with no uri")
must_not("cmd-description-get", "description_get urn:a urn:b", "description_get with two uris")
for layer in ("base", "system", "user"):
    for fmt in ("lv2", "clap"):
        must("rp-description-get", f"resp 0 {SHA} {fmt} urn:a {layer}", f"description_get's reply, {fmt} {layer}")
for line, why in ((f"resp 0 {SHA} lv2-clap urn:a user", "a worker row for the format"),
                  (f"resp 0 {SHA} lv2 urn:a home", "a layer the store has not"),
                  (f"resp 0 {SHA} lv2 urn:a", "no layer"),
                  (f'resp 0 "{SHA} lv2 urn:a user"', "the four words quoted as one")):
    must_not("rp-description-get", line, f"description_get's reply with {why}")
# a named type is one word to the grammar: its own pattern, the table's, refuses what is not one (tests/reply_args.py)
if not re.fullmatch(ARG_TYPES["sha256"]["pattern"], SHA) or re.fullmatch(ARG_TYPES["sha256"]["pattern"], SHA[:63]):
    fail(f"the table's sha256 pattern {ARG_TYPES['sha256']['pattern']!r} does not tell a SHA-256 from a short one")
must("feedback", "description_changed urn:a", "description_changed <uri>")
must("feedback", "lv2_adapter_refused urn:a hosting.features.missing omx-clap-host", "lv2_adapter_refused, the code alone")
must("feedback", "lv2_adapter_refused urn:a hosting.features.missing omx-clap-host "
     "http://lv2plug.in/ns/ext/buf-size#fixedBlockLength http://lv2plug.in/ns/ext/buf-size#powerOf2BlockLength",
     "lv2_adapter_refused naming the features it is missing after the lv2_worker")
must_not("feedback", "lv2_adapter_refused urn:a hosting.features.missing http://lv2plug.in/ns/ext/buf-size#fixedBlockLength "
         "omx-clap-host", "lv2_adapter_refused with the named features before the lv2_worker")
must("event", "#4 description_changed urn:a", "a numbered description_changed")
must_not("feedback", "description_changed", "description_changed with no uri")
must_not("feedback", "description_changed urn:a files", "description_changed with pin_changed's words")

rows = {c["verb"]: c for c in table["commands"]}
desc = rows.get("description_get")
if not desc:
    fail("the table has no command description_get")
else:
    if [f["args"] for f in desc["forms"]] != [["word"]]:
        fail(f"description_get's forms are {desc['forms']}, not <uri>")
    shapes = [(f["args"], f["names"]) for f in desc.get("reply_forms") or []]
    if shapes != [(["sha256", "lv2|clap", "word", "base|system|user"], ["sha256", "format", "uri", "layer"])]:
        fail(f"description_get's reply is {shapes}, not <sha256> <lv2|clap> <uri> <base|system|user>")
    if not {-529, -530} <= set(desc["codes"]):
        fail(f"description_get answers {desc['codes']}, without -529 and -530")
    if desc["levels"].get("console") != "required" or desc["sent_by"] != "controller":
        fail(f"description_get is {desc['sent_by']} {desc['levels']}, not a controller's verb the console requires")
# every form of the daemon's own add, the placement aliases and the forms of to <rack> and place=<mode> (#216), has its twin
# with the ask word last, and no other form ends in it
ask_forms = [f for f in rows["add"]["forms"] if (f.get("names") or [None])[-1] == "ask"]
plain_forms = [f for f in rows["add"]["forms"] if f["origin"] == "plugin-hostd" and (f.get("names") or [None])[-1] != "ask"]
if (sorted(f["args"][:-1] for f in ask_forms) != sorted(f["args"] for f in plain_forms) or len(ask_forms) != 10
        or any(f["args"][-1] != "ask|no-ask" for f in ask_forms)):
    fail(f"add's forms with the ask word are {[f['args'] for f in ask_forms]}, not each plain form and ask|no-ask")
changed = [f_ for f_ in table["feedback"] if f_["line"] == "description_changed"]
if [(f_["args"], f_.get("names"), f_["origin"]) for f_ in changed] != [(["word"], ["uri"], "plugin-hostd")]:
    fail(f"the table's description_changed is {changed}, not plugin-hostd's <uri>")
with open(os.path.join(ROOT, "protocol", "plugin-hostd.json"), encoding="utf-8") as f:
    meanings = {c["code"]: c["meaning"] for c in json.load(f)["errors"]}
for code in (-529, -530):
    if "description_get" not in meanings.get(code, ""):
        fail(f"{code} is {meanings.get(code)!r}, which does not say what description_get answers it for")

# ---- refusals the grammar names ----
for line in ("", "zzz 3", "add", "remove x", "set_bpm loud", "param_set 3 gain", "bypass 3", "Add urn:golden:amp 3",
             "remove  3", "remove 3 "):
    must_not("command", line, "a wrong line")
for line in ("resp", "resp x", "ok"):
    must_not("reply", line, "a wrong reply")

# ---- a quoted word: \" a quote and \\ a backslash, a lone backslash no value (#88) ----
for v in ('"a b\\\\"', '"\\\\"', '"a\\\\\\"b"', '"say \\"hi\\""', '""'):
    must("word", v, "a quoted word")
for v in ('"a b\\"', '"\\"', '"a\\b"'):
    must_not("word", v, "a quoted word that never closes or holds a lone backslash")

# ---- the float of #371 ----
for v in ("NaN", "Infinity", "-Infinity", "nan", "inf", "-inf", "0.2500", "-1e-3", "440.125", ".5"):
    must("float", v, "a float")
for v in ("", "-", "1e", "e3", "Infinityx"):
    must_not("float", v, "not a float")

if failed:
    sys.exit(1)
if hello_answers == 0:
    fail("the golden transcript holds no answer to hello")
print(f"ok   grammar: {scenarios} scenario lines, {len(answers)} distinct answers of the library ({hello_answers} to hello, "
      f"{error_answers} with an error word), "
      f"{len(table['commands'])} commands ({forms} forms) and {len(table['feedback'])} feedback lines of the table, "
      f"{checked} parses in all")
