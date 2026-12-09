# Combined C+D implementation acceptance against CR-003 r2 (E-QA, 2026-12-09)

**Verdict: COMBINED C+D GO** on the exact candidate `b24e0bcbc692613021be6c978582c496c4dd45a0`
(branch `review/e-qa-cr003-combined-final`, REVIEW-ONLY, not for merge). This replaces the combined real-registry NO-GO
recorded in `STORAGE_PACKAGES_REVIEW.md`. Accepted Core, architecture and contract reviews were not reopened.

## 1. What was reviewed
| Item | SHA | Note |
|---|---|---|
| Accepted integration | `870f086f012b99eb91ea14bae1f0c9896cd197df` | contract v1.3.0 frozen (CR-003 r2) |
| Storage PR #15 head / tested source | `5d93f14045a11e355e81e3b926337ced0fa14a85` / `707ef64d5e7eb12377a618a9c4db72d1fd624b79` | head differs from the tested source only in C's HANDOFF.md (src/include/tests/cmake/.github identical) |
| Packages PR #16 head / tested source | `226e3fb9bc9fbaaa5dd05d757e84c5faa90249f6` / `c255576db3780f88118f5337eb3c5fc05fb87200` | head differs only in D's HANDOFF.md and packaging/manifests docs (executable paths identical) |
| D combined candidate | `089416aaebbef534f16beebae8ca492de4f4016a`, tree `83d68e0f4fb8c4c1822c0e9db43435459198ac24` | E re-derived: `git merge-tree c255576 707ef64` = `83d68e0` (clean, reproducible) |
| E candidate | `b24e0bcbc692613021be6c978582c496c4dd45a0` | = tree `83d68e0` with only `tests/acceptance/qa_registry_real.c` from `phase02/qa@019a1ab`; no production byte differs from `089416a` |
| QA checkpoints | `d40274a`, `019a1ab` on `phase02/qa` | `[skip ci]` (unverified when pushed; verified by the run below) |

## 2. Final Windows heavy matrix (authoritative)
Run **48174241266** (workflow_dispatch, heavy=true) on `b24e0bc`: **success**.
| Job | Result |
|---|---|
| release 147859919731 | 71/71 CTest; heavy soak PASS (300 cycles, threads/handles/modules flat 6/58/9); DLL gate PASS with `winhttp_import=present (accepted CR-002 D-01 backend)` |
| debug-asserts 147859919164 (asserts=on, fault_injection=on) | 71/71; heavy soak PASS (300); DLL gate PASS, `winhttp_import=present` |
| stubs 147859919559 | 40/40; `registry backend = interim-json`; qa_registry_real BLOCKED by config (expected); winhttp absent (stub build, expected) |

Configuration evidence (release and debug-asserts): `bb_storage: real SQLite WAL store (bbf_sqlite3), contract v1.3.0 (storage ext + bbf_pkgreg + installed-version membership)`; `D-PACKAGES: registry backend = pkgreg (packages.db via bbf_pkgreg, v1.3.0 membership)`; list_json `registry_backend:"pkgreg"` (RR-00).

Suites (release / debug-asserts, all 0 failures): C — storage_core 115, migrate 92, outbox 130, assets_pins 62, settings 86/89 (`settings_live_writer_race=checked` both), faults 51, ext 68, pkgreg 188/192, membership 185 (`registry_downgrade_s19=checked`), winpaths 51/62, measure 15. D (REAL pkgreg backend) — pkg_cr003 63 (+ fixture variant 72), lifecycle 127/129, recovery 34, update 78, fuzz 457/455, net 16, schema 72, trust 33, production 13, reg_pkgreg 67, every `_pkgreg_fx` variant PASS, test_pkg_f04_artifacts PASS. E — **registry_real 41/0/0/0 PASS**, packages 33, packages_signed 19, pkg_isolation PASS (artifact isolation), storage 34, settings 13, storage_mp 7, cr002 126, cr003 17, abi 49, crypto 26, net_policy 69, platform 30, host 28, dll 14/15, app 8. qa_ui BLOCKED (B, unchanged). Previously accepted regressions intact (cr002/cr003/abi/reader_share_delete/WF-11/SRC-36).

