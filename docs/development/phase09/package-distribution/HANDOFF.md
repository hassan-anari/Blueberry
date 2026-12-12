# PH09-PKG-I01 — Package preservation and distribution readiness: HANDOFF

**Status: READY-FOR-PACKAGE-DISTRIBUTION-DECISIONS.** Documentation, a machine-readable inventory and a read-only
verifier. No engine rebuild, package reissue or renewal, production signing, publication, artifact transfer,
activation, deployment, merge or baseline promotion. Independent of PR #124.

## Identity
- Branch `phase09/package-distribution-readiness` from `phase03/integration` @ `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (remote baseline verified unchanged 2026-12-12).
- Draft PR #130 → `phase03/integration`. Checkpoints: `b7890812` (plan), `a1aeae02` (inventory + verifier + evidence), final records commit (see PR description for its SHA).
- Paths added (all new, PH09-owned): `docs/development/phase09/package-distribution/**`, `packaging/distribution/**`, `tools/release/verify_package_inventory.py`. No existing file changed.

## What was verified (2026-12-12, GitHub REST API)
- 15 artifacts queried by id and the artifact lists of 6 runs read (all `expired: false`); 13 distinct artifacts downloaded and their outer digests matched the API digests; nested package archives, manifests, signatures and entry DLLs re-hashed: 0 mismatches.
- Producing source SHAs exist (`GET /commits`); evidence tags `evidence/bb.subtitle-1.1.0-accepted-identity` → `f7f29b0f`, `evidence/ph06-gh-int01-ci-harness` → `9d18682f`.
- Actions cache list (71 entries): `ort-static-1.32.0-mt-v1` absent.
- Upstream pins reachable (HTTP 200): FFmpeg `b591b1fc`, FriBidi `68162bab`, tinyasr `70dc7786`, ONNX Runtime `fab30a46`, HF Shenava v1.5/v1.6, ShenavaSanj `c1f2c771`.
- PE import tables of the preserved DLLs (bb_asr.dll: MSVC 14.52, no UCRT import → static MSVC CRT).

## Commands
    python3 tools/release/verify_package_inventory.py --self-test                      # PASS
    python3 tools/release/verify_package_inventory.py --cache-dir <dir-of-<id>.zip>     # RESULT: OK, 19 entries, 0 failures
    GH_TOKEN=... python3 tools/release/verify_package_inventory.py --download --cache-dir art --only bb.director --only bb.director.gpu.r3d   # RESULT: OK

## CI
NOT RUN by design: no build input, workflow or engine path changed; commits are `[skip ci]`. The verifier is not wired
into a workflow (T-4 is an owner option).

## Pending (owner) — see OWNER_DECISIONS.md
D-GPU and D-EV by 2026-12-26; D-ARC before 2027-02-24; D-DIR by 2027-02-25; D-FP32, D-SRC, D-ASR-GPL, D-CRT,
D-FRIBIDI, D-LIC, D-WEIGHTS, D-PAT, D-SIGN before any distribution.

## Next action
Owner review of PR #130 and the decisions above. If D-GPU is approved, the Director workflow owner implements T-1 before 2026-12-26.
