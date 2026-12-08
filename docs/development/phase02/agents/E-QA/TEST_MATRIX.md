# E-QA — Independent Phase 02 test matrix (draft, pre-G0)

Planned against frozen contracts; concrete test code is written only after G0-GO against the published contract SHA (E1). Evidence classes: **AUTO-W** Windows CI automated · **AUTO-L** host/Linux contract check (never a Windows GUI PASS) · **FIX** QA fixture · **NAT** real native window on CI VM · **HW** real hardware · **OWN** physical owner test · **PROV** live provider (out of scope → NOT RUN).

| ID | Area | Independent test (negative paths first) | Class | Primary owner |
|---|---|---|---|---|
| E-ABI-01 | TB-003 | Load test module with host_abi mismatch → INCOMPATIBLE, not loaded; size-prefix smaller/larger table; unknown cap id → NULL; opaque handle misuse; free via provider | AUTO-W | A |
| E-ABI-02 | TB-003 | Assert Director 1bb1044 / ASS fixture not present or labelled fixture-only | AUTO-W/static | A |
| E-JOB-01 | TB-004 | Complete, cooperative cancel, cancel before start, cancel after completion, NULL handle, double cancel | AUTO-W | A |
| E-JOB-02 | TB-004 | unload_check while busy → refuse; cancel-and-unload timeout keeps module loaded and handles valid; invalidation only after successful unload | AUTO-W | A |
| E-JOB-03 | TB-004 | Idle CPU over 30 s with no jobs ≈ 0; thread-affinity assertion fires off-thread; race stress (N threads submit/cancel) | AUTO-W | A |
| E-PKG-01 | TB-005 | Valid signed fixture installs; wrong trust class (data key signing native), wrong arch, ABI out of range rejected | AUTO-W+FIX | D |
| E-PKG-02 | TB-005 | Bad hash, bad signature, replayed older manifest, downgrade, zip-slip `../`, absolute path, symlink, duplicate entry, oversize → reject, nothing activated | AUTO-W+FIX | D |
| E-PKG-03 | TB-005/D02 | Dependency dedupe and exact pins; cancel mid-download → no partial activation; offline import and reuse; no network at startup; no prefetch | AUTO-W+FIX | D |
| E-PKG-04 | TB-005 | Production build trust store contains no test key; fixture key accepted only in test build | AUTO-W | D |
| E-REC-01 | TB-006 | Controlled disk-full (quota/sparse file) during DB write and package stage → typed NO_SPACE, DB consistent, temp cleaned | AUTO-W | A+C+D |
| E-REC-02 | TB-006 | Kill process mid-transaction / mid-activation → reopen consistent; migration crash-safe; app+data rollback | AUTO-W | A+C+D |
| E-REC-03 | TB-006 | Log rotation bounds | AUTO-W | A |
| E-RET-01 | TB-007 | ≥50 load/unload cycles: handles, threads, DLL count, WS/private; heap attribution if growth (+5.6 MB baseline) | AUTO-W | A |
| E-STO-01 | G12 local | WAL open/reopen, migration; workspace isolation and same-workspace cross-brand read/mutation denial | AUTO-W | C |
| E-STO-02 | G12 local | Atomic mutation+outbox; exact-revision ack; replay idempotent; conflict detection; relink by fingerprint; immutable pins | AUTO-W | C |
| E-STO-03 | Settings | Theme/locale settings persist across restart; corrupt/unknown values → safe defaults | AUTO-W | C+B |
| E-UI-01 | TB-001 | Real window; route registry == 46+11 IDs; every route reachable or truthful unavailable; Back/context | NAT | B |
| E-UI-02 | TB-001/G2 | Compare Overview, SET-01, component showcase vs approved PNGs at 1600×1000 and 1280×800, FA/EN × Dark/Light | NAT+OWN | B |
| E-UI-03 | TB-001 | Keyboard focus order, RTL/LTR mixed text, min size, DPI 100/150% (CI VM) | NAT | B |
| E-UI-04 | TB-002 | IME inline composition, UIA tree/roles/states, Narrator | OWN (NOT RUN until owner) | B |
| E-DIST-01 | D01/TB-008 | Core ZIP file closure, size (≤5 MB goal), installed (≤20 MB goal), SHA-256; no FFmpeg/ASR/models/Director/fixtures/PNGs/HTML | AUTO-W | A+D |
| E-DIST-02 | D03/D04 | Release metadata fixture: SemVer select, ignore draft/prerelease, rate-limit/unreachable, staged update, active-job deferral, failed health → rollback, old data intact | AUTO-W+FIX | D+A |
| E-SEC-01 | Scope | No provider calls (network denied in test), no secrets in tree/artifact (secret scan), licences/notices for shipped deps | AUTO-W/static | A |
| E-SCOPE-01 | Scope | Frozen-doc hash check (tools/g0_baseline_check.py) on every candidate | AUTO-L | A |
| E-REL-01 | TB-008 | Supported OS / signing plan documented; Authenticode, SmartScreen, OS minimum = BLOCKED/NOT RUN (not provable on CI VM) | static | A+D |

Out of scope (NOT RUN, not waived): G01/G02–06/G08–10/G11/G12-network/G13, real signing, live providers, TB-009+.
