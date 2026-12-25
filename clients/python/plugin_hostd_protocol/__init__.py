# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""The Python client of plugin-hostd's protocol (doc/client-library.md).

One codec over the files plugin-hostd-protocol installs: its protocol table (every command, feedback line, protocol
error and reply code), the vocabulary of omx-contract's contract directory (each reply code's English sentence) and
the catalogs (its sentence in another language). Nothing of the protocol is written here; a file that is not there is
an error naming it. No transport: a controller opens the socket and sends the lines.
"""
import json
import math
import os
import re
import subprocess

try:  # the paths pkg-config gave when the package was installed (make install-python): no -devel package at run time
    from . import _installed
except ImportError:
    _installed = None

__all__ = ["Protocol", "ProtocolError", "words", "quote", "encode_path", "decode_path", "uri_word", "pin_key",
           "clap_key", "clap_key_id", "clap_address", "clap_address_parts", "clap_address_of", "CLAP_KEY_PREFIX", "CLAP_PREFIX",
           "format_number", "RETRY_REASONS", "GroupingReason", "Names", "search_paths"]


def _catalog_reader():
    """omx-contract's catalog reader (omx_contract_catalog.py, omx-contract-data): the one reading of a catalog entry,
    a string or an object {text, by, source}, and of a stale machine entry (#78). It lives in omx-contract's data
    directory: OMX_CONTRACT_DATADIR, else where pkg-config said it was when the client was installed, else
    pkg-config's datadir of omx-contract, else /usr/share/omx-contract."""  # noqa: D205, D209
    import importlib.util
    root = os.environ.get("OMX_CONTRACT_DATADIR") or getattr(_installed, "OMX_CONTRACT_DATADIR", None) or \
        _pkg_config("--variable=datadir", "omx-contract") or "/usr/share/omx-contract"
    path = os.path.join(root, "omx_contract_catalog.py")
    spec = importlib.util.spec_from_file_location("omx_contract_catalog", path)
    if spec is None or not os.path.isfile(path):
        raise ProtocolError("no catalog reader at %s: omx-contract-data is not installed and OMX_CONTRACT_DATADIR is not set"
                            % path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ProtocolError(ValueError):
    """A line the table does not declare, an argument no form takes, a reply that is no reply."""


# ---- the words of a line, as plugin-hostd-protocol's grammar (core.abnf: word, quoted, escaped-char) writes them,
# and the percent-encoded path of a clap: uri, as its pin section does (PHD_PIN_PATH_EXCLUDED, PHD_PIN_PATH_ESCAPE)

# the daemon's tokenizer splits at C's isspace(): these six, and no other character
SPACE = " \t\n\v\f\r"
# BEGIN GENERATED IDENTITY_GRAMMAR: tools/identity-gen.py, from contract.d/identity/identity.json
CLAP_KEY_PREFIX = "urn:clap:"  # the prefix of a CLAP plugin's key: urn:clap:<id>
CLAP_PREFIX = "clap:"  # the prefix of a CLAP plugin's address: clap:<percent-encoded path>[#<id>]
ID_SEPARATOR = "#"  # separates an address's path from its id: the last one in the address
ESCAPE = "%"  # starts a percent-encoded byte of a path: two uppercase hex digits
# END GENERATED IDENTITY_GRAMMAR
EXCLUDED = ",= \t\r\n"


def _no_nul(text):
    """Return text itself, or raise ProtocolError when it holds a NUL.

    A NUL is the protocol's line end, so one command would be two and every reply after it would answer the wrong one.
    """
    if "\0" in text:
        raise ProtocolError("a NUL is the end of a line, it is in no word")
    return text


def words(line):
    """The words of a line as the daemon reads them: split at whitespace; a word that starts with a quotation mark
    runs to the next one no backslash escapes, \\" in it is a quote and \\\\ a backslash, the marks are not part of it;
    a quoted word that never closes runs to the end of the line. ProtocolError for a line that holds a NUL."""  # noqa: D205, D209, D301
    _no_nul(line)
    out, i, n = [], 0, len(line)
    while i < n:
        if line[i] in SPACE:
            i += 1
        elif line[i] == '"':
            i += 1
            word = []
            while i < n and line[i] != '"':
                if line[i] == "\\" and i + 1 < n and line[i + 1] in '"\\':
                    i += 1
                word.append(line[i])
                i += 1
            i += 1
            out.append("".join(word))
        else:
            j = i
            while j < n and line[j] not in SPACE:
                j += 1
            out.append(line[i:j])
            i = j
    return out


def quote(value):
    """A value as one quoted word: in quotation marks, \\\\ for a backslash and \\" for a quote (core.abnf's quoted)."""  # noqa: D301
    return '"' + _no_nul(value).replace("\\", "\\\\").replace('"', '\\"') + '"'


def _word(value):
    """A string as one word: bare when it can be, quoted when it is empty or holds whitespace or a quote."""
    _no_nul(value)
    if value and not any(c in SPACE or c == '"' for c in value):
        return value
    return quote(value)


def _escaped(c):
    return ord(c) < 0x20 or ord(c) == 0x7F or c in (ESCAPE, '"', "\\") or c in EXCLUDED


def encode_path(path):
    """A path as the word of a pin: every separator of pin_set's words, whitespace, the escape, a quote, a backslash and
    a control byte as %XX (uppercase hex) of its UTF-8 bytes, the rest as it is."""  # noqa: D205, D209
    return "".join("".join("%%%02X" % b for b in c.encode()) if _escaped(c) else c for c in path)


def decode_path(word):
    """A percent-encoded path as it is; ProtocolError for a % not followed by two hex digits, as the daemon refuses."""
    raw, out, i = word.encode(), bytearray(), 0
    while i < len(raw):
        if raw[i] == ord(ESCAPE):
            digits = raw[i + 1:i + 3]
            if len(digits) != 2 or not all(chr(d) in "0123456789abcdefABCDEF" for d in digits):
                raise ProtocolError("'%%' not followed by two hex digits in %s" % word)
            out.append(int(digits, 16))
            i += 3
        else:
            out.append(raw[i])
            i += 1
    return out.decode(errors="surrogateescape")


# ---- a plugin's identity: its key urn:clap:<id> and its address clap:<path>[#<id>] (the domain identity's
# IDENTITY_GRAMMAR), formatted and read here and nowhere else


def clap_key(plugin_id):
    """A CLAP plugin's key: urn:clap: and its id as it is.

    PRE: plugin_id a clap_plugin_descriptor.id, not empty.
    POST: clap_key_id(clap_key(i)) == i; ProtocolError for an empty id.
    """
    if not plugin_id:
        raise ProtocolError("a CLAP plugin key needs an id")
    return CLAP_KEY_PREFIX + plugin_id


def clap_key_id(key):
    """The id a CLAP plugin's key names.

    PRE: none.
    POST: the id after urn:clap:, or None for a string that is not a CLAP key (another format's key, a bare id, an
    address, or urn:clap: with nothing after it).
    """
    if isinstance(key, str) and key.startswith(CLAP_KEY_PREFIX) and len(key) > len(CLAP_KEY_PREFIX):
        return key[len(CLAP_KEY_PREFIX):]
    return None


def clap_address(path, plugin_id=None):
    """A CLAP plugin's address as the daemon takes it.

    clap:, its path percent-encoded (encode_path), then # and its id; with no id, the address of the file.

    PRE: path not empty and holding no NUL; plugin_id, when given, not empty and holding no #.
    POST: one bare word clap_address_parts reads back to (path, plugin_id); ProtocolError for anything the PRE
    refuses.
    """
    if not path or "\0" in path:
        raise ProtocolError("a CLAP address needs a path with no NUL: %r" % (path,))
    if plugin_id is None:
        return CLAP_PREFIX + encode_path(path)
    if not plugin_id or ID_SEPARATOR in plugin_id:
        raise ProtocolError("a CLAP plugin id is not empty and holds no %s: %r" % (ID_SEPARATOR, plugin_id))
    return CLAP_PREFIX + encode_path(path) + ID_SEPARATOR + plugin_id


def clap_address_parts(address):
    """The parts of a CLAP plugin's address, its path decoded.

    (path, id), id None for an address with no #; the id is what follows the last #, so a path may hold one.

    PRE: none.
    POST: None for a string that is not a CLAP address (another prefix, an empty path or id, an escape not followed by
    two hex digits, an escaped NUL), as the daemon refuses the same words.
    """
    if not isinstance(address, str) or not address.startswith(CLAP_PREFIX):
        return None
    encoded, sep, plugin_id = address[len(CLAP_PREFIX):].rpartition(ID_SEPARATOR)
    if not sep:
        encoded, plugin_id = plugin_id, None
    if not encoded or plugin_id == "":
        return None
    try:
        path = decode_path(encoded)
    except ProtocolError:
        return None
    return None if "\0" in path else (path, plugin_id)


def clap_address_of(word):
    """The address a clap: word names, in either spelling it was saved in.

    The codec's address as it is, or the plain spelling (the path as it is, as writers wrote it before the codec) made
    the address; a saved key is read through it. A plain path that holds a valid %XX is read as encoded.

    PRE: word a str.
    POST: the address clap_address_parts reads back to the word's path and id; None for a word that is no clap: word
    or has an empty path or id.
    """
    if not isinstance(word, str):
        raise ProtocolError("a clap: word is a string, not %r" % (word,))
    parts = clap_address_parts(word)
    if parts is not None:
        return clap_address(parts[0], parts[1])
    if not word.startswith(CLAP_PREFIX):
        return None
    path, sep, plugin_id = word[len(CLAP_PREFIX):].rpartition(ID_SEPARATOR)
    if not sep:
        path, plugin_id = plugin_id, None
    if not path or plugin_id == "" or "\0" in path:
        return None
    return clap_address(path, plugin_id)


def uri_word(uri):
    """A plugin uri as the daemon takes it.

    A clap: uri written with its path as it is (unencoded) made its address (clap_address), so any file name is one
    bare word; any other uri as it is.

    PRE: uri a str.
    POST: the address of a clap: uri with a path and an id, else uri unchanged; ProtocolError for a path holding a NUL.
    """
    if not isinstance(uri, str):
        raise ProtocolError("a plugin uri is a string, not %r" % (uri,))
    if not uri.startswith(CLAP_PREFIX):
        return uri
    path, sep, plugin_id = uri[len(CLAP_PREFIX):].rpartition(ID_SEPARATOR)
    if not sep or not path or not plugin_id:
        return uri
    return clap_address(path, plugin_id)


def pin_key(uri):
    """What a pin is keyed by: a clap: uri with its path decoded, so every spelling of one uri is one key.

    PRE: uri a str.
    POST: clap:<decoded path>#<id> for an address with an id that clap_address_parts reads, else uri unchanged.
    """
    if not isinstance(uri, str):
        raise ProtocolError("a plugin uri is a string, not %r" % (uri,))
    parts = clap_address_parts(uri) if ID_SEPARATOR in uri else None
    return uri if parts is None else "%s%s%s%s" % (CLAP_PREFIX, parts[0], ID_SEPARATOR, parts[1])


# ---- numbers


def _is_number(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def format_number(value):
    """A finite number as a word: its shortest digits that read back to the same double, laid out as ECMAScript's
    Number.prototype.toString lays them out, so both clients write one spelling: an integral value with no fraction,
    0.000001 in full, 1e-7 and 1e+21 with an exponent and no leading zero."""  # noqa: D205, D209
    if not _is_number(value):
        raise ProtocolError("%r is not a finite number" % (value,))
    x = float(value)
    if x == 0:
        return "0"
    sign = "-" if x < 0 else ""
    mantissa, _, exponent = repr(abs(x)).partition("e")
    whole, _, fraction = mantissa.partition(".")
    if fraction == "0":
        fraction = ""
    digits = (whole + fraction).lstrip("0")
    point = len(whole) + (int(exponent) if exponent else 0) - (len(whole + fraction) - len((whole + fraction).lstrip("0")))
    digits = digits.rstrip("0") or "0"
    k, n = len(digits), point
    if k <= n <= 21:
        return sign + digits + "0" * (n - k)
    if 0 < n <= 21:
        return sign + digits[:n] + "." + digits[n:]
    if -6 < n <= 0:
        return sign + "0." + "0" * (-n) + digits
    e = n - 1
    return sign + digits[0] + ("." + digits[1:] if k > 1 else "") + "e" + ("+" if e > 0 else "-") + str(abs(e))


_INT = re.compile(r"^-?[0-9]+$")
# a decimal numeral, as both clients read one (no digit separator, no other script's digits, no inf or nan)
_FLOAT = re.compile(r"^-?(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?$")


# ---- the installed files


def _pkg_config(*args):
    try:
        out = subprocess.run([os.environ.get("PKG_CONFIG", "pkg-config"), *args], capture_output=True, text=True)
    except OSError:
        return None
    return out.stdout.strip() if out.returncode == 0 and out.stdout.strip() else None


def _read(path, what):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError) as e:
        raise ProtocolError("%s %s is not readable (%s)" % (what, path, e)) from e


def _domain_texts(node, out):
    """Every word of a domain document with its English sentence: a word is its `const`, its sentence its `x-text`."""
    if isinstance(node, dict):
        if isinstance(node.get("const"), str) and isinstance(node.get("x-text"), str):
            out.setdefault(node["const"], node["x-text"])
        for v in node.values():
            _domain_texts(v, out)
    elif isinstance(node, list):
        for v in node:
            _domain_texts(v, out)


def _domains(d):
    """The domain documents of a contract directory, by name: <d>/<name>/<last segment>.json, one or two segments deep."""
    out = []
    for name in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        top = os.path.join(d, name)
        if not os.path.isdir(top):
            continue
        if os.path.isfile(os.path.join(top, name + ".json")):
            out.append(os.path.join(top, name + ".json"))
        for sub in sorted(os.listdir(top)):
            if os.path.isfile(os.path.join(top, sub, sub + ".json")):
                out.append(os.path.join(top, sub, sub + ".json"))
    return out


def search_paths(kind, contract_dirs=None, expand_home=False):
    """The default plugin search path of `kind` ("lv2" or "clap"), as the domain search-paths declares it.

    The folders, in the order they are searched, the one list every reader reads and none writes (CSD-02). A leading ~
    is the home of whoever reads it: kept as declared, or expanded under $HOME with expand_home. $CLAP_PATH and
    $LV2_PATH are the reader's own rule and are not read here. contract_dirs: the contract directories
    (OMX_CONTRACT_PATH, else omx-contract's contractdir variable); refuses by name when none holds the domain.

    PRE: kind is "lv2" or "clap".
    POST: the folders, in order, each once; ProtocolError when no contract directory holds the domain.
    """
    if kind not in ("lv2", "clap"):
        raise ProtocolError("search_paths: kind is lv2 or clap, not %r" % (kind,))
    if contract_dirs is None:
        env = os.environ.get("OMX_CONTRACT_PATH")
        contract_dirs = [d for d in env.split(":") if d] if env else list(getattr(_installed, "CONTRACT_DIRS", ())) or \
            [d for d in [_pkg_config("--variable=contractdir", "omx-contract")] if d]
    for d in contract_dirs:
        path = os.path.join(d, "search-paths", "search-paths.json")
        if os.path.isfile(path):
            doc = _read(path, "the domain")
            found = doc["components"]["schemas"]["SEARCH_PATHS_" + kind.upper()]["x-value"][kind]
            home = os.path.expanduser("~")
            return [home + f[1:] if expand_home and f.startswith("~") else f for f in found]
    raise ProtocolError("the domain search-paths is in none of the contract directories %s" % (list(contract_dirs),))


# a figure or a list the daemon has none for
NONE = "-"
# the largest count both clients hold exactly (a double's whole numbers)
_SAFE = 2 ** 53 - 1

# BEGIN GENERATED grouping-reasons (tools/grouping-reasons.py, from plugin-hostd's domain plugin-hostd/grouping): do not edit
class GroupingReason:
    """The reasons a plan gives (PLUGIN_HOSTD_GROUPING_REASONS): a controller compares against these and writes no
    reason word of its own. plan_get answers them as instance:reason; a plan-refused is followed by a colon and the
    number of the refusal."""  # noqa: D205, D209

    REFUSED = "refused"
    NO_PIN = "no-pin"
    NO_VERDICT = "no-verdict"
    VERDICT_ISOLATED = "verdict-isolated"
    FORMAT_WORLD = "format-world"
    HISTORY_CRASHED = "history-crashed"
    HISTORY_XRUNS = "history-xruns"
    COST_OVER = "cost-over"
    SIBLING = "sibling"
    FORMAT_MIXED = "format-mixed"
    GROUP_FULL = "group-full"
    GROUP_COST = "group-cost"
    COST_ASSUMED = "cost-assumed"
    NO_NEIGHBOUR = "no-neighbour"
    HISTORY_UNAVAILABLE = "history-unavailable"
    PLAN_REFUSED = "plan-refused"
    DEADLINE_OVER = "deadline-over"


# the reasons of a plan that a later plan may not give again with the chain as it is: the reasons that declare
# the group retry in the domain, read from it and chosen nowhere in code
RETRY_REASONS = (GroupingReason.NO_VERDICT, GroupingReason.PLAN_REFUSED)
# END GENERATED grouping-reasons


# BEGIN GENERATED placement-words (tools/placement-words.py, from this package's domain plugin-hostd-protocol): do not edit
class PlacementMode:
    """Each word of PLUGIN_HOSTD_PROTOCOL_PLACEMENTS: a placement mode of add's place=, place and a rack's placement=. A controller compares against these and writes none of its own."""

    AUTO = "auto"
    OWN = "own"
    CHAIN = "chain"
    POOL = "pool"


class PlacementReason:
    """Each word of PLUGIN_HOSTD_PROTOCOL_PLACEMENT_REASONS: a reason a placement reply gives, a value after ':' where the word has one. A controller compares against these and writes none of its own."""

    PERSON_CHOICE = "person-choice"
    RACK_DEFAULT = "rack-default"
    NO_RACK = "no-rack"
    PINS_OFF = "pins-off"
    PINNED = "pinned"
    NEEDS_ISOLATION = "needs-isolation"
    NOT_QUALIFIED_SHARED = "not-qualified-shared"
    QUALIFIED_SHARED = "qualified-shared"
    HISTORY = "history"
    COST_OVER = "cost-over"
    MEASURED_COST = "measured-cost"
    COST_UNKNOWN = "cost-unknown"
    THREAD_POOL = "thread-pool"
    CHAIN_REFUSED = "chain-refused"
    SHARED_BINARY = "shared-binary"
    SIBLING = "sibling"
    OWN_CHAIN_ONLY = "own-chain-only"
    DEADLINE_OVER = "deadline-over"
# END GENERATED placement-words


class Names:
    """The names a table declares, each an attribute valued with what it names (plugin-hostd-protocol#24): a client
    compares what it decoded against one, never a literal it writes. A name the table does not declare is an
    AttributeError, never a silent string; iterating gives the names. Calling it, where one is given, is `lookup`."""  # noqa: D205, D209

    def __init__(self, what, values, lookup=None):  # noqa: D107
        object.__setattr__(self, "_what", what)
        object.__setattr__(self, "_values", dict(values))
        object.__setattr__(self, "_lookup", lookup)

    def __getattr__(self, name):  # noqa: D105
        try:
            return self._values[name]
        except KeyError:
            raise AttributeError("the protocol declares no %s %s" % (self._what, name)) from None

    def __setattr__(self, name, value):  # noqa: D105
        raise AttributeError("the %s names are the table's" % self._what)

    def __iter__(self):  # noqa: D105
        return iter(sorted(self._values))

    def __dir__(self):  # noqa: D105
        return sorted(self._values)

    def __call__(self, *args):  # noqa: D102
        if self._lookup is None:
            raise TypeError("the %s names are not callable" % self._what)
        return self._lookup(*args)


def _short(code):
    """A reply code's constant: its last segment, snake case (reply.plugin-hostd.worker-spawn is worker_spawn)."""
    return code.rsplit(".", 1)[1].replace("-", "_")


class Protocol:
    """plugin-hostd's protocol as its installed files declare it.

    table: the protocol table (PLUGIN_HOSTD_PROTOCOL_TABLE, else where the installed package was told it is, else
    pkg-config's table variable of plugin-hostd-protocol);
    contract_dirs: omx-contract's contract directories (OMX_CONTRACT_PATH, else its contractdir variable), read for the
    sentences; datadir: where each package's catalogs/<lang>.json is (PLUGIN_HOSTD_PROTOCOL_DATADIR, else where the
    installed package was told it is, else pkg-config's datadir of plugin-hostd-protocol)."""  # noqa: D209

    def __init__(self, table=None, contract_dirs=None, datadir=None):  # noqa: D107
        table = table or os.environ.get("PLUGIN_HOSTD_PROTOCOL_TABLE") or getattr(_installed, "TABLE", None) or \
            _pkg_config("--variable=table", "plugin-hostd-protocol")
        if not table:
            raise ProtocolError("no protocol table: plugin-hostd-protocol-devel is not installed and "
                                "PLUGIN_HOSTD_PROTOCOL_TABLE is not set")
        self.table_path = table
        t = _read(table, "the protocol table")
        self.commands = {c["verb"]: c for c in t["commands"]}
        self.feedback = {f["line"]: f for f in t["feedback"]}
        self.protocol_errors = {e["message"]: e for e in t["protocol_errors"]}
        # the types of the named arguments of feedback lines and replies (plugin-hostd-protocol 0.5.6 and 0.5.7): a leaf
        # a pattern, a list its items and separator, a record its fields; a table before 0.5.6 has none
        self.types = t.get("arg_types") or {}
        self.names = {r["resp"]: r["code"] for r in t["reply_codes"]}
        self.codes = {v: k for k, v in self.names.items()}
        # the codes an identical request may pass later with no change by the caller (#23, D22, D23): the table's
        # declaration, never a list of names
        self._transient = frozenset(r["resp"] for r in t["reply_codes"] if r.get("transient") is True)
        # the codes that leave no mark on the plugin, no verdict and no history (the pin-refused class, ruled
        # 2026-11-15): the table's declaration too
        self._leaves_no_mark = frozenset(r["resp"] for r in t["reply_codes"] if r.get("leaves_no_mark") is True)
        # the verbs and the reply codes as constants (#24); two codes of one last segment would be one name: refused
        self.verb = Names("verb", {w: w for w in list(self.commands) + list(self.feedback)})
        short = {}
        for code in self.codes:
            if _short(code) in short:
                raise ProtocolError("the codes %s and %s share the constant %s" % (short[_short(code)], code, _short(code)))
            short[_short(code)] = code
        self.code = Names("code", short, self._code)
        if contract_dirs is None:
            env = os.environ.get("OMX_CONTRACT_PATH")
            contract_dirs = [d for d in env.split(":") if d] if env else list(getattr(_installed, "CONTRACT_DIRS", ())) or \
                [d for d in [_pkg_config("--variable=contractdir", "omx-contract")] if d]
        self.datadir = datadir or os.environ.get("PLUGIN_HOSTD_PROTOCOL_DATADIR") or getattr(_installed, "DATADIR", None) or \
            _pkg_config("--variable=datadir", "plugin-hostd-protocol") or \
            os.path.dirname(os.path.dirname(os.path.abspath(table)))
        self.sentences, self.owners = {}, {}
        # the domains of each directory, <contractdir>/<domain>/<domain>.json one or two segments deep (_domains), and
        # nothing else: the words plugin-hostd-protocol, omx-clap and the others declare are domains, and a
        # <contractdir>/3/<package>/verbs.json (the old home of the protocol's words, before 0.8.0) is never read, so a
        # stale one cannot shadow the domain's sentence; a word's owner is its domain's info.x-owner, else the domain
        for d in contract_dirs:
            for path in _domains(d):
                doc = _read(path, "the domain")
                info = (doc.get("info") or {}) if isinstance(doc, dict) else {}
                owner = info.get("x-owner") or os.path.basename(os.path.dirname(path))
                found = {}
                _domain_texts(doc, found)
                for code, text in found.items():
                    if code in self.codes and code not in self.sentences:
                        self.sentences[code] = text
                        self.owners[code] = owner
        self._catalogs = {}
        self._reader = None

    # ---- commands

    def _arg(self, kind, value):
        if kind == "int":
            if not _is_number(value) or float(value) != int(value):
                raise ProtocolError("%r is not an integer" % (value,))
            return str(int(value))
        if kind == "float":
            return format_number(value)
        if isinstance(value, str):
            return _word(value)
        if _is_number(value):
            return format_number(value)
        raise ProtocolError("%r is not a word" % (value,))

    def encode(self, verb, args, tag=None):
        """The line of a command the table declares: the first form whose arguments fit, after @<tag> when a request
        tag is given (the tags extension: the answer carries the same tag)."""  # noqa: D205, D209
        command = self.commands.get(verb)
        if command is None:
            raise ProtocolError("the protocol declares no command %s" % verb)
        why = "no form of %s takes %d arguments" % (verb, len(args))
        for form in command["forms"]:
            kinds = form["args"] or []
            if len(args) < len(kinds) or (len(args) > len(kinds) and not form.get("tail")):
                continue
            try:
                out = [self._arg(k, a) for k, a in zip(kinds, args)]
                out += [self._arg("word", a) for a in args[len(kinds):]]
            except ProtocolError as e:
                why = "%s: %s" % (verb, e)
                continue
            return " ".join(([] if tag is None else ["@" + tag]) + [verb] + out)
        raise ProtocolError(why)

    def decode(self, line):
        """A command line back into {"verb", "args"} and its request tag ("tag", when it starts with @<tag>): the first
        form its words fit, each argument as its type."""  # noqa: D205, D209
        w = words(line)
        tag = None
        if w and w[0].startswith("@"):
            tag, w = w[0][1:], w[1:]
        if not w or w[0] not in self.commands:
            raise ProtocolError("the protocol declares no command %s" % (w[0] if w else "(empty)"))
        verb, rest = w[0], w[1:]
        for form in self.commands[verb]["forms"]:
            kinds = form["args"] or []
            if len(rest) < len(kinds) or (len(rest) > len(kinds) and not form.get("tail")):
                continue
            try:
                return {"tag": tag, "verb": verb,
                        "args": [self._value(k, v) for k, v in zip(kinds, rest)] + rest[len(kinds):]}
            except ProtocolError:
                continue
        raise ProtocolError("no form of %s reads %s" % (verb, line))

    def _value(self, kind, word):
        if kind == "int":
            if not _INT.match(word):
                raise ProtocolError("%s is not an integer" % word)
            return int(word)
        if kind == "float":
            if not _FLOAT.match(word):
                raise ProtocolError("%s is not a number" % word)
            v = float(word)
            if not math.isfinite(v):
                raise ProtocolError("%s is not a finite number" % word)
            return v
        return word

    def reencode(self, line):
        """A command line decoded and encoded again: the client's own spelling of it."""
        d = self.decode(line)
        return self.encode(d["verb"], d["args"], d["tag"])

    # ---- replies

    def parse(self, line):
        """What the host or the daemon answered: a tag (@<tag>) and a sequence number (#<n>) first when the line carries
        them, then resp <code> [data], a protocol error, or a feedback line by its declared arguments."""  # noqa: D205, D209
        w = words(line)
        tag = seq = None
        if w and w[0].startswith("@") and len(w[0]) > 1:
            tag, w = w[0][1:], w[1:]
        if w and w[0].startswith("#") and _INT.match(w[0][1:]) and not w[0][1:].startswith("-"):
            seq, w = int(w[0][1:]), w[1:]
        if not w:
            raise ProtocolError("an empty reply")
        if w[0] == "resp":
            if len(w) < 2 or not _INT.match(w[1]):
                raise ProtocolError("resp with no code: %s" % line)
            code = int(w[1])
            return {"kind": "resp", "tag": tag, "seq": seq, "code": code, "name": self.names.get(code), "data": w[2:]}
        error = self.protocol_errors.get(" ".join(w))
        if error is not None:
            return {"kind": "protocol_error", "tag": tag, "seq": seq, "code": error["code"], "name": error["name"]}
        fb = self.feedback.get(w[0])
        if fb is not None and fb.get("forms") and all(f.get("names") for f in fb["forms"]):
            # a line of plugin-hostd's own: of its declared forms, the one with the most arguments its words fit first
            # (instance_verb_dropped's suspect form before the one whose command takes the rest), each word its type
            why = None
            for form in sorted(fb["forms"], key=lambda f: -len(f["args"])):
                try:
                    fields = self._read_form(form, w[1:])
                except ProtocolError as e:
                    why = e
                    continue
                return {"kind": "feedback", "tag": tag, "seq": seq, "line": w[0], "args": list(fields.values()),
                        "fields": fields}
            raise ProtocolError("no form of %s reads %s: %s" % (w[0], line, why))
        if fb is not None:
            kinds, rest = fb["args"], w[1:]
            if kinds is not None:
                if len(rest) < len(kinds) or (len(rest) > len(kinds) and not fb.get("tail")):
                    raise ProtocolError("%s takes %d arguments: %s" % (w[0], len(kinds), line))
                args = [self._value(k, v) for k, v in zip(kinds, rest)] + rest[len(kinds):]
            else:
                args = rest
            return {"kind": "feedback", "tag": tag, "seq": seq, "line": w[0], "args": args}
        raise ProtocolError("no reply the protocol declares: %s" % line)

    # ---- words of a declared type (plugin-hostd-protocol's arg_types)

    def _pattern(self, kind):
        """the pattern of a type: a declared one's, or literal words a|b spelled out"""  # noqa: D403, D415
        t = self.types.get(kind)
        return t["pattern"] if t is not None else "|".join(re.escape(w) for w in kind.split("|"))

    def _leaf(self, kind, word):
        """a leaf type's value: a number for the numeric types, None for the none word of a core or an amount, the word
        otherwise"""  # noqa: D205, D209, D403, D415
        if kind in ("core", "amount") and word == NONE:
            return None
        if kind in ("int", "uint", "core", "amount"):
            n = int(word)
            if abs(n) > _SAFE:
                raise ProtocolError("%s is past the counts both clients read alike" % word)
            return n
        if kind == "hex":
            return int(word, 16)
        if kind in ("number", "float"):
            v = float(word)
            if not math.isfinite(v):
                raise ProtocolError("%s is not a finite number" % word)
            return v
        return word

    def read_word(self, kind, word):
        """One word as its declared type: a leaf by its pattern, a list as a list (its first none word an empty one, a
        further none word itself: history's unavailable is not its "-", #86), a record as {field: value}, its fields found by the record's own pattern, so a field may hold the separator;
        literal words a|b as the word. ProtocolError when the word is not of the type."""  # noqa: D205, D209
        t = self.types.get(kind)
        if t is None:
            if kind in ("int", "float", "word"):
                return self._value(kind, word)
            if word in kind.split("|"):
                return word
            raise ProtocolError("%s is not one of %s" % (word, kind))
        if "items" in t:
            items = t["items"]
            nones = items["none"].split("|") if items.get("none") else []
            if word in nones:
                return [] if word == nones[0] else word
            return [self.read_word(items["type"], w) for w in word.split(items["separator"])]
        if "fields" in t:
            f = t["fields"]
            whole = re.escape(f["separator"]).join("(%s)" % self._pattern(k) for k in f["args"])
            m = re.fullmatch(whole, word)
            if not m:
                raise ProtocolError("%s is not a %s" % (word, kind))
            return {n: self.read_word(k, v) for n, k, v in zip(f["names"], f["args"], m.groups())}
        if not re.fullmatch(t["pattern"], word, re.S):
            raise ProtocolError("%s is not a %s" % (word, kind))
        return self._leaf(kind, word)

    def _read_form(self, form, words_, code=None):
        """{name: value} of words by a form (args, names; repeat: the last repeated over the rest; a rest type the rest
        of the line), or ProtocolError"""  # noqa: D205, D209, D415
        args, names = form["args"], form["names"]
        rest_type = bool(args) and self.types.get(args[-1], {}).get("rest", False)
        if rest_type:
            if len(words_) < len(args) - 1:
                raise ProtocolError("%d words, %d wanted" % (len(words_), len(args)))
            words_ = words_[:len(args) - 1] + [" ".join(words_[len(args) - 1:])]
        if form.get("repeat"):
            head, rest = words_[:len(args) - 1], words_[len(args) - 1:]
            if len(head) != len(args) - 1:
                raise ProtocolError("%d words, at least %d wanted" % (len(words_), len(args) - 1))
            if form.get("resp") == "count" and code is not None and code != len(rest):
                raise ProtocolError("resp %d counts %d words, and %d follow" % (code, code, len(rest)))
        elif len(words_) != len(args):
            raise ProtocolError("%d words, %d wanted" % (len(words_), len(args)))
        else:
            head, rest = words_, []
        out = {n: self.read_word(k, w) for n, k, w in zip(names, args, head)}
        if form.get("repeat"):
            out[names[-1]] = [self.read_word(args[-1], w) for w in rest]
        return out

    def read_reply(self, verb, data, code=None):
        """A reply's words after resp <code>, by the reply_form with the most arguments they fit: {name: value}, each word
        as its declared type (read_word). code: resp's number, which a count reply is held to. ProtocolError for a verb
        with no typed reply, or words no form takes."""  # noqa: D205, D209
        cmd = self.commands.get(verb)
        forms = (cmd or {}).get("reply_forms")
        if not forms:
            raise ProtocolError("the protocol types no reply of %s" % verb)
        why = None
        for form in sorted(forms, key=lambda f: -len(f["args"])):
            try:
                return self._read_form(form, list(data), code)
            except ProtocolError as e:
                why = e
        raise ProtocolError("no reply form of %s reads %s: %s" % (verb, " ".join(data), why))

    # ---- the replies with a shape of their own

    def _cores_of(self, segments, cores):
        """a plan's cores in its segments' shape: each member's core, None for one that is not pinned; ProtocolError
        when the shapes differ"""  # noqa: D205, D209, D403, D415
        if [len(c) for c in cores] != [len(seg) for seg in segments]:
            raise ProtocolError("the cores %r are not the shape of the segments %r" % (cores, segments))
        return cores

    def read_plan(self, data):
        """What plan answers after resp 0, as words, read by the table's reply_forms: the segments in signal order, each
        the instances that share a worker, and the cores, the same shape with the audio core of each member's worker
        (None for one that is not pinned)."""  # noqa: D205, D209
        r = self.read_reply("plan", data)
        return {"segments": r["segments"], "cores": self._cores_of(r["segments"], r["cores"])}

    def read_plan_get(self, data):
        """What plan_get answers after resp 0, as words, read by the table's reply_forms: the plan as read_plan gives it
        and, between the segments and the cores, the members that have a reason, in the daemon's order: the instance,
        the reason as it is written, its word (PLUGIN_HOSTD_GROUPING_REASONS), the reply code a plan-refused carries with
        its name, and retry, whether a later plan may answer otherwise without the chain changing (RETRY_REASONS)."""  # noqa: D205, D209
        r = self.read_reply("plan_get", data)
        reasons = []
        for item in r["reasons"]:
            word, _, detail = item["reason"].partition(":")
            code = int(detail) if _INT.match(detail) else None
            reasons.append({"instance": item["instance"], "reason": item["reason"], "word": word, "code": code,
                            "name": None if code is None else self.names.get(code), "retry": word in RETRY_REASONS})
        return {"segments": r["segments"], "reasons": reasons, "cores": self._cores_of(r["segments"], r["cores"])}

    def read_estimate(self, data):
        """What estimate answers after resp 0, as words, read by the table's reply_forms, each figure by the name the
        protocol gives it; None for one the daemon has no figure for (-). members: the members no figure could be read for, counted from 0 in the order
        they were asked, each with the reply code that says why and its name. verdict and reason: the host's insert
        verdict on the last member, the candidate, and the reason word that gave it, the domain estimate's words; a
        client shows them and computes no verdict."""  # noqa: D205, D209
        r = self.read_reply("estimate", data)
        out = {k: r[k] for k in ("latency_frames", "cpu_percent", "ram_bytes", "workers", "unknown_count",
                                    "ram_used_bytes", "ram_added_bytes", "ram_budget_bytes", "ram_unknown_count",
                                    "verdict", "reason")}
        out["members"] = [{"member": u["position"], "code": u["code"], "name": self.names.get(u["code"])}
                          for u in r["unknown"]]
        return out

    # ---- codes

    # code: the reply codes by their constant (code.worker_spawn), and called, a code's number by its name

    def _code(self, name):
        """The number of a reply code by its name (reply.<group>.<reason>); ProtocolError for one the table lacks."""
        if name not in self.codes:
            raise ProtocolError("the protocol declares no code %s" % name)
        return self.codes[name]

    def transient(self, code):
        """Whether a refusal is transient, by its number or its name: an identical request may succeed later with no
        change by the caller, as the table declares it. ProtocolError for a code the table lacks."""  # noqa: D205, D209
        resp = self._code(code) if isinstance(code, str) else code
        if resp not in self.names:
            raise ProtocolError("the protocol declares no code %s" % code)
        return resp in self._transient

    def leaves_no_mark(self, code):
        """Whether a refusal leaves no mark on the plugin, by its number or its name.

        No verdict and no history is written for it, as the table declares it (a refused pin: the plugin is not
        marked, and the same request is refused again until the pin changes, so it is not transient). ProtocolError
        for a code the table lacks.
        """
        resp = self._code(code) if isinstance(code, str) else code
        if resp not in self.names:
            raise ProtocolError("the protocol declares no code %s" % code)
        return resp in self._leaves_no_mark

    def name(self, code):
        """The name of a reply code, or None for a number the table gives no name."""
        return self.names.get(code)

    def sentence(self, code, lang="en"):
        """What a reply code says to an operator: in English from the vocabulary, or in `lang` from its owner's catalog
        as omx-contract's reader reads it, the entry's text whatever its shape, and the English sentence where the
        catalog has none or only a stale machine one (#78); None for a code with no sentence."""  # noqa: D205, D209
        name = self.names.get(code)
        if name is None:
            return None
        english = self.sentences.get(name)
        if lang == "en":
            return english
        owner = self.owners.get(name)
        if owner is None:
            return english
        if self._reader is None:
            self._reader = _catalog_reader()
        key = (owner, lang)
        if key not in self._catalogs:
            self._catalogs[key] = self._reader.load_catalog(owner, lang, root=self.datadir)
        return self._reader.sentence_of(self._catalogs[key], name, english)
