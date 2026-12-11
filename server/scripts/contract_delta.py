"""Contract baseline guard (server-ci). contracts/v1 must equal the accepted Phase 02.5 baseline except for the
owner-approved additive P-1/P-2 delta (2026-12-09) plus the owner-approved OD-3 text clarification of SPEC.md §4.3
(opaque idempotency keys, P03-D-16, 2026-12-09) plus the owner-approved O-OD2 F-1 amendment of
state-machines.v1.json outbox_op and its state fixtures (pending|blocked -> failed on obsoleted_by_resolution,
P03-D-15, applied by PH03-INT02 R3), which is pinned file-by-file by SHA-256 in
docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256. Any other change, or any later edit of a
pinned file, fails the job.

  python server/scripts/contract_delta.py <baseline-sha>            # check
  python server/scripts/contract_delta.py <baseline-sha> --write    # re-pin (only with owner approval)"""
import hashlib
import pathlib
import subprocess
import sys

# BB-PRODUCT-ADMISSION02/03 (Draft PR #115): the pin file above also lists, by exact SHA-256, the native 1.6.0 delta
# (owner-approved on Issue #79, comment 7616874958, item 1) and the shared transcript contract files (direction approved,
# item 3; formal admission conditional on the independent review of the B-1 closure); see
# docs/development/phase03/contracts/native-1.6.0/CONTRACT_DELTA_1_6_0.md section 10. This comment sits apart from the
# Agent 1.1.0 change of this script (PR #116: CANDIDATE_PIN) so that both merge without a conflict here; the coordinated
# order is docs/development/phase03/contracts/native-1.6.0/AGENT_PIN_TRANSITION.md.

ROOT = pathlib.Path(__file__).resolve().parents[2]
PIN = ROOT / "docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256"


def main():
    base = sys.argv[1]
    changed = subprocess.run(["git", "-C", str(ROOT), "diff", "--name-only", base, "--", "contracts/"], check=True,
                             capture_output=True, text=True).stdout.split()
    actual = {p: (hashlib.sha256((ROOT / p).read_bytes()).hexdigest() if (ROOT / p).exists() else "deleted") for p in changed}
    if "--write" in sys.argv:
        PIN.write_text("".join(f"{h}  {p}\n" for p, h in sorted(actual.items())))
        print(f"pinned {len(actual)} files")
        return
    pinned = {}
    for line in PIN.read_text().splitlines():
        h, p = line.split("  ", 1)
        pinned[p] = h
    bad = [f"unapproved contract change: {p}" for p in sorted(set(actual) - set(pinned))]
    bad += [f"approved file differs from its pinned digest: {p}" for p in sorted(set(actual) & set(pinned)) if actual[p] != pinned[p]]
    bad += [f"pinned delta file no longer changed: {p}" for p in sorted(set(pinned) - set(actual))]
    for p in sorted(actual):
        print(f"{'OK ' if pinned.get(p) == actual[p] else 'BAD'} {actual[p]}  {p}")
    if bad:
        print("\n".join(bad), file=sys.stderr)
        sys.exit(1)
    print(f"contracts/v1 = baseline {base[:12]} + approved P-1/P-2 delta ({len(actual)} files)")


if __name__ == "__main__":
    main()
