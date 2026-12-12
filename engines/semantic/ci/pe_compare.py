#!/usr/bin/env python3
"""PH06-SEM-FP32-I04 reproducibility check: compare two independent build legs byte for byte.

    pe_compare.py DIR_A DIR_B OUT_JSON

For each binary (onnxruntime.dll, bbss_ort.dll): SHA-256, size, bit identity. When the bytes differ: PE header fields,
per-section digests, debug directory (type, CodeView GUID/age/path), the differing byte ranges (coalesced) mapped to
their section, and a printable-text context around the first ranges, so the cause of a difference is diagnosable.
Also compares the recorded build configurations and the notice files. Reports as found; never claims more.
"""
import hashlib, json, os, sys
import pefile

BINS = ("onnxruntime.dll", "bbss_ort.dll")
TEXTS = ("ThirdPartyNotices-onnxruntime.txt", "LICENSE-onnxruntime.txt")
EXPECTED_CONFIG_DIFF = {"runner", "leg"}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def section_of(pe, off):
    for s in pe.sections:
        if s.PointerToRawData <= off < s.PointerToRawData + s.SizeOfRawData:
            return s.Name.rstrip(b"\0").decode(errors="replace")
    return "header" if off < pe.OPTIONAL_HEADER.SizeOfHeaders else "overlay"


def debug_info(pe):
    out = []
    for d in getattr(pe, "DIRECTORY_ENTRY_DEBUG", []):
        e = {"type": d.struct.Type, "timedatestamp": d.struct.TimeDateStamp, "size": d.struct.SizeOfData}
        cv = getattr(d, "entry", None)
        if cv is not None and hasattr(cv, "Signature_String"):
            e["codeview_guid"] = cv.Signature_String
            e["codeview_age"] = getattr(cv, "Age", None)
            e["pdb"] = getattr(cv, "PdbFileName", b"").rstrip(b"\0").decode(errors="replace")
        out.append(e)
    return out


def printable(b):
    return "".join(chr(c) if 32 <= c < 127 else "." for c in b)


def diff_ranges(A, B, limit=4096):
    n = min(len(A), len(B)); r = []; i = 0
    while i < n and len(r) < limit:
        if A[i] != B[i]:
            j = i
            while j < n and A[j] != B[j] and j - i < 1 << 20:
                j += 1
            if r and i - r[-1][1] <= 8:
                r[-1][1] = j
            else:
                r.append([i, j])
            i = j
        else:
            i += 1
    return r


def compare_bin(pa, pb):
    A, B = open(pa, "rb").read(), open(pb, "rb").read()
    r = {"a_sha256": sha(A), "b_sha256": sha(B), "a_bytes": len(A), "b_bytes": len(B), "bit_identical": A == B}
    if A == B:
        return r
    ea, eb = pefile.PE(pa), pefile.PE(pb)
    r["header"] = {"timedatestamp": [ea.FILE_HEADER.TimeDateStamp, eb.FILE_HEADER.TimeDateStamp],
                   "checksum": [ea.OPTIONAL_HEADER.CheckSum, eb.OPTIONAL_HEADER.CheckSum],
                   "size_of_image": [ea.OPTIONAL_HEADER.SizeOfImage, eb.OPTIONAL_HEADER.SizeOfImage]}
    secs = {}
    for s in ea.sections:
        n = s.Name.rstrip(b"\0").decode(errors="replace")
        t = next((x for x in eb.sections if x.Name == s.Name), None)
        secs[n] = {"a": sha(s.get_data()), "b": sha(t.get_data()) if t else None, "size": [s.SizeOfRawData, t.SizeOfRawData if t else None]}
        secs[n]["identical"] = secs[n]["a"] == secs[n]["b"]
    r["sections"] = secs
    r["debug"] = {"a": debug_info(ea), "b": debug_info(eb)}
    rg = diff_ranges(A, B)
    r["differing_ranges_count"] = len(rg)
    r["differing_bytes"] = sum(j - i for i, j in rg)
    by = {}
    for i, j in rg:
        k = section_of(ea, i); by[k] = by.get(k, 0) + (j - i)
    r["differing_bytes_by_section"] = by
    r["first_ranges"] = [{"offset": i, "len": j - i, "section": section_of(ea, i),
                          "a_context": printable(A[max(0, i - 48):j + 48]), "b_context": printable(B[max(0, i - 48):j + 48])} for i, j in rg[:25]]
    return r


def main():
    da, db, out = sys.argv[1], sys.argv[2], sys.argv[3]
    res = {"binaries": {}, "texts": {}}
    for n in BINS:
        res["binaries"][n] = compare_bin(os.path.join(da, n), os.path.join(db, n))
    for n in TEXTS:
        A, B = open(os.path.join(da, n), "rb").read(), open(os.path.join(db, n), "rb").read()
        res["texts"][n] = {"sha256": sha(A), "identical": A == B}
    ca = json.load(open(os.path.join(da, "ort_build_config.json"), encoding="utf-8-sig"))
    cb = json.load(open(os.path.join(db, "ort_build_config.json"), encoding="utf-8-sig"))
    diff = sorted(k for k in set(ca) | set(cb) if ca.get(k) != cb.get(k))
    res["ort_build_config_differences"] = {k: [ca.get(k), cb.get(k)] for k in diff}
    res["ort_build_config_unexpected_differences"] = [k for k in diff if k not in EXPECTED_CONFIG_DIFF]
    pa = json.load(open(os.path.join(da, "plugin_build_config.json"))); pb = json.load(open(os.path.join(db, "plugin_build_config.json")))
    res["plugin_build_config_identical"] = pa == pb
    ok = all(v["bit_identical"] for v in res["binaries"].values())
    res["verdict"] = "REPRODUCED (byte-identical across two independent legs)" if ok else "NOT REPRODUCED (see per-binary diagnosis)"
    res["verdict_short"] = "PASS" if ok else "FAIL"
    json.dump(res, open(out, "w"), indent=1)
    for n, v in res["binaries"].items():
        print(f"{n}: a {v['a_sha256']} ({v['a_bytes']} B)  b {v['b_sha256']} ({v['b_bytes']} B)  identical={v['bit_identical']}")
        if not v["bit_identical"]:
            print("  differing bytes", v["differing_bytes"], "in", v["differing_ranges_count"], "ranges, by section", v["differing_bytes_by_section"])
    print("build config differences:", res["ort_build_config_differences"])
    print("VERDICT", res["verdict"])


if __name__ == "__main__":
    main()
