#!/usr/bin/env python3
"""PRV-R03 / PRV-003: friendly dependency preflight for the ENGINEERING acquisition tools (developer tooling, never the
product workflow; the product installs packages itself, see docs/development/remediation/prv-r03/ACQUISITION.md).

  python tools/release/eng_preflight.py            # exit 0 when every pinned dependency is importable at its pin
Imported by the acquisition tools before anything else: a missing module ends with ONE message naming it and the
bootstrap command, instead of a traceback (PRV-003: `import yaml` ModuleNotFoundError)."""
import importlib, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REQ = os.path.join(HERE, "requirements-engineering.txt")
# module -> (distribution, pinned version, required by)
DEPS = {"yaml": ("PyYAML", "6.0.2", "required"), "cryptography": ("cryptography", "44.0.0", "optional")}
BOOTSTRAP = ("python -m venv .venv\n"
             "  .venv\\Scripts\\python -m pip install --require-hashes -r tools/release/requirements-engineering.txt   (Windows)\n"
             "  .venv/bin/python -m pip install --require-hashes -r tools/release/requirements-engineering.txt        (Linux/macOS)")


def check(need=("yaml",), want=("cryptography",)):
    """returns a list of problems (empty = ok)."""
    probs = []
    if sys.version_info < (3, 9):
        probs.append(f"Python 3.9 or newer is required (this is {sys.version.split()[0]})")
    for mod in tuple(need) + tuple(want):
        dist, pin, _ = DEPS[mod]
        try:
            m = importlib.import_module(mod)
        except ImportError:
            if mod in need:
                probs.append(f"missing Python package {dist}=={pin} (module '{mod}')")
            continue
        v = getattr(m, "__version__", "")
        if mod in need and v and v != pin:
            probs.append(f"{dist} {v} is installed; the tools are tested with the pinned {pin}")
    return probs


def require(need=("yaml",), want=("cryptography",), tool=""):
    probs = check(need, want)
    hard = [p for p in probs if p.startswith(("missing", "Python"))]
    if hard:
        sys.stderr.write(f"{tool or 'engineering tool'}: dependency preflight failed - nothing was downloaded or written.\n")
        for p in probs:
            sys.stderr.write(f"  - {p}\n")
        sys.stderr.write(f"Create the pinned engineering environment once:\n  {BOOTSTRAP}\n")
        sys.exit(3)
    for p in probs:
        sys.stderr.write(f"note: {p}\n")


if __name__ == "__main__":
    pr = check()
    for p in pr:
        print("-", p)
    print("PREFLIGHT", "FAIL" if any(p.startswith(("missing", "Python")) for p in pr) else "OK")
    sys.exit(1 if any(p.startswith(("missing", "Python")) for p in pr) else 0)
