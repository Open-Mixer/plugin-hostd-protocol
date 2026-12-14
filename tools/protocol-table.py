#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
#
# protocol/plugin-hostd-protocol.json, the one verb table of the protocol: every word a controller or the daemon sends
# and every line the feedback port carries, each once, with where it comes from (its origin), its argument types, its
# reply and its refusals. It is merged from the declarations this tree holds and checks, and from nothing else:
#
#   protocol/mod-host.json        mod-host's commands and feedback, written from include/plugin-hostd-protocol/mod_host.h (check-generated)
#   protocol/plugin-hostd.json    what include/plugin-hostd-protocol/surface.h declares (check-generated)
#   contract.d/plugin-hostd-protocol       the domain plugin-hostd-protocol: the verbs plugin-hostd adds, the protocol's own (hello),
#                                 the verbs omx-clap-host shares with plugin-hostd and the ones it adds, and the
#                                 extensions hello grants, as omx-contract declares them (check-rendered)
#   include/plugin-hostd-protocol/vocabulary.h   the numbers of the domain host's HOST_REPLY_CODES, as
#                                 omx-contract renders them
#   include/plugin-hostd-protocol/socket.h              SOCKET_MSG_MAX_SIZE, the constant message_max
#
# A word of ours never shadows or changes a mod-host word. A verb of another origin that has a mod-host word either
# extends mod-host's command (takes mod-host's arguments, in its types, as its own first arguments, and more only where
# mod-host's command takes a tail, `...`), or is a second form of the word told apart from mod-host's by its number of
# arguments: no line mod-host's form takes is a line of the other, so a mod-host client's line is always answered as
# mod-host answers it (preset_show: `preset_show <uri>` is mod-host's, `preset_show <instance> <key>` plugin-hostd's).
# Any other is a conflict, and the table is not written; there is no list of exceptions.
#
#   tools/protocol-table.py            prints protocol/plugin-hostd-protocol.json
#   tools/protocol-table.py --check    exits 1 when protocol/plugin-hostd-protocol.json is not what it prints
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import protocol_words  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = "protocol/plugin-hostd-protocol.json"
VOCAB_H = "include/plugin-hostd-protocol/vocabulary.h"
SOCKET_H = "include/plugin-hostd-protocol/socket.h"
# the items of the verbs omx-clap-host adds to mod-host's protocol: the ones plugin-hostd answers too, and its own
SHARED_ITEMS = ["PLUGIN_HOSTD_PROTOCOL_SHARED_VERBS", "PLUGIN_HOSTD_PROTOCOL_CLAP_HOST_VERBS"]

TYPES = {"%i": "int", "%s": "word", "%f": "float"}


def fail(msg):
    sys.exit(f"protocol-table: {msg}")


def read(rel):
    try:
        with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
            return f.read()
    except OSError as e:
        fail(f"{rel}: {e.strerror}")


def load(rel):
    try:
        return json.loads(read(rel))
    except ValueError as e:
        fail(f"{rel}: {e}")


def message_max():
    """the longest message a peer reads, SOCKET_MSG_MAX_SIZE of include/plugin-hostd-protocol/socket.h, as a constant of the table: a client
    reads its cap here and keeps no copy

    PRE: none.
    POST: the constant's row; a socket.h without SOCKET_MSG_MAX_SIZE of the form (a * b * c) fails by name."""
    m = re.search(r"#define SOCKET_MSG_MAX_SIZE\s+\((\d+) \* (\d+) \* (\d+)\)", read(SOCKET_H))
    if not m:
        fail(f"{SOCKET_H}: no SOCKET_MSG_MAX_SIZE of the form (a * b * c)")
    row = {"name": "message_max", "value": int(m.group(1)) * int(m.group(2)) * int(m.group(3)), "unit": "bytes",
           "meaning": "the longest message a peer reads, a command or a reply, its NUL included; the connection is closed past it"}
    assert row["value"] > 0, "a message cap of at least one byte"
    return row


