# PH05-M-QA01 — Independent Director acceptance — HANDOFF

Status: IN PROGRESS (checkpoint 0 — branch + Draft PR).

Reviewed: PR #49 HEAD b7eb6369248e67eb1f9ae0d2e7c94491a2b5a5dd; tested executable 839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2; run 48343456856; contract runs 48343457161, 48343480324.

Verified: git diff 839bfb6..b7eb636 touches only docs/development/phase05/agents/M-DIRECTOR/{HANDOFF,TEST_EVIDENCE}.md.

## Checkpoint 1 (QA tooling, unverified on Windows yet)
- Local verification (sandbox, byte-level only): all 6 reviewed artifact zips match their GitHub digests; 4 canonical archive
  hashes match the authoritative list; manifests' signatures verify with the test key; qa_pkg_static 7 PASS / 1 FAIL
  (K06: asset-pack manifests carry `pack_identity_sha256`, not allowed by package-manifest schema 1).
- Static review notes (to verify natively): active_work() counts only running calls (contract: also retained buffers);
  real bbf_pkg layout is <root>/store/<id>/<version>/payload and the Core passes package_dir = payload dir, while the engine
  indexes package_dir/../.. (IR-05); GPU package entry has no bbf_module_entry; deadline_ms not polled inside the rasteriser.
- Files: host/qa_dir_host.c (MSVC), gpu/qa_dir_gpu.c (+CMakeLists), pm/qa_dir_pm.c (+inject), tools/*.py, fetch_artifacts.ps1;
  workflow .github/workflows/qa-phase05-director.yml (jobs qa, validate, gpu, pm).
