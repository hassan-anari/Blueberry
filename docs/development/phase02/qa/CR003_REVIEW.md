# E-QA independent review — PH02-CR-003 (contract v1.3.0) and Core fixes F-34..F-37, REQ D-11

| Field | Value |
|---|---|
| Reviewer | E-QA (independent) |
| Date | 2026-12-09 |
| Production candidate | Draft PR #26 `phase02/core-final`, head `5304c82e6d4a0f987179a723d549bd7bced0084d` (docs-only over the tested executable source `e8a58a4f5db57f64e88eae136fe70cff185d53a7`; `src include tests cmake CMakeLists.txt .github` identical) |
| Base | accepted integration `2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091` (contract v1.2.0, CR-002-GO) |
| A evidence | heavy run 48152665343 on `e8a58a4` — release, debug-asserts, stubs: success |
| E review candidate | **R13b `3225f7d461be5d8100a70f22a23566b1a1b855de`** = tree of `5304c82` + `tests/acceptance` from `phase02/qa@690f8f9015e41d40fc68134e7fec9d909ce1099b`; equal to `5304c82` outside `tests/acceptance` (verified). Superseded: R13 `e5e8cf0` (QA holder mistake in RS-06, see §7) |
| E evidence | heavy run **48156013623** (success) on R13b (dispatched from `phase02/core-final`'s workflow, `ref=<R13b>`, `heavy=true`) |
| Earlier record preserved | `STORAGE_PACKAGES_REVIEW.md` (Storage GO-with-conditions, Packages CONDITIONAL GO interim-json only, **combined real registry NO-GO**) is unchanged and still in force |

## 0. Verdict

**CR-003: NO-GO as written (r2 required — header/contract text only).**

- The Core behaviour corrections are **accepted**: F-34 FIXED, F-35 FIXED, F-37 FIXED (Windows, handle-based POSIX rename), REQ D-11 workflow change exact and gate not weakened, F-36 correction accepted with its residual **acceptable for Phase 02** (P3, recorded).
- v1.3.0 is **additive** (ABI/struct sizes, prototypes, status values unchanged).
- The CR-C-06 membership design is the right design and closes the reproduced residual and every fixed interleaving **on paper**, but two contract gaps must be closed in the text before C and D implement against it:
  - **CR3-01 (P1)** — a build older than v1.3.0 (D-08 last-known-good rollback, or a manual downgrade) can still operate on a `packages.db` that carries membership unless the contract requires the membership to arrive as a `packages.db` schema increment that pre-v1.3.0 storage refuses. Without it, a version removed by the older build stays a member and a **verified pin succeeds for a version that is not installed**. This is the one scenario found in which the CR-C-06 guarantee fails.
  - **CR3-02 (P2)** — the `bbf_pkg_registry_restore` / post-restore verification text prescribes the F-39 defect: "re-verifies every installed version … under the current trust store; missing, partial or failing versions become not installed (membership removed)"; only I/O/BUSY count as "cannot complete". Trust that is not ready (no key yet for the signer, test-trust library loaded after open, key validity window) would permanently mark healthy versions not installed.
- These are text corrections in A-owned headers/CR document; no production code needs to change for them. A narrowly-scoped r2 limited to §2 items below can be re-reviewed quickly (text diff + header compile; the Core fixes need no re-run unless code changes).

Contract-only interfaces are **not** an implemented Storage or Packages guarantee. Implementation acceptance follows C and D adoption (S1–S18, D11-1..9 on real storage).

## 1. Evidence separation

| Item | State | Evidence |
|---|---|---|
| Membership, `bbf_pkgreg_commit_ex`, `bbf_pkgreg_installed`, `bbf_pkgreg_membership_json` | **CONTRACT-ONLY** | header review; AB-03 (struct versioned); no implementation in any tree |
| `bbf_pin_add_verified`, pin-list keys | **CONTRACT-ONLY** | header review |
| `bbf_pkg_bind_storage`, `bbf_pkg_reconcile_pins`, `bbf_pkg_registry_restore`, `bbf_update_resume_restore` | **CONTRACT-ONLY** | header review |
| Composition plan (CR-003 §6) | **PLAN ONLY** (not wired; `bbf_app.c` unchanged) | document review |
| v1.3.0 additive | **PASS** (Windows CI) | qa_cr003 AB-01..03; qa_abi 49/0; A `test_abi_layout` |
| F-34 | **IMPLEMENTED + PASS** | qa_cr003 TS-01..03 (crash-left temporary named exactly as documented, pid = dead writer's); A `atomic_temp_scheme=checked` |
| F-35 | **IMPLEMENTED + PASS** | qa_cr003 NP-01 (13 kinds × resume 0/1 = 26 refusals, partial byte-identical), NP-02 control; negative control on the `2baa1ed` platform: partial changed in 8 kinds (local) |
| F-36 | **IMPLEMENTED (static) + residual** | qa_cr003 SRC-36 (4/4 WinHTTP results gated, 0 unchecked; `2baa1ed`: 4 unchecked); runtime cases unchanged (`revoke_in_flight`, qa_cr002 NA-11..16) |
| F-37 | **IMPLEMENTED + PASS (Windows)** | qa_cr003 RS-01..07; A `reader_share_delete=checked`; `atomic_hardlink_dst`, `sharing_violation`, qa_cr002 AW-01..03 unchanged |
| REQ D-11 | **IMPLEMENTED (workflow text) + PASS** | qa_cr003 WF-11; positive `winhttp_import=present` evidence **PENDING** the combined Packages build (core tree links no production network call: `absent`) |
| C's live-writer race with F-37 (`settings_live_writer_race`) | **NOT RUN** | needs C's storage in the tree (integrated C+core) |
| S1–S18, D11-1..9 against v1.3.0 | **NOT RUN / BLOCKED** | no C/D implementation of v1.3.0 |
| Combined real registry | **NO-GO (unchanged)** | `STORAGE_PACKAGES_REVIEW.md`, run 48151536628 |
| TD-F32 / F-33 | **OPEN — mandatory pre-release gate** | unchanged |

## 2. CR-C-06 contract review

### 2.1 What was verified (design holds)

| Property | Finding |
|---|---|
| Atomic consistency | `bbf_pkgreg_commit_ex`: CAS, document, journal put/retire, fence clear, membership reset/remove/add, fence set, mark_valid, invariant check — one SQLite transaction, all-or-nothing, durable at return. Sound (S14). |
| Membership/fence exclusion | invariant "no fenced member" checked on the resulting state; R1 removes membership in the fence_set commit; R2e clears the fence and re-adds; add of a fenced pair refused (D11-5 strengthened). Application order (fence clear before add, add before fence set) makes R2e expressible in one commit and makes "add + fence_set" of one pair fail the invariant. Sound. |
| INVALID after create / legacy import / `bbf_pkgreg_restore` / reset | stated; `bbf_pkgreg_installed` → `BBF_E_STATE`; `bbf_pin_add_verified` refuses all. Sound (S8, S17). **Gap: "downgrade/foreign writer" not covered → CR3-01.** |
| Fail-closed queries | `< 0` = not installed; stubs `NOT_IMPLEMENTED` = not installed; unbound → `UNAVAILABLE`; reconcile treats INVALID/unreadable as `not_installed`. Sound (S16). |
| Fresh pre/post reads | V0 new read txn; V2 new connection after V1 durable. Sound (D11-2). |
| Epochs | epoch = incarnation + last fence/membership event for **any** version. Conservative (spurious `registry_changed` under unrelated activity is possible — acceptable, fail closed; C should report it so D can retry). |
| Removal / retirement / reinstall interleavings | S1 (removed before V0), S3 (R1 before V2), S4 (R1 after V2's read → R2 counts the V1 pin → revert), S5 (R4 never re-adds), S6/S7 (reinstall only via membership add; mid-call → released). Ordering argument checked: V1 commit precedes V2 read precedes R1 commit precedes R2 read, so R2 observes the pin. Sound. |
| Registry incarnation | restore renews incarnation → `registry_changed` (S9); restored set INVALID (S8). Sound. |
| Crash / concurrency | S13 (`unverified`, counted, releasable, never implicitly verified), S11/S12. Sound. |
| Legacy API | `bbf_pin_add` unchanged; guarantees now explicit ("never proof of installation"). Compatible. Production consumers must move to the verified call (binding on D/B). |
| Pin-list keys | `state`, `fenced`, `released_reason`, `installed` documented; token sets for P3 and V3 listed; unknown keys ignored. Sound; see CR3-03. |
| Stale observations | no caller-supplied revision; proposal C rejection is correct. |

### 2.2 Scenario in which a verified pin could succeed for a version that is not installed

**CR3-01 (P1, contract gap; owners A text, C implementation, D updater).** Membership is only trustworthy if every writer of `packages.db` maintains it. A build older than v1.3.0 does not. Sequence: v1.3.0 build installs X@1 (member) → D-08 trial fails or the user starts the last-known-good build (pre-v1.3.0) → the older build removes X@1 with v1.2.0 `bbf_pkgreg_commit` (fence set/clear; membership untouched) → v1.3.0 build starts again → set VALID, X@1 a member, not fenced → `bbf_pin_add_verified` **succeeds for a removed version**. C's current `packages.db` open refuses a newer `user_version` with `BBF_E_INCOMPATIBLE` (`bb_stg_pkgreg.c` @ `d0d3ac6`), so the hole closes **if** membership is introduced as a schema increment — but the contract does not require it (a `CREATE TABLE IF NOT EXISTS` without a version bump would leave it open).

Required in r2 (text): (a) membership is introduced by a `packages.db` schema increment, and storage that does not implement membership must refuse to open it (state the existing "newer schema → INCOMPATIBLE" rule as normative for v1.3.0); (b) D's rollback/last-known-good path restores the pre-update `packages.db` backup (D11-7 plan) or otherwise leaves the older build without a registry — never a silent shared registry; (c) add the scenario as **S19** to the matrix (downgrade/foreign writer → refused or set INVALID).

Other scenarios checked and **not** found to break the guarantee: removal before/during/after the call; fence retirement; reinstall; restore before/during; legacy import; crash in V1..V4 or in `commit_ex`; concurrent pins and events; stale caller view; unbound/unreadable registry; workspace restore bringing back pins (they are `restored`, not verified).

Limit (documented, not a defect): membership is a registry fact, not a disk fact. Files deleted behind D's back keep the version a member until D's verification removes it.

### 2.3 Other CR-C-06 observations

- **CR3-03 (P3, text):** `installed:true` is historical ("never re-evaluated"). After a workspace restore a pin can list `state:"restored"` with `installed:true`. State normatively that `installed` is meaningful only with `state:"verified"`, and that reconciliation and UI must not read it as current.
- S1–S18 and D11-1..9 are preserved and complete except S19 (CR3-01). D11-8 text covers rollback below DEC-011 only; CR3-01 covers rollback inside DEC-011.

## 3. REQ D-09 / D-10 review

| Interface | Ownership / copying / lifetime | Locking | Fail-closed | Ordering | Result |
|---|---|---|---|---|---|
| `bbf_pkg_bind_storage` | roots deep-copied, freed at close | none, no I/O | unbound → every removal `UNAVAILABLE`, nothing deleted; reference-count error → R2e | after `bbf_pkg_open` and `bbf_pkgreg_bind_storage` | **sound**; resolves the F-38 removal refusals (all were `UNAVAILABLE` from the missing binding) once D binds in its suites and in the root |
| `bbf_store_package_referenced` set (D11-1) | stateless | shared locks, never waits | any unknown/locked/unreadable workspace → error | R2 | **sound** |
| `bbf_pkgreg_bind_storage` clarification | path copied; same path OK; other path `STATE`; no unbind | none | unbound pins `UNAVAILABLE` | before any pin | **sound** |
| `bbf_pkg_reconcile_pins` | input borrowed; report owned | read only | INVALID/unreadable → `not_installed`; pure classification, nothing released | after workspace restore/import | **sound** |
| `bbf_pkg_registry_restore` | cfg for the call | exclusive `packages.lock`, no wait | refuses with open journal/fences; marker before restore; restored set INVALID | pm closed | interface **sound**; **verification text defective → CR3-02** |
| post-restore verification inside `bbf_pkg_open` | — | `commit_ex` | never returns a handle over an unverified registry | first open after marker | **CR3-02** |
| `bbf_update_resume_restore` | cfg/hooks for the call | storage locks; `BUSY` with any pm/workspace handle open | plan stays pending; root must not open pm | very first service step | **sound**; plausibly resolves the F-38 updater restore/recovery failures (real storage's exclusive `packages.lock` refuses a restore while a pm is open; the fixture did not) — **cause still not established**, to be confirmed by D |

**CR3-02 (P2, contract text; owner A text, D implementation; resolves F-39 only once corrected).** Required in r2: verification outcomes are three-valued. *Definitive failure* (inventory hash mismatch, signature invalid under a loaded key, revoked key, missing/partial files) → not installed, membership removed. *Indeterminate* (no trust key configured for the signer, trust store not yet initialised, key outside its validity window, test-trust library not loaded) → the version is **neither** activated **nor** marked broken/not installed: the marker stays, the set stays INVALID (or the version is held "unverified" and not a member), and verification is retried once trust is configured (e.g. on the first package operation after the trust store is set, or on the next open). The pm may open in that state so that trust can be supplied (test library, later production roots) — never by treating indeterminate as success. The current wording ("under the current trust store … failing versions become not installed"; only I/O/BUSY are "cannot complete") must change.

**Composition plan (§6):** restore exclusivity (pm closed; close order UI views → update → host → pm), partial startup failure (later dependent steps skipped, no weaker fallback), missing handles (NULL shown as unavailable), trial confirmation only after steps 1–7 and the first idle frame, `health_failed` on any failure during a trial, host freed before pm because the gate borrows it, network revoked at shutdown — all **sound as a plan**. Note **CR3-04 (P3):** when step 1 fails ("registry quarantine"), step 2 still binds the registry for pins; state that no package pin is taken in that run (no pm means D's pins are absent anyway; make it normative for other holders). Wiring is NOT RUN (plan only).

## 4. Core fixes

| ID | Disposition | E evidence (R13b, Windows release / debug-asserts / stubs) |
|---|---|---|
| F-34 | **FIXED / ACCEPTED.** Header text matches the implementation (`<path>.<pid hex>-<n hex>.tmp`, exclusive creation, removal on every reported failure). Regression is non-vacuous. | TS-01 no temporary of any name after 25 writes; TS-02 a writer killed at `fs.atomic.before_rename` leaves exactly one temporary whose name parses to the documented scheme with the dead writer's pid; TS-03 parser rejects a non-scheme name |
| F-35 | **FIXED / ACCEPTED.** `validate_request` + URL policy before the partial is opened. | NP-01 26/26 refused with the partial byte-identical (CR/LF, LF, control, leading space, over-length, max_bytes 0, URL NULL, file://, ftp://, truncated request, foreign response abi, short response size, unauthorized), NP-02 valid control. Negative control (local, `2baa1ed` platform): partial changed in 8 kinds |
| F-36 | **CORRECTION ACCEPTED; residual ACCEPTABLE for Phase 02 (P3).** All four synchronous WinHTTP call sites discard the result when the window saw an abort. Residual: a closed handle value may be passed once; only a concurrent request in the same process given the same value could be affected, and the effect on that request is corrupted or failed I/O that its own bounds, exact-size/SHA-256 and signed-manifest checks reject (fail closed, not a bypass). Recommended (not a Phase 02 gate): before release either the async WinHTTP model (later CR) or serialisation of WinHTTP requests per process. | SRC-36 4 call sites gated, 0 unchecked; runtime abort cases unchanged |
| F-37 | **FIXED / ACCEPTED on Windows.** (1) reader shares delete; (2) `bbf_write_file_atomic` renames the temporary it created through its own handle with `FileRenameInfoEx` POSIX semantics, fallback to v1.2.0 `MoveFileExW` only when unsupported or for rooted forms. | RS-01 old reader sees only old bytes, whole; RS-02 new reader sees the complete replacement, no temporary; RS-03 holder without delete sharing → `BUSY`, destination unchanged, temporary removed; RS-04 hard-linked destination under a reader → name replaced, other link untouched; RS-05 directory destination refused, nothing left; RS-06 > MAX_PATH destination under a reader; RS-07 rooted `\\?\` form takes the fallback (`BUSY` under a reader, v1.2.0 behaviour) and stays whole with no temporary |

F-37 notes: `ERROR_ACCESS_DENIED` and sharing errors map to `BBF_E_BUSY`, so C's bounded retry still triggers for third-party holders. **C's bounded retry must stay** until E re-runs `settings_live_writer_race` on the integrated tree (NOT RUN here). POSIX path unchanged (`rename(2)`); local Linux arm64 run of qa_cr003: 16/0 (non-authoritative). Unsupported OS/filesystem fallback (FAT/exFAT/network shares, pre-1607) not physically exercised: **NOT RUN**; by inspection it returns to the accepted v1.2.0 path and the temporary is removed on failure.

## 5. REQ D-11

The only change to the gate is `|WINHTTP` appended to the alternation; the regex, case-insensitive whole-name match and `exit 1` are unchanged (WF-11 compares the exact text). A informational `winhttp_import=` line and launcher import listing are added (not gated). **Positive evidence pending:** the core tree links no production network call (`winhttp_import=absent`); the gate must be observed passing with `WINHTTP.dll` present on the combined Packages build.

## 6. Compatibility and regressions (R13b, run 48156013623)

All three Windows x64 configurations **success** (jobs: release 147795442438, debug-asserts 147795442017, stubs 147795441777); CTest 41/41, 41/41, 40/40 with E-BLOCKED suites listed as Skipped, never Passed; heavy suite `test_lifecycle_soak` PASS in release and debug-asserts; all A markers present (`atomic_temp_scheme`, `partial_preserved`, `reader_share_delete` checked); smoke `contract=1.3.0`; DLL gate PASS, `winhttp_import=absent`.

| Suite | release | debug-asserts | stubs |
|---|---|---|---|
| qa_cr003 (new) | 17/0 PASS | 17/0 PASS | 17/0 PASS |
| qa_cr002 | 126/0 | 126/0 | 126/0 |
| qa_abi | 49/0 | 49/0 | 49/0 |
| qa_net_policy | 69/0 | 69/0 | 69/0 |
| qa_crypto | 26/0 | 26/0 | 17/0 UNAVAILABLE-BY-CONFIG (exact NOT_IMPLEMENTED) |
| qa_platform / jobs / jobs_list / version / host / dll / app | 30 / 16 / 13 / 17 / 28 / 14 / 8, 0 fail | same (dll 15) | same |
| qa_storage, qa_settings, qa_storage_mp, qa_packages, qa_ui, qa_registry_real | BLOCKED (no C/D/B implementation in the core tree; by design) | same | same |

Strict compiler warnings (`-Werror`) unchanged; no assertion of any earlier suite changed. The combined-registry NO-GO evidence (run 48151536628, R12e) is not superseded: this candidate contains no C/D implementation.

## 7. QA-side corrections during this review

- R13 (`e5e8cf0`, run 48155281285): RS-06 failed in all three configs because E's reader thread opened the > MAX_PATH name with a plain Win32 path (product write returned `BBF_OK`). Fixed in the QA test only (open in `\\?\` form); no assertion weakened. Superseded by R13b.
- A run dispatched from `phase02/qa` (48155230483) was cancelled immediately: that branch's workflow still checks `contract=1.2.0`; candidate runs use PR #26's workflow (`phase02/core-final`) with `ref=<full SHA>`.

## 8. Dispositions

| Finding | Owner | Disposition |
|---|---|---|
| CR-C-06 | A (contract) → C/D implement | **Design accepted subject to CR3-01**; residual stays OPEN until C implements `bbf_pin_add_verified` and E runs S1–S19 on real storage |
| CR3-01 (P1, new) | A text; C schema; D rollback | **Required in CR-003 r2** (blocks CR-003-GO) |
| CR3-02 (P2, new) | A text; D implementation | **Required in CR-003 r2** (blocks CR-003-GO); then D fixes F-39 against it |
| CR3-03 (P3, new) | A text | in r2 (non-blocking alone) |
| CR3-04 (P3, new) | A text | in r2 (non-blocking alone) |
| F-34 / F-35 / F-37 | A | **CLOSED** (Windows); F-37 live-writer re-run pending integration |
| F-36 | A | **CLOSED with P3 residual accepted for Phase 02**; pre-release recommendation recorded |
| REQ D-09 | A | interface accepted; implementation D |
| REQ D-10 | A | interfaces accepted except the verification text (CR3-02) |
| REQ D-11 | A | **CLOSED (text)**; positive gate evidence pending combined build |
| F-38 (P1) | D | OPEN; contract now offers the binding (D-09) and pm-less resume (D-10); D must adapt and prove in the pkgreg configuration |
| F-39 (P2) | D (+A text CR3-02) | OPEN |
| Combined real registry | C, D, A | **NO-GO unchanged** |
| TD-F32 / F-33 | A | **OPEN — mandatory pre-release gate** |
| DEC-021 sync (Hugeicons) | A docs | reviewed as text only; no build effect at `2baa1ed`; not an E acceptance item |

## 9. Binding downstream obligations (after r2)

- **C:** CR-003 §7 C1–C6, plus: membership as a `packages.db` schema increment refused by older storage (CR3-01); S19; report `registry_changed` distinctly; keep the bounded atomic-write retry; keep legacy `bbf_pin_add` and its observation.
- **D:** CR-003 §7 D1–D5, plus: three-valued post-restore verification (CR3-02) so F-39 cannot recur; rollback/last-known-good restores the pre-update `packages.db` (CR3-01); bind storage in its suites and the root (F-38); prove `bbf_update_resume_restore` resolves the updater restore/recovery failures; switch every installed-package pin to `bbf_pin_add_verified`.
- **B:** treat NULL pm/update handles as unavailable; present reconcile stale pins and release only on the user's decision; never read `installed` as current (CR3-03).
- **A:** CR-003 r2 text (CR3-01..04); wire §6 only after C and D adopt and E GO.
- **E (future, not now):** r2 text review; S1–S19 + D11-1..9 on real C+D; `settings_live_writer_race` with F-37; DLL gate with `WINHTTP.dll` present; heavy soak on the combined tree.

## 10. NOT RUN / BLOCKED

Membership/verified-pin/D-09/D-10 behaviour (no implementation); composition wiring; `settings_live_writer_race` with F-37; F-37 fallback on non-NTFS / older Windows; positive WINHTTP gate; live network/TLS/revocation (F-30); cloud placeholders; PW-03 non-elevated; TD-F32 junction race; launcher restart; signed distribution; authoritative Linux (GCC) run.

---

## 12. r2 delta re-review (2026-12-09) — verdict **CR-003-GO on exact head `514ca1f47e8d30af2600cb31a5b8429d571bd1fa`**

Scope: only the r2 delta `5304c82..514ca1f` (one commit, `514ca1f`). Heavy CI, the accepted Core reviews (F-34..F-37, D-11) and the architecture audit were not repeated.

**Delta confined to text.** 7 files: `docs/.../A-CORE/HANDOFF.md`, `contracts/CR-003.md`, and comment-only edits in `bbf_contract.h`, `bbf_pkg.h`, `bbf_pkgreg.h`, `bbf_storage_ext.h`, `bbf_update.h`. For every changed header the non-comment token stream (comments stripped) is byte-identical between `5304c82` and `514ca1f`: no prototype, struct, macro, status value or `BBF_CONTRACT_VERSION` change, so the ABI is unchanged. `src`, `tests`, `cmake`, `CMakeLists.txt` and `.github` are identical to `5304c82` and to the tested source `e8a58a4`.

**Header compilation (E, local, independent).** All 19 public headers compile alone under C99 `-pedantic -Wall -Wextra -Werror` for aarch64-linux and x86_64-windows-gnu (38/38). All headers together compile under C++11 `-pedantic -Werror` on both targets. No CI run exists on `514ca1f` (text-only). The authoritative ABI and runtime evidence stays R13b `3225f7d` with E heavy run 48156013623 (success). Executable content is identical, so that evidence applies to `514ca1f` unchanged.

| Finding | Resolution checked in | Result |
|---|---|---|
| CR3-01 (P1) | `bbf_pkgreg.h` "Schema" makes the schema increment normative: newer schema → `BBF_E_INCOMPATIBLE`, migration only after a verified pre-migration backup, set INVALID after migration. Rollback restores the compatible registry first; a rollback the newer build cannot take part in leaves the older build quarantined until `bbf_update_resume_restore`; re-migration is always INVALID with re-verify. Also checked: `bbf_storage_ext.h` correctness list (downgrade line), `bbf_update.h` (packages.db step mandatory for a pre-membership target), `bbf_pkg.h` restore text, CR-003 §2 bullet + **S19**, D11-8 note, §7 C1a / D2b, §6 step 1. | **Resolved.** The scenario from the first review (an older build removes a version, then the v1.3.0 build verified-pins it) now ends in refusal at every path: the older build cannot open the registry, or it works on a restored older-schema copy that is re-migrated INVALID and re-verified. |
| CR3-02 (P2) | `bbf_pkg.h` "Verification outcomes" (normative for adoption, legacy and schema migration, post-restore and re-verification), restore text (r1 wording replaced; handle returned; indeterminate versions not active, loadable, pinnable or removable), reconcile `verification_pending`; `bbf_pkgreg.h` Validity (`mark_valid` only when every version is decided); CR-003 §3 reconciliation row, D11-7, §7 D2a, B. | **Resolved.** Trust that isn't ready can no longer mark a healthy package broken. This is the contract basis for the F-39 fix; the F-39 implementation stays OPEN with D. |
| CR3-03 (P3) | `bbf_storage_ext.h` `installed` key normative; `bbf_pkg.h` reconcile never uses it; §7 B / every holder. | **Resolved.** |
| CR3-04 (P3) | `bbf_pkgreg.h` bind text normative; `bbf_storage_ext.h` correctness list; §6 steps 1–2; §7 B / every holder. | **Resolved.** |

**CR3-05 (P3, editorial, non-blocking; owner A, at integration).** One cell was not updated: CR-003.md §3, row "Pin reconciliation after workspace restore/import", still says "unreadable / INVALID registry → pins reported `not_installed`". The header (`bbf_pkg.h`: INVALID set or INDETERMINATE → `verification_pending`, never offered as stale), §7 D2a and the B instruction all say otherwise. §3 is titled "headers are authoritative", so the header governs. **D must implement the header.** E will treat a stale-offer of an INVALID-set pin as a defect in the implementation review. Correct the cell with the next A docs change; it does not block this verdict.

**Preserved, unchanged by this GO:**
- Contract-only status of every v1.3.0 storage, package and update interface. No C/D implementation acceptance.
- F-38 (P1, D) OPEN. F-39 (P2, D) OPEN; the fix must follow the three-valued rule.
- Combined real registry NO-GO.
- C bounded atomic-write retry stays until `settings_live_writer_race` runs on the integrated tree.
- Downstream acceptance: S1–S19 and D11-1..9 on real C+D, verified pins for every installed-package holder, storage binding (F-38), `bbf_update_resume_restore` proof.
- Positive WINHTTP import gate on the combined Packages build; heavy soak on the combined tree.
- Manual items: F-30 live revocation, cloud placeholders, PW-03 non-elevated, TD-F32 junction race, launcher restart.
- TD-F32 / F-33: mandatory pre-release gate.
- F-36 P3 residual: accepted for Phase 02.
