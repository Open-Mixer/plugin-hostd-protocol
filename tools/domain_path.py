# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
"""tools/domain_path.py: where another package's domain is read from. A domain <name> is the document
<contractdir>/<name>/<last segment of name>.json (omx-contract docs/contract-dir.md, "Domains"); the contract directories
are the entries of OMX_CONTRACT_PATH (a colon list, the first that holds the domain wins), then the installed one
(pkg-config --variable=contractdir omx-contract, else /usr/share/omx-contract/contract.d). A domain no directory holds is
a refusal that names the domain and the directories it looked in: nothing is read from a copy."""
import atexit, json, os, shutil, subprocess, sys, tempfile


def contract_dirs():
    dirs = [d for d in os.environ.get("OMX_CONTRACT_PATH", "").split(":") if d]
    try:
        out = subprocess.run(["pkg-config", "--variable=contractdir", "omx-contract"], capture_output=True, text=True).stdout.strip()
    except OSError:
        out = ""
    return dirs + [out or "/usr/share/omx-contract/contract.d"]


def read_domain(name, who):
    leaf = name.rsplit("/", 1)[-1]
    dirs = contract_dirs()
    for d in dirs:
        path = os.path.join(d, name, leaf + ".json")
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as f:
                return json.load(f)
    sys.exit("%s: no domain %s in %s" % (who, name, ", ".join(dirs)))


def _pkg_var(var):
    """One pkg-config variable of omx-contract.

    PRE: var is a non-empty string.
    POST: its value, stripped; "" when pkg-config or the variable is absent."""
    assert isinstance(var, str) and var, "PRE: a variable name: %r" % var
    try:
        out = subprocess.run(["pkg-config", "--variable=" + var, "omx-contract"], capture_output=True, text=True).stdout.strip()
    except OSError:
        out = ""
    assert isinstance(out, str) and out == out.strip(), "POST: a stripped string"
    return out


def contract_shadow(tree, contractdir):
    """The installed omx-contract package less the files whose every item a domain of `tree` now declares, staged as a
    contract directory of its own (make's CONTRACT_SHADOW, W12): read ahead of `contractdir`, each such item has one home,
    while the served omx-contract still carries its copy. Removed at exit.

    PRE: tree is a directory (a tree holding contract.d); contractdir is a string (a contract directory, maybe absent).
    POST: None when contractdir holds no omx-contract package or no file of it moves here; else a directory holding
    omx-contract/ without those files, as install-contract-dir.sh stages it."""
    assert os.path.isdir(tree) and isinstance(contractdir, str), "PRE: a tree and a contract directory path: %r %r" % (tree, contractdir)
    from importlib import util
    spec = util.spec_from_file_location("moving_in", os.path.join(os.path.dirname(os.path.abspath(__file__)), "moving-in.py"))
    mod = util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    moved = mod.moving_in(contractdir, os.path.join(tree, "contract.d")) if os.path.isdir(os.path.join(contractdir, "omx-contract")) else []
    if not moved:
        return None
    icd = [p for p in (os.path.join(_pkg_var("datadir"), "install-contract-dir.sh"),
                       os.path.join(os.environ.get("OMX_CONTRACT_DIR", ""), "tools", "install-contract-dir.sh")) if os.path.isfile(p)]
    if not icd:
        sys.exit("domain_path: the served omx-contract carries %s, which a domain here declares, and no "
                 "install-contract-dir.sh stages it without them" % " ".join(moved))
    version = subprocess.run(["pkg-config", "--modversion", "omx-contract"], capture_output=True, text=True).stdout.strip()
    shadow = tempfile.mkdtemp(prefix="contract-shadow-")
    atexit.register(shutil.rmtree, shadow, True)
    x = ["-x", "MANIFEST.json"] + [a for f in moved for a in ("-x", f)]
    r = subprocess.run(["sh", icd[0]] + x + ["omx-contract", version, os.path.join(contractdir, "omx-contract"), shadow, "data"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("domain_path: staging omx-contract without %s failed: %s" % (" ".join(moved), r.stderr.strip()))
    assert os.path.isdir(os.path.join(shadow, "omx-contract")) and not any(
        os.path.exists(os.path.join(shadow, "omx-contract", f)) for f in moved), "POST: the staged package lacks %s" % moved
    return shadow


def render_env(tree):
    """The environment of `omx-contract render --installed` over a tree's own domains, as make check-domain-renders
    reads them: <tree>/contract.d first, then the installed omx-contract less the files a domain here now declares
    (contract_shadow, W12), then the contract directories above that exist, so a reference of a domain of the tree to
    an installed owner's domain (plugin-db's, say) resolves and a moving item has one home.

    PRE: tree is a directory.
    POST: a copy of os.environ whose OMX_CONTRACT_PATH starts with <tree>/contract.d."""
    assert os.path.isdir(tree), "PRE: tree is a directory: %r" % tree
    env = dict(os.environ)
    dirs = [d for d in contract_dirs() if os.path.isdir(d)]
    shadow = contract_shadow(tree, contract_dirs()[-1])
    env["OMX_CONTRACT_PATH"] = ":".join([os.path.join(tree, "contract.d")] + ([shadow] if shadow else []) + dirs)
    assert env["OMX_CONTRACT_PATH"].split(":")[0] == os.path.join(tree, "contract.d"), "POST: contract.d is read first"
    return env
