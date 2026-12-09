# Integration enablement — A responses to B (PR #14), C (PR #15) and D (PR #16) requests

A-owned. Delivered with the A follow-up PR (`phase02/core`, PH02-CR-001). Nothing here edits B-, C-, D- or E-owned
paths; each item says what A changed and what the owner does next.

| Request | A disposition | Owner action |
|---|---|---|
| B REQ-1 CI with native CUI | `phase02-build.yml`: `release` / `debug-asserts` configure with `BB_FETCH_DEPS=ON` (B's `BB_UI_NATIVE` defaults ON there); `stubs` keeps `BB_FETCH_DEPS=OFF`. DLL allow-list adds GDI32, IMM32, OPENGL32, dwmapi, ole32, oleaut32, comdlg32, SHELL32, UxTheme. Smoke reads `stage/Blueberry/BUILD_CONFIG.txt`: `ui_native=1` → `BB_UI_SELFTEST=1 blueberry.exe` must exit 0 and print `ui selftest:`; otherwise exit 3 (honest NOT_IMPLEMENTED). ZIP packages `licenses/` (A's dependency texts + `THIRD_PARTY_NOTICES.md`; B stages CUI/fonts/Lucide texts into the same folder, as B's CMake already does). | B: rebase `phase02/native-ui` on the new integration head after CR-001 is integrated, dispatch `phase02-build` on the exact head, post the run. |
| B REQ-2 job list | `bbf_jobs_list` / `bbf_job_info` in contract v1.1.0 (CR-001). | B: OV-03 uses it after E GO on CR-001. |
| B REQ-3 / C CR-C-03 stub assumptions | `tests/contract/test_stubs.c` is configuration-aware: `BB_REAL_STORAGE` (C's `BB_STORAGE_REAL`), `BB_REAL_PACKAGES` (D's `BB_PACKAGES_REAL`), `BB_REAL_UI` (B's `BB_UI_NATIVE`). Stub configuration still requires exact `BBF_E_NOT_IMPLEMENTED`; real configuration requires NULL/argument contracts and "not a stub"; a native UI is never instantiated by the contract test. Verified locally with C's `a425f98` merged (real storage) and with `BB_FETCH_DEPS=OFF` (stubs). | D: set `BB_PACKAGES_REAL ON PARENT_SCOPE` when the real manager is compiled (same pattern as C). |
| B REQ-4 CUI UIA / IME | Plan below. No waiver: TB-001/TB-002/G07 stay P0 acceptance items. | B executes the plan; A reviews each patch. |
| B REQ-5 / C settings keys | Review below. | C implements the keys; B persists through them. |
| C CR-C-01 storage extension | Published as `include/bbf/bbf_storage_ext.h` (v1.1.0) with the naming map in `CR-001.md`. | C: after E GO, implement the `bbf_` names (1:1 wrappers or renames) in both configurations; keep test hooks private. |
| C CR-C-02 single SQLite | `bbf_sqlite3` target (alias `bb_dep_sqlite3`) in `cmake/BBDeps.cmake` with C's exact compile options, PUBLIC; C's CMake path 1 already picks it up (`bb_storage: real SQLite WAL store (bbf_sqlite3)` verified). Windows CI builds it in `release`/`debug-asserts`. | C: delete the interim `bb_stg_sqlite3` branch (path 2) so there is exactly one SQLite; option changes via PH02-CR to A. |
| C CR-C-04 platform FS/RNG | Mapping below. | C: forward the helpers; keep only the private ones listed. |

## Storage → platform FS/RNG path (CR-C-04)
Forward to the shared platform (one implementation of UTF-8 → UTF-16 W APIs, error mapping and fault injection):

| C private helper | Use instead (contract) | Notes |
|---|---|---|
| `bb_stg_join` | `bbf_path_join` | same semantics (`BBF_E_ARG` on overflow, native separator) |
| `bb_stg_exists`, `bb_stg_mkdirs`, `bb_stg_remove`, `bb_stg_rename` | `bbf_exists`, `bbf_mkdirs`, `bbf_remove`, `bbf_rename` | rename = `MoveFileExW(REPLACE_EXISTING, WRITE_THROUGH)` |
| `bb_stg_read_file` | `bbf_read_file` + size check | keep the `max_bytes` guard in C (check `len` or stat first) |
| `bb_stg_write_file_atomic` | `bbf_write_file_atomic` | tmp + flush + rename, `BBF_E_DISK_FULL` mapping, crash point `fs.atomic.before_rename` |
| `bb_stg_sha256_file` | `bbf_sha256_file` | streaming, NIST-checked |
| `bb_stg_random`, `bb_stg_uuid`, `bb_stg_valid_id` | `bbf_random_bytes`, `bbf_uuid_v4`, `bbf_uuid_is_canonical` | OS CSPRNG (BCryptGenRandom) |
| `bb_stg_test_fail_writes` | `bbf_fault_set(BBF_FAULT_DISK_FULL, prefix, 0)` | test builds only (`BB_FAULT_INJECTION`); C's SQLite VFS fault injection stays C's |
| `bb_stg_stat`, `bb_stg_list_dir`, `bb_stg_copy_file`, `bb_stg_rmdir` | keep private for now (no contract equivalent) | A proposes `bbf_stat`, `bbf_list_dir`, `bbf_copy_file` in a later minor revision if B or D need them too |

Asset paths: call `bbf_net_url_policy(path)` before registering or relinking (UNC, device and mapped-drive paths are
refused, F-02/F-09). Long paths: platform W APIs accept `\\?\` input; C keeps its `\\?\` prefixing for asset I/O.

## UI settings persistence schema (B REQ-5) — A review
Accepted with these rules (C implements through `bbf_settings`; no new contract function needed):

| Key | Values | Default | Rule |
|---|---|---|---|
| `bbf_appearance` (struct) | as `bbf_settings.h` | System mode, Dark fallback | unchanged; versioned `abi/size` |
| `ui.digits` | `follow` \| `latin` \| `persian` | `follow` | unknown value → default (fallback reported) |
| `ui.calendar` | `jalali` \| `gregorian` | `jalali` for `fa`, `gregorian` for `en` | presentation only; storage keeps UTC int64 ms |
| `ui.reduce_motion` | `0` \| `1` | follow OS | `0/1` only |
| `ui.sidebar_collapsed` | `0` \| `1` | `0` | — |
| `ui.route` | `bb-route/1\|<locale>\|<path>` | empty | restore only if the route exists in the frozen registry and is AVAILABLE; else HOME-01. Never stores user content, ids of other workspaces or secrets |

Key namespace `ui.*` is B's; C validates syntax and length (≤ 256 bytes), stores app-scope keys in settings and never
interprets them. Unknown `ui.*` keys are preserved (forward compatibility).

## CUI UIA / IME plan (B REQ-4) — not waived
TB-001 (UIA names/roles), TB-002 (inline IME composition in multi-line text) and G07 stay P0 acceptance requirements.
Plan (B implements, A reviews; vendored patches with SHA-256 and strict apply, as PF-04):
1. **BB-CUI-003 UIA provider (Windows only).** `IRawElementProviderSimple` + `IRawElementProviderFragment[Root]` for the
   CUI window, answering `WM_GETOBJECT`; a fragment per focusable widget exposing Name (from the i18n label),
   ControlType (Button, Edit, Text, List/ListItem, CheckBox, Tab/TabItem), BoundingRectangle, HasKeyboardFocus,
   Invoke/Value/Toggle/SelectionItem patterns as applicable; focus and structure-changed events. Links ole32/oleaut32
   and UIAutomationCore (system DLLs; A adds `UIAutomationCore` to the allow-list with the patch).
2. **BB-CUI-004 IME composition.** Handle `WM_IME_STARTCOMPOSITION/COMPOSITION/ENDCOMPOSITION` with `ImmGetCompositionStringW`
   (GCS_COMPSTR, GCS_CURSORPOS, GCS_ATTR, GCS_RESULTSTR); render the composition inline with attributes, place the
   candidate window with `ImmSetCandidateWindow`/`ImmSetCompositionWindow` at the caret, commit on RESULTSTR; works in
   single- and multi-line text (textarea), RTL caret with BB-CUI-001 shaping.
3. **BB-CUI-005 multi-line text area** if CUI lacks one: selection, caret movement by grapheme, bidi caret, copy/paste
   via `CF_UNICODETEXT`.
4. **Tests:** headless unit tests for composition state; Windows CI `BB_UI_SELFTEST` extension that injects
   `WM_IME_*` messages and walks the UIA tree in-process (`IUIAutomation::ElementFromHandle`) — names/roles for every
   AVAILABLE route; manual owner checks (Narrator, Persian keyboard, candidate window) recorded by E.
5. **Upstream:** offer patches to CUI upstream; the Blueberry fork remains the pinned commit + patches, no silent fork.
Until then E reports these checks as BLOCKED/NOT RUN, never PASS.

## Icons — Hugeicons Stroke Rounded (owner decision 2026-12-08, PH02-DEC-021; supersedes the Lucide direction below)
B implements the migration in `src/ui/**` (assets, notices, licence check for DEC-007); no competing icon system. The
Lucide notes below are historical until B completes the migration.
**Status (PH02-CR-003):** B's migration is implemented on UI PR #14 @ `28ddfd8` (Hugeicons free 4.4.0, MIT, one committed
font, configure gate `bb_iconfont_check.py`). Core-owned references (`THIRD_PARTY_NOTICES.md`, `SOURCE_TRANSFER_MAP.md`,
`cmake/BBDepsLock.cmake`) now name it; Lucide entries stay labelled as superseded until #14 is integrated. Central design
documents that still name Lucide are listed in `CR-003.md` §8 for the final integration.

## Icons — Lucide (owner confirmation 2026-12-08, superseded by PH02-DEC-021)
Lucide `0.468.0` is the visual baseline (PH02-DEC-005 decided), under ISC with brand-icon trademark obligations
(`THIRD_PARTY_NOTICES.md`). B's report: CUI widgets still draw glyphs from CUI's embedded icon font (Lucide 1.69).
Request to B (posted on PR #14): replace CUI icon-font usage with the 0.468.0 vector set (or pin CUI's font to glyphs
byte-identical to 0.468.0) so one icon version is shipped; E checks the 272-icon inventory against 0.468.0.

## D requests (PR #16, D1 candidate `bdfc901`) — A dispositions (CR-001 r3)

Scope rule for this round (owner): no production transport, package manager or updater implementation by A. A
"deferred" item is scheduling, not a waiver: D's production acceptance for that item stays BLOCKED, and fixture-only
results (loopback transport, fixture releases, test trust) are never production evidence.

| Req | Request | Disposition | Status after r3 | Next |
|---|---|---|---|---|
| D-01 | public transport accessor/calls (`get_small`/`download` via the registered transport) + response status/headers (ETag, rate-limit reset) | **Accepted in principle, deferred to PH02-CR-002** (needs the WinHTTP transport and a struct extension; outside CR-001 and outside this round). Interim: D keeps its private `bbf_pkg__set_transport` seam for tests only; production fetch returns `BBF_E_UNAVAILABLE` (truthful). | BLOCKED (production network) | A drafts CR-002 with the transport; E reviews |
| D-02 | public streaming file API (UTF-8 open/write/close) + `bbf_path_is_link` | **Partially resolved.** Link safety: `bbf_path_is_local` (v1.1.0) resolves every link/junction and refuses network targets and unknown reparse tags — D calls it before extract/install opens. Streaming write API and an explicit link query: **deferred to CR-002**. D's capped in-memory extraction (`max_total_bytes + 1 MiB`) is acceptable meanwhile. | link policy RESOLVED; streaming API DEFERRED | CR-002 |
| D-03 | storage extension: pins, GC guard, backup/restore, registry migration | **Resolved at contract level** by `bbf_storage_ext.h` (CR-001) with r3 precision: exact pin identity (F-13/F-18.4), fail-closed `bbf_store_package_referenced`, cross-process restore exclusion (F-18.3), JSON shapes (F-18.1). Implementation is C's (PR #15) after E GO; registry persistence stays PH02-DEC-011 (C+D CR for the migration). | contract RESOLVED; executable BLOCKED until C adopts `bbf_` names | C adopts; D consumes only `bbf_storage_ext.h` |
| D-04 | `bbf_path_is_local` for mapped drives (F-09) | **Resolved.** Public in v1.1.0; mapped/SUBST/remote drives and links to shares refused (F-09/F-14). | RESOLVED (Windows run 47980399677: `remote_drive=checked Z:`, `symlink_unc=checked`, `junction=checked`) | D replaces its "BLOCKED" mapped-drive case with a call |
| D-05 | contract API to obtain the host trust gate from a package manager + composition-root wiring | **Accepted, deferred to CR-002.** `bbf_trust_gate` and `bbf_host_config.trust` already exist (v1.0.0); missing is a public `bbf_pkg_*` accessor and the `src/app` wiring. Until then the host runs with `trust = NULL` (no native module loads — fail-closed). | DEFERRED (fail-closed) | CR-002 after D1 E verdict |
| D-06 | update `tests/contract/test_stubs.c` (G0 package-stub assertions) | **Resolved** in r1 (`5fe18f3`): the test is configuration-aware (`BB_REAL_PACKAGES`); stub builds still require exact `BBF_E_NOT_IMPLEMENTED`. | RESOLVED | D sets `BB_PACKAGES_REAL ON PARENT_SCOPE` when the real manager compiles |
| D-07 | public `bbf_update.h` | **Deferred to CR-002** (after D1 E verdict; interface derived from D's private `src/update/bbu_update.h`). No public update contract in v1.1.0. | DEFERRED | CR-002 |
| D-08 | launcher/restart helper + Windows evidence for versioned EXE/DLL activation | **Not in this round** (production updater). Stays **BLOCKED / NOT RUN**; the related P0 acceptance items are not waived. | BLOCKED | owner schedules after CR-002 |
| F-08 | shared strict SemVer | **Resolved** (CR-001 item 4 + r2 F-13/F-15/F-17). D must use `bbf_version_package_valid` for package versions and `bbf_version_identical` for identity. | RESOLVED | D aligns manifests/catalogue/pins |

## D requests — CR-002 status (2026-12-08, contract v1.2.0 proposal, pending E review)

| Request | CR-002 disposition | Status |
|---|---|---|
| D-01 | `bbf_net.h`: authorized WinHTTP transport, policy and metadata; `bbf_net_transport()` adapter for D's existing seam | IMPLEMENTED (A), pending E; D adoption is D's |
| D-02 | `bbf_file.h`: bounded no-follow streaming + `bbf_path_is_link` | IMPLEMENTED (A), pending E; D streaming extraction is D's |
| D-05 | `bbf_pkg_trust_gate` (A adapter) + `src/app` wiring, fail-closed without a package manager | IMPLEMENTED (A), pending E |
| D-07 | `bbf_update.h` public interface | INTERFACE (A), implementation D |
| D-08 | `bbf_activation.h` + `blueberry-launcher` (Core portions) | IMPLEMENTED (A), pending E; D policy portions and clean-machine EXE/DLL upgrade evidence remain D / Phase 09; P0 not waived |

## CR-002 r2 (2026-12-08) — B/C shared requests

| Request | Disposition | Status |
|---|---|---|
| B REQ-6 cancel by id | `bbf_jobs_cancel_id` (finished → `BBF_E_STATE`, unknown → `BBF_E_NOT_FOUND`) | IMPLEMENTED (A), pending E |
| B REQ-7 refusal reason | `bbf_path_check_local` + `bbf_path_reason` (no hydration) | IMPLEMENTED (A), pending E; ONLINE_ONLY manual |
| B REQ-8 UIA import | not needed; runtime System32-only loader kept | CLOSED (no A change) |
| C CR-C-05 (1)(2) long paths, BUSY | shared helpers | IMPLEMENTED (A), pending E; C removes shims |
| C CR-C-05 (3) / DEC-011 registry | `bbf_pkgreg.h` | INTERFACE (A), implementation C, adoption D |

## F-22 — cloud-file placeholders (owner disposition 2026-12-08, CR-001 r4)

Phase 02 keeps the fail-closed behaviour: a path through a cloud placeholder (OneDrive/Files On-Demand and any other
unsupported reparse tag) is refused by `bbf_path_is_local` with `BBF_E_FORBIDDEN`. Core never hydrates a placeholder
implicitly and never downloads from a local-path check. **Downstream UI requirement (B, separate milestone, not
waived):** when an import/package/asset path is refused for this reason, the UI shows a clear, localised (FA/EN)
message that the file is online-only and must be made available on this device first, with a retry action. The error
text from core ("unsupported reparse point (tag 0x...)") is diagnostic only and is not shown to users verbatim.
