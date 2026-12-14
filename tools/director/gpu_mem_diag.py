#!/usr/bin/env python3
"""PH05-M-GPU01 F4 diagnosis (attribution only; NEVER a verdict). Applies the frozen rule's arithmetic
(gpu_mem_rule.analyse, unchanged) to diagnostic series and, for switch_phases, splits each iteration into
  frames    after runtime acquisition + precheck + create + 4 GPU frames (lease held, backend mapped)
  released  after the CPU request closed the backend and released the runtime lease (not yet unmapped)
  cycle     after the main-thread reaper unmapped the runtime (bbf_host_refresh) and the threads joined
and reports, per phase, the private-bytes level of the first and last 25-iteration window (after warm-up) and the mean
per-iteration step between phases. usage: gpu_mem_diag.py <dir with */mem_*.csv>"""
import csv, glob, os, statistics, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gpu_mem_rule as R  # noqa: E402


def phases(path):
    rows = [r for r in csv.DictReader(open(path, encoding="utf-8")) if r["phase"] in ("frames", "released", "cycle")]
    by = {}
    for r in rows:
        by.setdefault(int(r["i"]), {})[r["phase"]] = float(r["private_mb"])
    its = [by[i] for i in sorted(by) if len(by[i]) == 3][R.WARM:]
    if len(its) < 2 * R.W:
        return None
    first, last = its[:R.W], its[-R.W:]
    out = {}
    for ph in ("frames", "released", "cycle"):
        out[ph] = (round(statistics.mean(x[ph] for x in first), 2), round(statistics.mean(x[ph] for x in last), 2))
    out["step_frames_to_released"] = round(statistics.mean(x["released"] - x["frames"] for x in its), 3)
    out["step_released_to_unmapped"] = round(statistics.mean(x["cycle"] - x["released"] for x in its), 3)
    prev = [its[k - 1]["cycle"] for k in range(1, len(its))]
    out["step_unmapped_to_next_frames"] = round(statistics.mean(its[k]["frames"] - prev[k - 1] for k in range(1, len(its))), 3)
    return out


def main():
    root = sys.argv[1]
    for p in sorted(glob.glob(os.path.join(root, "**", "mem_*.csv"), recursive=True)):
        a = R.analyse(p)
        print(f"== {a['experiment']} (diagnostic) iterations {a['iterations']} median {a.get('ms_median')} ms")
        for k in ("private", "working_set", "private_first150", "working_set_first150"):
            e = a.get(k)
            if e:
                print(f"   {k:22s} floor {e['mins'][0]}->{e['mins'][-1]} (+{e['growth_min_mb']}, {e['slope_min_mb_per_100']}/100)  "
                      f"plateau {e['maxs'][0]}->{e['maxs'][-1]} (+{e['growth_max_mb']}, {e['slope_max_mb_per_100']}/100)  continued_growth={e['continued_growth']}")
        print(f"   settled {a.get('settled_private_mb')} limit {a.get('settled_limit_mb')} ok={a.get('settled_ok')} os {a.get('os_delta')} after_close {a.get('after_close')}")
        print(f"   rule arithmetic (diagnostic series, not a verdict): pass={a.get('pass')}")
        ph = phases(p)
        if ph:
            print(f"   phases (first window -> last window, MB): frames {ph['frames']} released {ph['released']} unmapped {ph['cycle']}")
            print(f"   mean step: frames->released {ph['step_frames_to_released']}  released->unmapped {ph['step_released_to_unmapped']}  unmapped->next frames {ph['step_unmapped_to_next_frames']}")


if __name__ == "__main__":
    main()
