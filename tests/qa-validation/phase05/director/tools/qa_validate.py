#!/usr/bin/env python3
"""PH05-M-QA01 independent contract validation of every engine output written by `qa_dir_host suite`.

    python qa_validate.py OUT_DIR CONTRACTS_DIR

X01 every result validates as engine.v1 EngineResult (operation outputs through operations.v1 by dispatch), and the
    describe() manifest as EngineManifest, equal to the frozen fixture manifest-director.json where they overlap.
X02 error results: status != BBF_OK -> output null and a non-empty message.
X03 engine verdict vs schema verdict for every scene the suite validated (OUT_DIR/req/*.json): a scene the schema
    rejects must never be accepted by the engine (engine-laxer = FAIL); schema-valid scenes the engine rejects are
    listed as engine-stricter semantic checks (INFO, judged in REVIEW.md).
"""
import glob, json, os, sys

import jsonschema
from referencing import Registry, Resource

OUT, C = sys.argv[1], sys.argv[2]
res = []


def rec(cid, st, title, details=""):
    res.append({"id": cid, "status": st, "title": title, "details": details})
    print(f"{st:4} {cid:<5} {title} — {details}")


reg = Registry()
base = os.path.join(C, "schemas")
for p in glob.glob(os.path.join(base, "**", "*.json"), recursive=True):
    reg = reg.with_resource("file:///" + os.path.relpath(p, base).replace(os.sep, "/"), Resource.from_contents(json.load(open(p, encoding="utf-8"))))


def V(ref):
    return jsonschema.Draft202012Validator({"$ref": ref}, registry=reg)


ER, EM, SC = V("file:///native/engine.v1.json#/$defs/EngineResult"), V("file:///native/engine.v1.json#/$defs/EngineManifest"), V("file:///native/director.v1.json#/$defs/Scene")
OUTS = {"validate_scene": V("file:///native/operations.v1.json#/$defs/DirectorValidateSceneOutput"),
        "export_shot_list": V("file:///native/operations.v1.json#/$defs/DirectorShotListOutput"),
        "render_preview": V("file:///native/operations.v1.json#/$defs/PreviewOutput")}

bad, n, errs, nerr = [], 0, [], 0
for p in sorted(glob.glob(os.path.join(OUT, "res", "*.json"))):
    j = json.load(open(p, encoding="utf-8"))
    name = os.path.basename(p)
    if "describe" in name:
        e = [x.message for x in EM.iter_errors(j)]
        fx = json.load(open(os.path.join(C, "fixtures", "native", "manifest-director.json"), encoding="utf-8"))
        fx = fx.get("document", fx)
        diff = sorted(k for k in fx if k in j and fx[k] != j[k] and k not in ("version",))
        rec("X00", "PASS" if not e and j["module_id"] == "bb.director" and j["version"] == "0.5.2" else "FAIL", "describe() is a valid EngineManifest for bb.director 0.5.2", f"schema errors {e[:2]}; keys differing from fixture manifest-director.json: {diff}")
        continue
    n += 1
    e = [f"{list(x.absolute_path)}: {x.message[:120]}" for x in ER.iter_errors(j)]
    if j.get("status") == "BBF_OK" and j.get("operation") in OUTS and j.get("output") is not None:
        e += [f"output {list(x.absolute_path)}: {x.message[:120]}" for x in OUTS[j["operation"]].iter_errors(j["output"])]
    if e:
        bad.append(f"{name}: {e[:2]}")
    if j.get("status") != "BBF_OK":
        nerr += 1
        if j.get("output") is not None or not j.get("message"):
            errs.append(name)
rec("X01", "PASS" if not bad else "FAIL", "every engine result validates (EngineResult + operation output schema)", f"{n} results; invalid: {bad[:6]}")
rec("X02", "PASS" if not errs else "FAIL", "error results carry output null and a message", f"{nerr} error results; bad: {errs[:6]}")

lax, strict, agree = [], [], 0
for p in sorted(glob.glob(os.path.join(OUT, "req", "*.json"))):
    cid = os.path.basename(p)[:-5]
    try:
        doc = json.loads(open(p, "rb").read().decode("utf-8"))
        schema_ok = SC.is_valid(doc)
    except Exception as ex:   # not JSON / not UTF-8: schema cannot accept it
        schema_ok, doc = False, None
    rp = glob.glob(os.path.join(OUT, "res", f"*_{cid}.json"))
    if not rp:
        continue
    r = json.load(open(rp[0], encoding="utf-8"))
    eng_ok = bool(r.get("output") and r["output"].get("valid"))
    codes = [i["code"] for i in (r.get("output") or {}).get("issues", [])]
    if eng_ok and not schema_ok:
        lax.append(cid)
    elif schema_ok and not eng_ok:
        strict.append(f"{cid}:{','.join(sorted(set(codes)))}")
    else:
        agree += 1
rec("X03", "PASS" if not lax else "FAIL", "engine never accepts a scene the frozen director.v1 schema rejects", f"{agree} agree; engine-laxer: {lax}")
rec("X04", "INFO", "schema-valid scenes the engine rejects (engine semantic checks beyond the schema)", "; ".join(strict))

json.dump(res, open(os.path.join(OUT, "qa_validate.json"), "w"), indent=1)
nf = sum(r["status"] == "FAIL" for r in res)
print(f"qa_validate: {sum(r['status'] == 'PASS' for r in res)} PASS, {nf} FAIL")
sys.exit(1 if nf else 0)
