#!/usr/bin/env python3
"""Generate explicit NOT_IMPLEMENTED stubs for every BBF_API function of a public header.

Owner: A-CORE. Used once at G0 to seed owner directories so the tree links; owners replace the generated file.
Rules of the generated code (contract v1.0.0):
  int / bbf_status / enum results -> BBF_E_NOT_IMPLEMENTED (or BBF_E_ARG when the first parameter is a NULL handle)
  pointer results                 -> NULL, bbf_error *err (if present) set to BBF_E_NOT_IMPLEMENTED
  const char * results            -> "" (borrowed empty string)
  void                            -> no effect
  predicate functions listed with --bool (documented "returns 1 if ...") -> 0, i.e. fail-closed "no"
Usage: gen_stubs.py <header> <domain> [--skip name,name] [--bool name,name] > out.c
"""
import re
import sys

def parse(header):
    text = open(header, encoding="utf-8").read()
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    protos = []
    for m in re.finditer(r"BBF_API\s+([^;{]+?)\(([^;]*?)\)\s*;", text, flags=re.S):
        head, params = " ".join(m.group(1).split()), " ".join(m.group(2).split())
        nm = re.match(r"(.*?)([A-Za-z_][A-Za-z0-9_]*)$", head)
        ret, name = nm.group(1).strip(), nm.group(2)
        protos.append((ret, name, params))
    return protos

def split_params(params):
    out, depth, cur = [], 0, ""
    for ch in params:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip()); cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return [] if out == ["void"] else out

def pname(p):
    m = re.search(r"\(\s*\*\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)", p)
    if m:
        return m.group(1)
    p = re.sub(r"\[[^\]]*\]", "", p)
    return re.findall(r"[A-Za-z_][A-Za-z0-9_]*", p)[-1]

def main():
    header, domain = sys.argv[1], sys.argv[2]
    skip, boolean = set(), set()
    args = sys.argv[3:]
    while args:
        flag, val = args[0], args[1]
        (skip if flag == "--skip" else boolean).update(val.split(","))
        args = args[2:]
    inc = header.split("include/")[-1]
    print(f"/* GENERATED G0 SEED STUB for {inc} by tools/ci/gen_stubs.py (A-CORE bootstrap).")
    print(" * Every function reports BBF_E_NOT_IMPLEMENTED (never success). Ownership passes to the implementation owner")
    print(" * at G0 GO (docs/development/phase02/OWNERSHIP.md); replace this file with the real implementation. */")
    print(f'#include "{inc}"\n')
    for ret, name, params in parse(header):
        if name in skip:
            continue
        ps = split_params(params)
        names = [pname(p) for p in ps]
        print(f"{ret} {name}({params if params else 'void'}) {{")
        for n in names:
            print(f"    (void){n};")
        has_err = any(re.search(r"bbf_error\s*\*\s*err$", p) for p in ps)
        if name in boolean:
            print("    return 0;   /* predicate: fail-closed \"no\" until implemented */")
        elif ret == "void":
            pass
        elif ret.endswith("*") and "char" in ret and ret.startswith("const"):
            print('    return "";')
        elif ret.endswith("*"):
            if has_err:
                print(f'    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "{domain}", "{name} is not implemented in G0");')
            print("    return NULL;")
        else:
            first_handle = bool(ps) and re.match(r"^bbf_[a-z_]+\s*\*\s*[A-Za-z_]\w*$", ps[0]) is not None
            if has_err:
                if first_handle:
                    print(f'    if (!{names[0]}) return bbf_err(err, BBF_E_ARG, "{domain}", "NULL handle");')
                print(f'    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "{domain}", "{name} is not implemented in G0");')
            else:
                if first_handle:
                    print(f"    if (!{names[0]}) return BBF_E_ARG;")
                print("    return BBF_E_NOT_IMPLEMENTED;")
        print("}\n")

main()