Superseded: run 48173168529 on `c3ec1ce` (compile error in E's new RR-19 message: `%zu` under MinGW `-Werror=format`; QA-side, fixed in `019a1ab`; no production finding). Not evidence.

## 3. qa_registry_real for v1.3.0 (item 1)
- **RR-01c/RR-02 independently reproduced** on the unmodified suite (local Linux on `089416a`: 22 PASS / 2 FAIL / 1 OPEN, same as D's report): the legacy store entry `bb.old/2.0.0` had manifest `"{}"`; under CR3-02 adoption classifies it DEFINITIVELY INVALID (broken), so "active 2.0.0" could not hold, and RR-02 cascaded from it. Fixture defect, not a product defect.
- Fixed by building a **valid fixture-signed** `bb.old@2.0.0` through D's own `bbf_pkg_import` in a scratch root and placing its store entry as the legacy installation (RR-01-FX). **Negative control kept**: `bb.bad@1.0.0` with manifest `"{}"` listed installed in the legacy registry must be broken, never pending, never active, not a member (RR-01e, RR-01f).
- **CR-C-06** now uses `bbf_pin_add_verified`: removed version refused `BBF_E_STATE`, out id cleared, no unreleased pin. The legacy `bbf_pin_add` returns `BBF_OK` (documented v1.2.0 compatibility, printed as an observation) and public reconciliation reports that pin `not_installed` and leaves it unreleased (RR-09, RR-09b).
- Internal calls replaced by public v1.3.0 interfaces: `bbf_pkg_bind_storage` (incl. identical rebind OK, different roots `BBF_E_STATE`), `bbf_pkg_reconcile_pins`, `bbf_pkg_registry_restore`, `bbf_pkgreg_backup`. Remaining D-internal calls are test-only fault hooks with no public equivalent (`bbf_pkg__test_after_fence`, `bbf_pkg__test_fail_delete`).
- No assertion weakened: RR-01c's old "active immediately" requirement moved to RR-01f after trust becomes available (the contract-mandated F-39 behaviour); membership checks were added to RR-02, RR-03; RR-17b's old "post-restore verification done" moved to RR-17f.

## 4. F-38 / F-39 (item 2)
- **F-38 closed (implementation, Windows):** `test_pkg_lifecycle.c` and `test_pkg_recovery.c` are byte-identical to the versions that failed on real storage (`be6845d` → `c255576`: 0 CHECK lines removed); `test_upd_update.c` has 0 CHECK removed, 6 added. On the REAL pkgreg backend they now pass 127/129, 34, 78 (previously 125/2, 30/4, 63/11 = the 17 failures). Fixed in production code.
- **F-39 closed (implementation on real storage, fixture signing):** at legacy adoption (RR-01d/f) and after a packages.db restore (RR-17c..g), an intact version with no trust key is INDETERMINATE: not active, `verification_pending`, never broken, files byte-identical, membership set INVALID; `bbf_pkg_trust_add` completes verification (active, member, set VALID, marker removed, "post-restore verification done"). Tampered and missing versions are broken without trust (RR-17b).
- **verification_pending is not a stale pin:** reconciliation reports an existing verified pin with reason `verification_pending` (never `not_installed`/`broken`) and releases nothing (RR-17d); new verified pins and unscoped `bbf_pkg_pin` are refused while pending (RR-17e) and succeed after verification (RR-17g); the pin is `ok` afterwards (RR-17f).

## 5. S1–S19 and D11-1..9 (item 3)
| Scenario | Implementation evidence (Windows 48174241266) |
|---|---|
| S1/S5 removed before call, S2 never installed, S6 reinstall, S8 restore INVALID, S16 unbound | C MB-10 (185/0); D test_pkg_cr003 real; E CR-C-06, RR-17e |
| S3/S7/S12 V1–V2 interleavings, S9 restore during call | C MB-11 (storage-side injection) |
| S4 counted → BUSY, S15 R2e re-add, S11 concurrent | C MB-02/MB-13 (two processes); D real; E RR-06, RR-14, RR-15 |
| S13 crash after V1 | C MB-12 |
| S14 commit crash all-or-nothing | C MB-06 |
| S17 legacy import INVALID until adoption | C MB-05; E RR-01c..f |
| S18 workspace restore → restored, counted | C MB-14; E RR-16, RR-16b |
| S19 downgrade / foreign writer, schema increment | C MB-15 `registry_downgrade_s19=checked` (schema-2 writer, pre-migration backup `packages.db.pre-migration-s2-*`, re-migration INVALID, pin refused); E RR-19 (newer schema: storage `BBF_E_INCOMPATIBLE`, D open refused, no JSON fallback, verified pin `BBF_E_UNAVAILABLE`, file byte-identical, registry.json untouched) |
| Schema-aware rollback (CR3-01) | D test_upd_update (78/0): pre-update packages.db backup on every apply, packages.db step first, quarantined until `bbf_update_resume_restore`; test_pkg_cr003 resume_restore rules; code reviewed (bbf_update.c plan_add_db / run_restore_plan) |
| Membership consistency | `member()` fresh reads asserted throughout RR-01..RR-19; C invariant (no fenced member) |
| D11-1..9 | E RR-05..RR-17 on real storage (RR-07 inaccessible workspace fail-closed, RR-10..13 partial delete/fence/recovery, RR-12/17a exclusive restore) |

**Unscoped `bbf_pkg_pin` exception (review + test):** the check reads the in-memory document of revision N, fences, and a FRESH `bbf_pkgreg_installed`; the pin is committed with `bbf_pkgreg_commit_ex` CAS on `expected_rev = pm->rev` (the revision of the document the check used). Every fence, membership change (add/remove/reset/mark_valid) and document change goes through `commit_ex`, which always advances the revision, so any interleaved removal or membership invalidation fails the pin with `BBF_E_CONFLICT`; restore and migration need the exclusive lock. Removal reads the document's registry-local pins under its own CAS. Tested: pin from a stale handle between R1 and R2 refused `BBF_E_STATE` and removal completes with no pin left (RR-18a); a committed pin makes removal from a fresh handle `BBF_E_BUSY` (RR-18b; the handle opened before the pin got `BBF_E_CONFLICT`); a pin after another handle's removal refused (RR-18c); pin refused while the set is INVALID (RR-17e). **No race found.**

## 6. Non-blocking findings (recorded, not reopening scope)
- **N-1 (P3, D):** `plan_rollback_of` takes `from_registry_format` from the backups entry and falls back to the current format when the field is absent; a backups entry written by pre-CR-003 D code would then not plan the packages.db restore. Fail-closed (the older build gets `BBF_E_INCOMPATIBLE` and stays quarantined), and no pre-CR-003 D build was ever integrated or shipped, so no exposure today. Suggest treating an absent field with `packages_db_schema` < current as `required`.
- **N-2 (P3, D):** the post-restore summary line counts differently from the per-version lines (e.g. "5 version(s), 0 verified, 1 broken, 2 pending" while two versions were reported broken: missing-on-disk is not counted as broken). Diagnostic text only.
- **N-3 (P3, B/D note):** `bbf_pkg_reconcile_pins` lists `verification_pending` entries inside `"stale"` (contract-conformant); B must offer release only for the other reasons.
- **N-4 (info, C):** `settings_live_writer_race=checked` now passes on the integrated tree (both configs), so C's bounded retry may be retired at C's discretion.
- Local Linux (non-authoritative, zig toolchain): `test_storage_ext` cross-process lock case flaked once under `ctest -j4` and passed when rerun alone; `test_file` hard-link case is the known sandbox artifact. Both pass on Windows.

## 7. NOT RUN / classification
- Implementation evidence: everything in §2–§5 above (real SQLite storage + real D package manager, Windows CI).
- Fixture evidence: all signing uses `test-*` fixture keys from the test-trust library; production trust roots are empty (DEC-009). `_pkgreg_fx` suites are fixture registries.
- NOT RUN: live TLS/revocation (F-30), cloud placeholders, PW-03, TD-F32 junction race, launcher restart, release-config disk-full / fault injection (compiled out in release), F-37 fallback on non-NTFS/older Windows, a real older shipped build performing a downgrade (S19 covered by C's schema-2 writer emulation and E's newer-schema refusal), signed distribution / Authenticode / elevated install.
- Preserved: **TD-F32 / F-33 remains a mandatory pre-release gate**; all release/manual acceptance items stay open; F-36 P3 residual accepted for Phase 02; DEC-007/008/009 open.

## 8. Blockers
None.