def counts(form):
    """the numbers of arguments a form takes: (least, most), most None for a tail"""
    return len(form["args"]), (None if form["tail"] else len(form["args"]))


def disjoint(a, b):
    """no number of arguments is taken by both forms"""
    (alo, ahi), (blo, bhi) = counts(a), counts(b)
    return (ahi is not None and ahi < blo) or (bhi is not None and bhi < alo)


def parse_format(fmt, where):
    """a format line (`verb %i %s ...`) as (verb, [types], tail)"""
    words = fmt.split()
    if not words:
        fail(f"{where}: an empty format")
    verb, args = words[0], words[1:]
    tail = bool(args) and args[-1] == "..."
    if tail:
        args = args[:-1]
    for a in args:
        if a not in TYPES:
            fail(f'{where}: "{fmt}": the word "{a}" is not %i, %s, %f or a final ...')
    return verb, [TYPES[a] for a in args], tail


def table():
    """the one verb table, merged from mod-host.json, plugin-hostd.json, the rendered headers and the domain

    PRE: none.
    POST: the table as a dict; a word of ours that changes a mod-host word fails by name."""
    mod = load("protocol/mod-host.json")
    phd = load("protocol/plugin-hostd.json")
    verbs = protocol_words.items()

    vocab = read(VOCAB_H)
    host_codes, words = {}, {}
    for m in re.finditer(r'#define OMX_REPLY_HOST_([A-Z0-9_]+) "([^"]+)"(?: ///< .*)?\n#define OMX_REPLY_HOST_\1_RESP \((-?\d+)\)',
                         vocab):
        parts = m.group(1).lower().split("_")
        host_codes[parts[0] + "".join(x.capitalize() for x in parts[1:])] = int(m.group(3))
        words.setdefault(int(m.group(3)), set()).add(m.group(2))
    phd_codes = {k: v["resp"] for k, v in verbs["PLUGIN_HOSTD_PROTOCOL_REPLY_CODES"]["codes"].items()}
    # a refusal the same request may be taken past later (#23, D22): the code's own property, never a list of names
    transient = {v["code"] for v in verbs["PLUGIN_HOSTD_PROTOCOL_REPLY_CODES"]["codes"].values() if v.get("transient") is True}
    # a refusal that leaves no mark on the plugin, no verdict and no history (ruled 2026-11-15, the pin-refused class):
    # the code's own property too (the domain's leavesNoMark), read by a client as leaves_no_mark
    leaves = {v["code"] for v in verbs["PLUGIN_HOSTD_PROTOCOL_REPLY_CODES"]["codes"].values() if v.get("leavesNoMark") is True}
    for v in verbs["PLUGIN_HOSTD_PROTOCOL_REPLY_CODES"]["codes"].values():
        words.setdefault(v["resp"], set()).add(v["code"])
    # the word an error word answer carries after a refusal's number: one word a number, or the table is not written
    for resp, w in words.items():
        if len(w) > 1:
            fail(f"resp {resp} is declared as more than one code: {', '.join(sorted(w))}")
    reply_codes = [{"resp": r, "code": next(iter(w)), **({"transient": True} if next(iter(w)) in transient else {}),
                    **({"leaves_no_mark": True} if next(iter(w)) in leaves else {})}
                   for r, w in sorted(words.items(), reverse=True)]

    def resolve(ref):
        group, name = ref.split(".", 1)
        known = {"PLUGIN_HOSTD_PROTOCOL_REPLY_CODES": phd_codes, "HOST_REPLY_CODES": host_codes}.get(group)
        if known is None or name not in known:
            fail(f"contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json: the code {ref} is declared nowhere")
        return known[name]

    # the verbs omx-clap-host adds: word -> {format, reply, codes, item, doc}
    shared = {}
    for group in SHARED_ITEMS:
        for key, v in verbs[group]["verbs"].items():
            shared[v["verb"]] = {"format": v["format"], "reply": v["reply"],
                                 "codes": [resolve(c["ref"]) for c in v.get("codes", [])],
                                 "item": f"{group}.{key}", "doc": v.get("doc", "")}
    declared = {v["verb"]: (k, v) for k, v in verbs["PLUGIN_HOSTD_PROTOCOL_DAEMON_VERBS"]["verbs"].items()}
    meaning = {v["name"]: v for v in phd["verbs"] + phd["instance_verbs"]}
    host_rows = {r["name"]: r for r in phd["host_verbs"]}

    commands = {}
    for c in mod["commands"]:
        commands[c["verb"]] = {
            "verb": c["verb"], "origin": "mod-host", "declared": f"include/plugin-hostd-protocol/mod_host.h {c['name']}",
            "forms": [{"args": [TYPES[a] for a in c["args"]], "tail": c["optional_tail"], "origin": "mod-host"}],
            "reply": None, "codes": [], "sent_by": "controller", "extended_by": [],
        }

    def ours(word, origin, where, fmt, reply, codes, doc):
        verb, args, tail = parse_format(fmt, where)
        if verb != word:
            fail(f"{where}: the format names {verb}, not {word}")
        said = (meaning.get(word, {}).get("meaning", "") + " " + doc).lower()
        sent_by = "daemon" if "sent by the daemon" in said or "plugin-hostd sends it" in said \
            else "controller"
        return {"verb": word, "origin": origin, "declared": where,
                "forms": [{"args": args, "tail": tail, "origin": origin}], "reply": reply, "codes": codes,
                "sent_by": sent_by, "extended_by": []}

    entries = []
    for word, (key, v) in declared.items():
        entries.append(ours(word, "plugin-hostd", f"contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_DAEMON_VERBS.{key}", v["format"], v["reply"],
                            [resolve(c["ref"]) for c in v.get("codes", [])], v.get("doc", "")))
    # the verbs of the protocol itself (hello), which the library answers for the host that registers them
    for key, v in verbs["PLUGIN_HOSTD_PROTOCOL_LIBRARY_VERBS"]["verbs"].items():
        if v["verb"] in declared:
            fail(f"{v['verb']}: declared by both PLUGIN_HOSTD_PROTOCOL_DAEMON_VERBS and PLUGIN_HOSTD_PROTOCOL_LIBRARY_VERBS")
        entries.append(ours(v["verb"], "plugin-hostd-protocol", f"contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json PLUGIN_HOSTD_PROTOCOL_LIBRARY_VERBS.{key}",
                            v["format"], v["reply"], [resolve(c["ref"]) for c in v.get("codes", [])], v.get("doc", "")))
    for word, v in shared.items():
        entries.append(ours(word, "omx-clap", f"contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json {v['item']}", v["format"],
                            v["reply"], v["codes"], v["doc"]))
    # a verb protocol.h declares that neither declaration holds is mod-host's (add) or a fault
    for word in meaning:
        if word not in commands and word not in declared and word not in shared:
            fail(f"protocol/plugin-hostd.json: {word} is declared by protocol.h alone; declare it in contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json")

    for e in entries:
        word = e["verb"]
        base = commands.get(word)
        if base is None:
            commands[word] = e
            continue
        mine = e["forms"][0]
        if base["origin"] != "mod-host":
            if base["forms"][0]["args"] != mine["args"] or base["forms"][0]["tail"] != mine["tail"]:
                fail(f"{word}: declared twice with other arguments, by {base['declared']} and {e['declared']}")
            base["extended_by"].append(e["origin"])
            continue
        theirs = base["forms"][0]
        n = len(theirs["args"])
        extends = mine["args"][:n] == theirs["args"] and (theirs["tail"] or (len(mine["args"]) == n and not mine["tail"]))
        if extends:
            if e["origin"] not in base["extended_by"]:
                base["extended_by"].append(e["origin"])
            base["reply"] = base["reply"] or e["reply"]
            base["codes"] = base["codes"] or e["codes"]
        elif disjoint(theirs, mine):
            # a second form, told apart by its number of arguments: its reply and refusals are its own
            base["forms"].append(dict(mine, declared=e["declared"], reply=e["reply"], codes=e["codes"]))
        else:
            fail(f"{word}: a word of ours changes mod-host's {word}: mod-host's takes {json.dumps(theirs)}, "
                 f"{e['declared']} takes {json.dumps(mine)}, which neither extends it nor is told apart from it by its "
                 "number of arguments; a word added to the protocol never changes a mod-host word")
    # add: plugin-hostd's placement is a word of mod-host's own tail, declared in protocol.h
    if "add" in meaning and "add" in commands and "plugin-hostd" not in commands["add"]["extended_by"]:
        commands["add"]["extended_by"].append("plugin-hostd")

    arg_types = {t["name"]: {"pattern": t["pattern"], "rest": t["rest"], "spelling": t["spelling"]}
                 for t in phd["arg_types"]}
    # a leaf pattern composes into a list's or a record's only with no group of its own that captures
    for name, t in arg_types.items():
        if re.search(r"(?<!\\)\((?!\?)", t["pattern"]):
            fail(f"protocol.h: the {name} type's pattern {t['pattern']!r} captures: write its groups (?:...)")
    examples = {e["name"]: e["example"] for e in phd["arg_examples"]}
    for name, t in arg_types.items():
        if name not in examples:
            fail(f"protocol.h: the {name} type has no example in PHD_ARG_EXAMPLES")
        if not re.fullmatch(t["pattern"], examples[name], re.S):
            fail(f"protocol.h: the {name} type's example {examples[name]!r} is not of its pattern")
        t["example"] = examples[name]

    def named(where, spec):
        """a form written name:type ..., as {args, names, tail}; a type is one of arg_types or literal words a|b"""
        pairs = [w.split(":", 1) for w in spec.split()] if spec else []
        for p in pairs:
            if len(p) != 2 or not p[0] or not p[1]:
                fail(f"{where}: {spec!r}: each argument is name:type")
            if p[1] not in arg_types and not re.fullmatch(r"[a-z0-9-]+(\|[a-z0-9-]+)*", p[1]):
                fail(f"{where}: {p[1]} is no type of arg_types and no literal word")
        rest = [i for i, p in enumerate(pairs) if p[1] in arg_types and arg_types[p[1]]["rest"]]
        if rest and rest != [len(pairs) - 1]:
            fail(f"{where}: {spec!r}: only the last argument takes the rest of the line")
        return {"args": [p[1] for p in pairs], "names": [p[0] for p in pairs], "tail": bool(rest)}

    # the named forms of a command the verb table's one format does not name (protocol.h PHD_COMMAND_FORMS)
    declared_forms = {}
    for cf in phd["command_forms"]:
        declared_forms.setdefault(cf["verb"], []).append(dict(named(f"command_forms {cf['verb']}", cf["args"]),
                                                              origin="plugin-hostd"))
    for word, forms in declared_forms.items():
        if word not in commands:
            fail(f"command_forms: {word} is no command of the table")
        c = commands[word]
        if c["origin"] == "mod-host":
            c["forms"] = c["forms"][:1] + forms
        else:
            c["forms"] = [dict(f, origin=c["origin"]) for f in forms]

    # the composite types (#19): a list's and a record's structure, and a pattern written from its parts
    def literal_pattern(kind):
        return "|".join(re.escape(w) for w in kind.split("|"))

    def pattern_of(kind):
        return arg_types[kind]["pattern"] if kind in arg_types else literal_pattern(kind)

    for lt in phd["list_types"]:
        item = lt["item"]
        if item not in arg_types and lt["item"] not in [r["name"] for r in phd["record_types"]] + \
                [l["name"] for l in phd["list_types"]]:
            fail(f"list_types {lt['name']}: its item {item} is no type")
    pending = [("list", t) for t in phd["list_types"]] + [("record", t) for t in phd["record_types"]]
    while pending:
        progressed = False
        for kind, t in list(pending):
            if kind == "list":
                if t["item"] not in arg_types:
                    continue
                item = "(?:%s)" % pattern_of(t["item"])
                body = "%s(?:%s%s)*" % (item, re.escape(t["separator"]), item)
                nones = [re.escape(w) for w in t["none"].split("|")] if t["none"] else []
                arg_types[t["name"]] = {"pattern": "|".join(nones + [body]), "rest": False, "spelling": t["spelling"],
                                        "items": {"type": t["item"], "separator": t["separator"], "none": t["none"]}}
            else:
                kinds = [w.split(":", 1)[1] for w in t["fields"].split() if ":" in w]
                if any(k in [x["name"] for _, x in pending] for k in kinds):
                    continue
                form = named(f"record_types {t['name']}", t["fields"])
                parts = ["(?:%s)" % pattern_of(k) for k in form["args"]]
                arg_types[t["name"]] = {"pattern": re.escape(t["separator"]).join(parts), "rest": False,
                                        "spelling": t["spelling"],
                                        "fields": {"separator": t["separator"], "args": form["args"],
                                                   "names": form["names"]}}
            pending.remove((kind, t))
            progressed = True
        if not progressed:
            fail("protocol.h: composite types that name a type nowhere declared, or each other: %s"
                 % [t["name"] for _, t in pending])

    feedback = {}
    for f in mod["feedback"]:
        feedback[f["verb"]] = {"line": f["verb"], "origin": "mod-host", "args": [TYPES[a] for a in f["args"]],
                               "tail": f["optional_tail"], "fields": None}
    # PHD_EVENT_ARGS holds the arguments of PHD_EVENTS' rows, row for row: the same count and each row's name
    if len(phd["event_args"]) != len(phd["events"]):
        fail(f"protocol.h: PHD_EVENT_ARGS has {len(phd['event_args'])} rows, PHD_EVENTS {len(phd['events'])}")
    for n, (ev, ea) in enumerate(zip(phd["events"], phd["event_args"])):
        if ev["name"] != ea["name"]:
            fail(f"protocol.h: row {n + 1} of PHD_EVENT_ARGS is {ea['name']}, of PHD_EVENTS {ev['name']}")
        ev["args"] = ea["args"]
    for ev in phd["events"]:
        if ev["name"] in feedback and feedback[ev["name"]]["origin"] == "mod-host":
            feedback[ev["name"]]["fields"] = ev["fields"]
            continue
        form = named(f"events {ev['name']}", ev["args"])
        if ev["name"] in feedback:
            feedback[ev["name"]]["forms"].append(form)
            feedback[ev["name"]]["fields"] += " | " + ev["fields"]
            continue
        feedback[ev["name"]] = {"line": ev["name"], "origin": "plugin-hostd", "args": form["args"],
                                "names": form["names"], "tail": form["tail"], "fields": ev["fields"], "forms": [form]}

    # the replies of this tree's verbs, typed (#19): a form per PHD_REPLY_ARGS row, a last name:type... repeated
    for r in phd["reply_args"]:
        if r["verb"] not in commands:
            fail(f"reply_args: {r['verb']} is no command of the table")
        spec = r["args"]
        repeat = spec.endswith("...")
        form = named(f"reply_args {r['verb']}", spec[:-3] if repeat else spec)
        if r["resp"] not in ("0", "count"):
            fail(f"reply_args {r['verb']}: resp {r['resp']!r} is neither 0 nor count")
        commands[r["verb"]].setdefault("reply_forms", []).append(
            {"resp": r["resp"], "args": form["args"], "names": form["names"], "repeat": repeat, "tail": form["tail"]})

    for word, e in commands.items():
        row = host_rows.get(word)
        e["levels"] = row["levels"] if row else None
        e["extended_by"] = sorted(e["extended_by"])
    mod_ui = [r["name"] for r in phd["host_verbs"] if r["name"] not in commands]

    doc = {
        "protocol": "plugin-hostd-protocol",
        "version": phd["version"],
        "superset_of": "mod-host",
        "sources": ["protocol/mod-host.json", "protocol/plugin-hostd.json", "contract.d/plugin-hostd-protocol/plugin-hostd-protocol.json", "contract.d/host/host.json", VOCAB_H, SOCKET_H],
        "commands": sorted(commands.values(), key=lambda e: (e["origin"] != "mod-host", e["origin"], e["verb"])),
        "refused": mod_ui,
        "feedback": sorted(feedback.values(), key=lambda e: (e["origin"] != "mod-host", e["line"])),
        "protocol_errors": mod["protocol_errors"],
        # every refusal number the protocol declares a code for, and that code: the error word of the extension errors
        "reply_codes": reply_codes,
        # what hello can grant, in the order its reply names them
        "extensions": [{"word": w["word"], "doc": w.get("doc", "")}
                       for w in verbs["PLUGIN_HOSTD_PROTOCOL_EXTENSIONS"]["words"].values()],
        # the JACK metadata on a hosted node's client, as protocol.h declares it: a client names and matches it here
        "node_metadata": phd["node_metadata"],
        # the types of the named arguments of plugin-hostd's feedback lines and command forms: a word of a type matches
        # its pattern whole; rest, the type of the rest of the line (plugin-hostd-protocol#17)
        "arg_types": arg_types,
        # the words a consumer recognises in commands and lines: placements, all, none, every format, worker states
        "placement": phd["placement"],
        "words": phd["words"],
        "worker_states": phd["worker_states"],
        # the states instance_info answers for an instance no worker holds, held bypassed while its check runs (R-112)
        "instance_states": phd["instance_states"],
        # the wire's constants (protocol_version, the version hello answers, among them), the words of a pin and the
        # LV2 workers lv2_worker_set names, as protocol.h declares them: a client reads them here and keeps no copy
        "constants": phd["constants"] + [message_max()],
        "pin": phd["pin"],
        # the formats a worker holds: the <format> of worker_list, and of policy_set and lv2_worker_set
        "formats": phd["formats"],
        "lv2_workers": phd["lv2_workers"],
    }
    assert doc["commands"] and doc["protocol"] == "plugin-hostd-protocol", "the one verb table, with its commands"
    return doc


def dump(doc):
    """one object per line inside each list, so a diff of the table reads verb by verb"""
    out = ["{"]
    keys = list(doc)
    for i, k in enumerate(keys):
        comma = "," if i < len(keys) - 1 else ""
        v = doc[k]
        if isinstance(v, list) and v and isinstance(v[0], dict):
            out.append(f"  {json.dumps(k)}: [")
            out += [f"    {json.dumps(x, ensure_ascii=False)}" + ("," if j < len(v) - 1 else "") for j, x in enumerate(v)]
            out.append(f"  ]{comma}")
        else:
            out.append(f"  {json.dumps(k)}: {json.dumps(v, ensure_ascii=False)}{comma}")
    out.append("}")
    return "\n".join(out) + "\n"


def main():
    text = dump(table())
    if len(sys.argv) > 1 and sys.argv[1] == "--check":
        try:
            have = read(OUT)
        except SystemExit:
            have = None
        if have != text:
            sys.exit(f"{OUT} is not what tools/protocol-table.py writes: run make gen")
        print(f"{OUT} is current")
        return
    if len(sys.argv) > 1:
        fail(f"usage: {sys.argv[0]} [--check]")
    sys.stdout.write(text)


if __name__ == "__main__":
    main()
