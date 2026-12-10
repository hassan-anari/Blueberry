#!/usr/bin/env python3
"""PH06-J-MODEL01: CPU identity -> CPU family key for the F2 'one recorded run per candidate per CPU family' rule.
  cpu_family.py OUT.json            (Windows: Win32_Processor via PowerShell/CIM; elsewhere /proc/cpuinfo)
Family = microarchitecture for known GitHub-hosted runner CPUs (table below, from the vendors' model numbering); any
unknown model is its own family keyed by the normalised model string (never merged with a known family by guess).
ISA flags relevant to INT8 kernels are recorded (py-cpuinfo when installed)."""
import json, platform, re, subprocess, sys

KNOWN = [  # (regex on the model name, family key)
    (r"EPYC 7[0-9]{2}3\b", "amd-zen3-milan"), (r"EPYC 7763", "amd-zen3-milan"),
    (r"EPYC 9V[0-9]4\b", "amd-zen4-genoa"), (r"EPYC 9[0-9]{2}4\b", "amd-zen4-genoa"),
    (r"EPYC 9V[0-9]5\b", "amd-zen5-turin"), (r"EPYC 9[0-9]{2}5\b", "amd-zen5-turin"),
    (r"Xeon.*8272CL", "intel-cascade-lake"), (r"Xeon.*8171M", "intel-skylake-sp"),
    (r"Xeon.*8370C", "intel-ice-lake-sp"), (r"Xeon.*8473C", "intel-sapphire-rapids"),
    (r"Xeon.*8573C", "intel-emerald-rapids"), (r"Neoverse-N2|Cobalt", "arm-neoverse-n2"), (r"Neoverse-V2", "arm-neoverse-v2"),
]

def main():
    info = {"platform": platform.platform(), "machine": platform.machine()}
    if sys.platform == "win32":
        ps = "Get-CimInstance Win32_Processor | Select-Object Name,Manufacturer,NumberOfCores,NumberOfLogicalProcessors,MaxClockSpeed,ProcessorId | ConvertTo-Json"
        j = json.loads(subprocess.check_output(["powershell", "-NoProfile", "-Command", ps]).decode("utf-8", "replace"))
        j = j[0] if isinstance(j, list) else j
        info.update({k: j.get(k) for k in ("Name", "Manufacturer", "NumberOfCores", "NumberOfLogicalProcessors", "MaxClockSpeed", "ProcessorId")})
        name = (j.get("Name") or "").strip()
    else:
        txt = open("/proc/cpuinfo", encoding="utf-8", errors="replace").read()
        m = re.search(r"model name\s*:\s*(.+)", txt)
        name = m.group(1).strip() if m else platform.processor()
        info["Name"] = name
    try:
        import cpuinfo
        ci = cpuinfo.get_cpu_info()
        info["brand_raw"] = ci.get("brand_raw"); info["family"] = ci.get("family"); info["model"] = ci.get("model")
        info["isa_flags_int8"] = sorted(f for f in ci.get("flags", []) if f in ("avx2", "avx512f", "avx512bw", "avx512vl", "avx512_vnni", "avx512vnni", "avxvnni", "avx_vnni", "amx_int8", "amx_tile", "fma", "f16c", "sse4_2", "asimddp", "i8mm", "sve", "sve2"))
    except Exception as ex:
        info["cpuinfo_error"] = repr(ex)
    fam = None
    for rx, key in KNOWN:
        if re.search(rx, name): fam = key; break
    info["family_key"] = fam or ("model:" + re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-"))
    info["family_source"] = "known-table" if fam else "unknown-model-string"
    json.dump(info, open(sys.argv[1], "w", encoding="utf-8"), indent=1)
    print(json.dumps(info, indent=1))

if __name__ == "__main__":
    main()
