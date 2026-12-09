# A-CORE handoff

## Final Phase 02 composition and closure (2026-12-09) — current

| Field | Value |
|---|---|
| Branch / PR | `phase02/final-candidate` → `phase02/integration`, Draft PR #28 (not merged; owner decision) |
| Base | integration `3462da5` + UI PR #14 `32dd73f` (merge `1ed9a74`) |
| Contract | v1.3.0 frozen + **CR-004 ACCEPTED** 2026-12-09 (E GO; PH02-DEC-024; N-6 wording applied); `bbf_contract.h` not bumped |
| Done | composition root CR-003 r2 §6 (`src/app/bbf_app.c`, `main.c`); REQ-9 UI wiring (`src/ui/bb_services.c`, `bb_shell_packages.c`, `bb_shell.c`, `bbf_ui.c`, `bb_ui_state.c`, stub); tests `test_app_compose` (probe/compose/quarantine), `test_ui_context`, `test_ui_live_services`; positive WinHTTP gate; Lucide lock/notice removed; G3 handoff |
| Local (non-authoritative, aarch64 Linux zig cc) | real build: all new tests pass; stub build passes; Windows x64 cross-compile clean, `WINHTTP.dll` imported |
| Final CI | recorded in `../../G3_HANDOFF.md` ("Final evidence (CI)") |
| Closure (2026-12-09) | PH02-DEC-028: engineering foundation ACCEPTED; full frozen acceptance INCOMPLETE with owner scheduling (`../../PHASE02_DISPOSITION_REGISTER.md` r1); production release NOT authorized. QA PR #29 merged; tokens 0.3.1-dec021-icons (DEC-026); DEC-007/008/009 decided; UI backlog UI-POLISH-04..08 (DEC-027, not implemented). Awaiting explicit owner merge approval of PR #28 |
| Open (scheduled) | see register §1/§3: N-13, N-7 (Phase 03 start), N-11, N-12, N-5, N-8 (distribution gate), N-9, TD-F32/F-33 (pre-release gates), manual M-* |
| Junk | `phase02/final-composition` (ghpush-linearized UI history) deleted after verification |

## Earlier milestones (historical)

| Field | Value |
|---|---|
| Role | A-CORE — lead architect, core & integration |
| Branch / PR | `phase02/integration`; umbrella Draft PR [#11](https://github.com/hassan-anari/Blueberry/pull/11) → `main` (never merged by A) |
| Baseline | `main@dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e` (unchanged) |
| Contract | **v1.0.0** (`include/bbf/bbf_contract.h`), `BBF_CORE_API_VERSION 1`, `BBF_MODULE_ABI 1` |
| Gate | **G0-BOOTSTRAP — A READY FOR REVIEW**; awaiting independent E review and owner GO |
| Tested executable source | `b6e0efc1be17e76dab25fe748ec29d8b5767caf5` (contract SHA) |
| Later commits | docs-only (this handoff, task board); verified head is posted in the READY PR comment |

## Completed (G0)
1. Verified remote `main` and frozen heads #2/#3/#4/#6/#7/#8/#9 — all match the brief; PR #9 tested source
   `4901a42` and head `e078bf7` have the identical `spikes/unified_foundation` tree (`badf713`).
2. Created `phase02/integration` from `dc5f729` and Draft PR #11. No other branch created or modified.
3. Published OWNERSHIP, SOURCE_TRANSFER_MAP, DECISION_LOG (PH02-DEC-001…014), COORDINATION, TASK_BOARD,
   INTEGRATION_PLAN, BUILD, contracts index, THIRD_PARTY_NOTICES, root `.gitignore` (new outputs only; the one tracked
   `.pyc` is untouched).
4. Public C99 headers `include/bbf/*.h` (13): contract conventions, status/error/allocator, platform, crypto, jobs,
   module ABI + negotiation, capabilities, host, storage, settings/theme, packages, UI routes, app.
5. Compilable skeleton: `bbf_core`, `bbf_platform`, `bbf_app`, `blueberry.exe`; seeded `bb_ui`/`bb_storage`/
   `bb_packages` (generated NOT_IMPLEMENTED stubs, predicates fail closed); injectable test module (static + DLL).
6. Tests: 8 CTest executables + header self-containment (C99 -pedantic -Werror) + C++11 header compile.
7. CI `phase02-build.yml` (Windows x64, MSYS2 UCRT64, actions pinned by SHA, path-filtered, concurrency, dispatch with
   exact `ref`, heavy job dispatch-only).
8. Lucide reconciliation (PH02-DEC-005, provisional): 272 approved icons byte-identical to `lucide-static@0.468.0`;
   1.69.0 differs in 270 and lacks `instagram`/`youtube`. Pin 0.468.0; no silent upgrade.

## Validation results
| Check | Where | Result |
|---|---|---|
| Configure/build Release `-Werror`, CTest 8/8, smoke, DLL imports, ZIP | Windows CI [run 47942131476](https://github.com/hassan-anari/Blueberry/actions/runs/47942131476) @ `b6e0efc` | **PASS** |
| First CI run @ `6215f00` | [run 47941642629](https://github.com/hassan-anari/Blueberry/actions/runs/47941642629) | FAIL (MSYS2 `git` missing, exit 127) — fixed in `b6e0efc` |
| Toolchain recorded | CI | GCC 16.2.0 (MSYS2 Rev7, pkg 16.2.0-7) x86_64-w64-mingw32, CMake 4.5.1, Ninja 1.13.2, Python 3.14 |
| `blueberry.exe --version` | CI | `contract=1.0.0 core_api=1 module_abi=1 platform=windows-x64 channel=engineering source=b6e0efc…` |
| `blueberry.exe` (GUI path) | CI | exit 3, explicit NOT_IMPLEMENTED (UI is B, G1) — by design |
| Imports | CI | KERNEL32 + api-ms-win-crt-* only |
| Artifact | CI | `blueberry-ph02-g0-win64-b6e0efc1be17` (Actions artifact 16115262285, 16,724 B, digest `sha256:4c757354…d079`); inner ZIP `0c689246e8b9dd5389dadb76448e0a1f99c8df6885a4f3efa541396858b5d22d` (12,096 B); `blueberry.exe` `d2a273c44cac7cb058af146608a2900214e132ed2201fc57f09011121e792352` (installed 28,290 B); unsigned |
| Local Linux contract build | zig cc 0.17.1, linux-arm64 | 8/8 PASS (cheap check, not Windows evidence) |
| Windows cross-compile | zig cc x86_64-windows-gnu | links exe + test DLL (not a run) |
| Heavy suites, DLL load/unload, jobs, storage, packages, UI | — | **NOT RUN / NOT IMPLEMENTED** (G1) |

## Known limitations
- Environment: `git push` over HTTPS unavailable in this sandbox; commits published via GitHub REST Git Data API,
  fast-forward only, verified on the remote ref after each push (PH02-DEC-013). Commit SHAs differ from local ones.
- MSYS2 toolchain versions are recorded, not pinned (PH02-DEC-010); pinning is an A1 task.
- The test module is linked statically for negotiation tests; dynamic load through the host is A1.
- Open owner decisions: license (007), minimum Windows (008), signing authority (009), Lucide pin confirmation (005).

## Exact commands
See `docs/development/phase02/BUILD.md`. Local: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release &&
cmake --build build && ctest --test-dir build --output-on-failure -LE heavy`.

## Next action
STOP. Owner arranges independent E review of `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`. A1 starts only on owner
instruction after E GO (see TASK_BOARD G1 row A1).

---

## A1 — core foundation (G1) — READY FOR REVIEW

| Field | Value |
|---|---|
| Branch / PR | `phase02/core` → Draft PR #13 (base `phase02/integration`), branched from G0-GO baseline `0b499421cc89db648535dce2583aa41826ffb998` |
| Candidate head | `e3de6c7ca79cb47a20171068b07a7e3cd1821471` |
| Contract | v1.0.0 **unchanged** — no `include/bbf/**` change in A1; no contract revision requested |
| Windows CI | dispatch run [47950259331](https://github.com/hassan-anari/Blueberry/actions/runs/47950259331) (`heavy=true`) PASS; push 47950240395 + PR 47950245959 PASS |
| Artifact | Actions artifact 16117169959 `blueberry-ph02-win64-e3de6c7ca79c` (digest `sha256:03f9ef6b9c2387f197abe610de2784e76e208b605e1857fb5109377032f4e49d`), unsigned engineering build, NOT A RELEASE |

### Delivered
- **F-02** URL/source policy: UNC, `//`, `\\?\`, `\\.\`, `\??\` and mixed-separator paths → FORBIDDEN; strict authority (bracket host, userinfo, backslash/percent/space, ports); case-insensitive scheme. `tests/core/test_url_policy.c` (37 cases incl. all 13 E probe cases).
- **Platform** (`src/platform/`): threads, SRW mutex, condition variables (TIMEOUT), UTF-8 W-API filesystem (atomic write + fsync + rename, rmtree not following reparse points, DISK_FULL mapping), data roots + portable flag, disk space, temp cleanup, safe DLL search order, CSPRNG, UUID v4, process stats, fault injection (test builds only).
- **Jobs** (TB-004): condvar pool, bounded queue (BUSY), cooperative cancel, queued-cancelled never runs, event sequence + wake-up hook, no busy waiting (CPU-time checked).
- **Host + capabilities** (TB-003/TB-004, BB-CORE-016/018): trust gate is the only route to a native binary (none = fail-closed), negotiation, lazy load via `require()`, dependency edges, A/B/C/D unload contract incl. TIMEOUT that keeps the module loaded, unmap check, capability states + events, diagnostics JSON.
- **Logging** (TB-006): sanitised single-line records, rotation, ring tail; headless `--status` writes nothing to disk.
- **Crypto**: Ed25519 (RFC 8032 vectors) via Monocypher 4.0.2; streaming file SHA-256.
- **Deps** (DEC-016): `bb_dep_monocypher`, `bb_dep_sqlite3` (3.54.1), `bb_dep_cjson` (1.7.18), `bb_dep_miniz` (3.0.2) for C/D.
- **F-03** debug-asserts CI config; **F-07** compile-time ABI offsets on Windows; **PF-03** locked toolchain; **F-05** conventions doc; **F-01/F-06** docs.

### Evidence (Windows, run 47950259331)
- CTest 17/17 in both configs; debug-asserts prints `asserts=on`, `fault_injection=on`; `abi_layout pointer_bits=64 platform=windows`; `ed25519=monocypher-4.0.2`; `sqlite=3.54.1 cjson=1.7.18 miniz=11.0.2` (miniz 3.0.2 release string).
- Heavy (label `heavy`, 300 load→require→job→unload cycles): PASS; threads 6→6, handles 58→58, mapped modules 9→9, working set 4,268,032→4,300,800 B after warm-up.
- Imports: KERNEL32, api-ms-win-crt-*, bcrypt only.
- Run 47947482659 (a6191bd) FAIL: GNU ld static-cycle order → fixed. Run 47949314540 (81e3b91) FAIL: GCC -Wformat-truncation in bbf_log.c → fixed.

### Not done / limits (stated, not claimed)
- Footprint/startup **gates** need the CUI shell (B1); A1 reports measurements only. GUI, IME, UIA, DPI: B. Storage/settings: C. Packages and the real trust gate: D (not started; F-02 fix is in place first as instructed).
- Production HTTPS transport (WinHTTP) not linked: `https://` → UNAVAILABLE (local-first).
- `ghpush` REST pushes squash multiple local commits into one remote commit (89c4c47 carries jobs + link fix).
- Owner decisions still open: license (DEC-007), minimum Windows (DEC-008), signing (DEC-009), Lucide pin confirmation (DEC-005).

### Next for A (after E review + owner merge authorization)
Merge `phase02/core` into `phase02/integration` only on owner instruction; then integrate B/C/D candidates as they reach E verdicts; G2 integration build.

---

## A2 follow-up (CR-001 r3) — recovery session after A2-NO-GO — READY FOR INDEPENDENT E REVIEW

| Field | Value |
|---|---|
| Branch / PR | `phase02/core` → Draft PR #17 (base `phase02/integration@56c093100c3962378f22ee20b48631a95dbeb1e3`, which contains E PR #18) |
| Tested executable source (candidate) | `87e517baf59c4db4f69736e3e4bf2a7932520710` |
| Later commits | docs-only (this handoff), `[skip ci]`; exact head posted in the PR comment |
| Main | `dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e` (unchanged) |
| Contract | v1.1.0 (PH02-CR-001 r3), `BBF_CORE_API_VERSION 1`, `BBF_MODULE_ABI 1`; no struct/status/ABI change |

### Recovered vs reconstructed (explicit)
- **Recovered from remote (preserved, re-verified, not re-implemented):** `0fb772d` (F-13, F-15, F-16, F-17) and `2ca8fa6` (F-14).
- **Fixed in this session:** `7a38671` — r2 broke the Windows `-Werror` build in all three configs (run 47978498690):
  `local_walk_w` freed the raw `FSCTL_GET_REPARSE_POINT` buffer and then read `r->tag` / `r->u.sym.flags` through the
  aliasing pointer (GCC `-Wuse-after-free`). Root-cause fix: bounds-checked portable `bbf__reparse_parse` copies
  tag/flags/target; `read_reparse` owns and frees the raw buffer before returning. Also: malformed reparse data fails
  closed; local volume mount points are walked through instead of ending the check (stricter); Debug
  `-Wformat-truncation` in `bbf_version.c` partial-operand completion (same run) fixed with explicit lengths.
  Regressions in `tests/core/test_url_policy.c`: parser ownership/unsupported-tag/8 malformed shapes (all hosts),
  Windows junction→local OK and junction→symlink→UNC FORBIDDEN. No warning suppressed, Werror kept, no test removed.
- **Reconstructed (the earlier session's unpushed local work was unavailable; verified absent remotely first):**
  `87e517b` — F-18 (JSON shapes, asset path policy, cross-process restore exclusion, exact pin identity) and F-19
  (`fell_back` 0/1/2) as header text; `-E ^qa_crypto$` removed from `stubs`; CI acceptance gates; CR-001 r3 table +
  checklist 7–11; D-01…D-08 dispositions (`contracts/INTEGRATION_ENABLEMENT.md`, PR #16 comment 7505080855);
  PH02-DEC-019 (proposed).

### Evidence on `87e517b` (Windows x64, windows-2025, locked UCRT64 GCC 16)
| Run | Event | Result |
|---|---|---|
| [47981088021](https://github.com/hassan-anari/Blueberry/actions/runs/47981088021) | workflow_dispatch `heavy=true`, exact SHA | **PASS** (3/3 jobs) |
| [47981071967](https://github.com/hassan-anari/Blueberry/actions/runs/47981071967) / [47981079443](https://github.com/hassan-anari/Blueberry/actions/runs/47981079443) | push / pull_request | PASS / PASS |
| [47980399677](https://github.com/hassan-anari/Blueberry/actions/runs/47980399677) | push on `7a38671` (build fix) | PASS (3/3) |
| [47978498690](https://github.com/hassan-anari/Blueberry/actions/runs/47978498690) | push on `2ca8fa6` | FAIL (build; fixed by `7a38671`) |

| Config | CTest | PASS | Skipped (not passes) | Heavy |
|---|---|---|---|---|
| release | 31 | 27 | 4: qa_storage, qa_settings, qa_packages, qa_ui = **BLOCKED** (C/D/B implementations absent from the core tree) | soak 300 cycles PASS; threads 6→6, handles 58→58, modules 9→9, ws 4,288,512→4,321,280 B |
| debug-asserts | 31 | 27 | same 4 BLOCKED | soak PASS; 6→6, 58→58, 9→9, ws 4,284,416→4,317,184 B |
| stubs | 30 | 25 | qa_crypto **UNAVAILABLE-BY-CONFIG** (17 PASS, exact NOT_IMPLEMENTED) + same 4 BLOCKED | NOT RUN (by design; heavy runs in real configs only) |

E suites, every config: qa_version 13/0 (VS-10/11/12 PASS), qa_jobs_list 11/0 (JL-11 PASS: total 1100 of 1100), qa_net_policy
38/0 (F09-01..04 PASS), qa_abi 49/0, qa_dll/qa_host/qa_jobs/qa_platform/qa_app PASS (qa_dll retention 6→6, 58→58, 9→9).
qa_crypto 26/0 in release and debug-asserts (all RFC 8032 vectors). Test markers: `reparse_parse=checked`,
`symlink_unc=checked`, `junction=checked`, `remote_drive=checked Z:`. Smoke: `blueberry 0.2.0-ph02.dev contract=1.1.0
… source=87e517baf59c…`. Artifacts: release `blueberry-ph02-win64-87e517baf59c` (16131433875,
sha256:0a86edaac7d0d0aeeea34976dd36605332bfc86319cf35d667902f038184d256, unsigned, NOT A RELEASE); evidence
debug-asserts 16132129483 (sha256:e14794b1…56cf), stubs 16133095664 (sha256:4dd6fde1…fb89).
Local cheap check (zig cc 0.17.1, linux x86_64, not Windows evidence): real 31/31, stubs 30/30 (same skips).

### Not verified / limits (stated, not claimed)
- F-18 and F-19 are contract text only; storage is C's (PR #15 `aed0c78`, not modified). qa_settings/qa_storage are
  BLOCKED on this tree, so SET-02/SET-09 are **NOT RUN** here. After C adopts F-19, E SET-09 needs **E-REQ-A2-02**
  (expect 2 for corrupt); SET-02 (expects 1) passes as written. E should add a two-process restore case (F-18.3).
- No fixture result is offered as production acceptance. Production transport (D-01), trust-gate wiring (D-05),
  public update contract (D-07) and launcher (D-08) are deferred/BLOCKED; no P0 waived.
- Push method: REST Git Data API, fast-forward only (PH02-DEC-013); each remote ref verified.

### Exact commands
Local: `cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FETCH_DEPS=ON && cmake --build b && ctest --test-dir b -LE heavy --output-on-failure`
(stubs: `-DBB_FETCH_DEPS=OFF`). CI: `gh workflow run phase02-build.yml --ref phase02/core -f ref=<sha> -f heavy=true`.

### Next action
STOP. Independent E review of `87e517baf59c4db4f69736e3e4bf2a7932520710` against the A2 GO conditions. Do not merge PR #17
before E GO and owner instruction. Then: C adopts `bbf_` storage-ext names + F-18/F-19; E-REQ-A2-02; CR-002 draft (D-01/02/05/07).

---

## A2 r4 — F-21 final remediation — READY FOR INDEPENDENT E REVIEW

| Field | Value |
|---|---|
| Tested executable source (candidate) | `0309cf9bb974c13ee712441403fbacd61de6b14b` (F-21 code `71621fa` + docs `0309cf9`) |
| Later commits | docs-only (this handoff), `[skip ci]` |
| QA sync | E PR #19 (`4f10f5a`, suite `92ff7f8`) reviewed by A (E paths only; contract-aware: on v1.0.0 integration the v1.1.0 suites report UNAVAILABLE-BY-CONFIG, `qa_storage_mp` BLOCKED, no FAIL) and merged into integration on owner authorization: `ce331fd` (parents `56c0931`, `4f10f5a`). Core synced by normal merge `1afb8c1` (parents `9e0dfdb`, `ce331fd`). |
| Main | `dc5f729` unchanged |

**F-21 root cause / fix:** see CR-001 r4. `local_walk_w` now classifies every reparse target with `bbf__nt_target_classify`
(fail-closed: `\??\` / `\\?\` + `X:\` or `Volume{GUID}\`, case-insensitive; everything else FORBIDDEN, no prefix
stripping, relative symlinks plain-relative only); volume-GUID targets walked component by component. Non-doc delta since
r3 (excluding the QA merge): `src/platform/bbf_fs.c`, `src/platform/bbf_platform_internal.h`, `tests/core/test_url_policy.c`.
**F-22:** fail-closed kept; downstream UI guidance item recorded in `contracts/INTEGRATION_ENABLEMENT.md`.

**Evidence (Windows, exact SHA `0309cf9`, suite `92ff7f8`):** heavy=true dispatch
[47986047997](https://github.com/hassan-anari/Blueberry/actions/runs/47986047997) PASS (3/3); PR run 47985798723 PASS;
push run on `71621fa` 47985695146 PASS.

| Config | CTest | PASS | Skipped (not passes) | Heavy |
|---|---|---|---|---|
| release | 32 | 27 | 5 BLOCKED: qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp (implementations absent from core tree) | soak PASS 6→6 / 58→58 / 9→9, ws 4,292,608→4,325,376 |
| debug-asserts | 32 | 27 | same 5 BLOCKED | soak PASS 6→6 / 58→58 / 9→9, ws 4,280,320→4,313,088 |
| stubs | 31 | 25 | qa_crypto UNAVAILABLE-BY-CONFIG (17 PASS) + same 5 BLOCKED | NOT RUN (by design) |

E suites every config: qa_net_policy 55/0 (F14-01..18 all PASS), qa_version 17/0, qa_jobs_list 13/0, qa_abi 49/0,
qa_platform 30/0, qa_jobs 16/0, qa_host 28/0, qa_dll PASS (retention 6→6, 58→58, 9→9), qa_app 8/0; qa_crypto 26/0 in real
configs. `test_url_policy` 184/0 with `nt_namespace`, `volume_guid_link`, `junction_lowercase_drive`, `symlink_unc`,
`junction`, `reparse_parse`, `remote_drive Z:` all checked. Artifacts: release 16134103141
(sha256:583afb09c70c9678a82927b72cd5cf5e5905b5c53110857e1b73d7857f9d8253, unsigned, NOT A RELEASE); evidence
debug-asserts 16134776930, stubs 16134796780.

**Next action:** STOP. E review of `0309cf9` for A2 GO. Do not merge PR #17 before E GO and owner instruction.

---

## Integration checkpoint + CR-002 (2026-12-08)

**Integration (owner-authorized):** PR #17 merged as `299f3f8` (parents `ce331fd`, `70e762d`; heavy run 48062425654 PASS);
E PR #20 merged as `e9f1bb5` (parents `299f3f8`, `252ef3b`; heavy run 48062866797 PASS, qa_net_policy 66/0); docs
acceptance record `57cd39a` (CR-001 + PH02-DEC-019 ACCEPTED). `phase02/core` fast-forwarded to `57cd39a`.

**CR-002 (contract v1.2.0, additive):** branch `phase02/core-cr002` → separate Draft PR to integration. See
`contracts/CR-002.md` for the design, the ownership/dependency boundaries and the E checklist. New A files:
`include/bbf/bbf_{net,file,update,activation}.h`, `src/platform/bbf_{net,net_winhttp,net_posix,file,activation}.c`,
`src/platform/bbf_net_internal.h`, `src/app/{bbf_pkg_gate,launcher_main}.c`, tests `tests/core/test_{net,file,activation,trust_gate}.c`,
fixture `tests/fixtures/test_child`. Changed: `bbf_pkg.h` (+`bbf_pkg_trust_gate`), `bbf_contract.h` (1.2.0),
`bbf_platform.c` (+internal getter), `src/app/bbf_app.c` (wiring), root/tests CMake, CI gates.

**Next action:** E review of the exact CR-002 head; then D adopts (`bbf_net_transport`, `bbf_file`, `bbf_update`,
`bbf_activation`). Do not integrate before E GO and owner instruction.

---

## CR-002 r2 — consolidated remediation candidate (2026-12-08)

| Field | Value |
|---|---|
| Branch / PR | `phase02/core-cr002` → Draft PR #21 (base `phase02/integration`) |
| Integration baseline | `48a2f52` = `57cd39a` + E PR #23 `ac62b60` (baseline run 48087632531, merged-SHA heavy run 48088559950, both PASS); synced into core-cr002 by normal merge `1499f27` |
| Tested executable candidate | see PR #21 READY comment (`bc3cbaf` unless superseded); later commits docs-only `[skip ci]` |
| Design / dispositions / checklist | `contracts/CR-002.md` §"Revision r2" |
| Decisions | DEC-011 DECIDED (layout), DEC-020 PROPOSED r2, DEC-021 Hugeicons (B implements); DEC-007/008/009 OPEN |

**Production implementation (A):** F-24..F-32 fixes (`src/platform/bbf_net*.c`, `bbf_file.c`, `bbf_activation.c`,
`src/app/launcher_main.c`); CR-C-05 long paths + BUSY (`bbf_fs.c`, `src/core/bbf_crypto.c`); REQ-6 (`src/core/bbf_jobs.c`);
REQ-7 (`bbf_fs.c`). **Interface-only:** `bbf_pkgreg.h` (C implements), `bbf_update.h` (D implements). **Fixture
evidence:** loopback HTTP fixture (no live endpoint), local links/junctions/hard links, mapped drive Z: on CI.
**NOT RUN (manual):** live certificate revocation, cloud placeholder reasons, ACCESS_DENIED wait on a non-elevated
host, clean-machine activation.

**Local notes:** Linux evidence only for sanitizers (ASan+UBSan: all A suites + qa_cr002 PASS when SIGPIPE is ignored;
E's fixture server sends after a client closes, which raises SIGPIPE under ctest on Linux only — QA-owned, Windows
unaffected). The sandbox workspace filesystem (FUSE) reports stale hard-link counts; run link tests from /tmp.

**Next action:** independent E review of the exact candidate; then B/C/D adoption per CR-002 §"Adoption instructions".
Do not merge PR #21 before E GO and owner approval.

## CR-002 r2 ACCEPTED — integration checkpoint (2026-12-08)
- E CR-002-GO (qa/CR002_R2_REVIEW.md, E run 48095326609, qa_cr002 126/0); owner authorization 2026-12-08.
- `phase02/integration`: PR #21 @ 78780ce merged → `a3c2270` (heavy 48097599888 success); E PR #24 @ abe1a50 (QA-only) merged → **`3b7e40019bd4546dbcee8799bdacef561255f794`** (heavy **48098207824** success; qa_cr002 126/0 in release, debug-asserts, stubs). Artifact 16183049298 sha256:58cefe80…8182c (unsigned, NOT A RELEASE). This acceptance record is a docs-only commit on top.
- Accepted: v1.2.0 additive contract, F-24..F-31, F-32 non-elevated deferral, CR-C-05, REQ-6, REQ-7, DEC-011 **interface**. Registry implementation NOT accepted; D11-1..D11-9 binding on C/D.
- Open: TD-F32/F-33 (pre-release security gate; non-elevated engineering execution only), F-34 + F-35 (final Core integration pass), F-36 (technical debt, disposition required). No implementation started.
- Adoption instructions: CR-002.md §Acceptance. Stopped here per owner: no main merge, release, P0 waiver or Phase 03.

---

## Core final (PH02-CR-003, contract v1.3.0) — READY FOR INDEPENDENT E REVIEW

| Field | Value |
|---|---|
| Branch / PR | `phase02/core-final` → Draft PR [#26](https://github.com/hassan-anari/Blueberry/pull/26) (base `phase02/integration`); not merged |
| Baseline | `phase02/integration@2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091` (CR-002 r2 accepted; not reopened) |
| **Tested executable source** | **`e8a58a4f5db57f64e88eae136fe70cff185d53a7`** (later commits docs-only, `[skip ci]`; exact head in the PR READY comment) |
| Contract | **v1.3.0** (additive), `BBF_CORE_API_VERSION 1`, `BBF_MODULE_ABI 1` |
| Downstream read (exact) | Storage PR #15 `d0d3ac6` (tested `494667c`, heavy 48118249215); Packages PR #16 `d2748c0` (tested `893b80e`, heavy 48115917902); UI PR #14 `3ea8e96` (tested executable `28ddfd8`) |
| Design / adoption / composition | `contracts/CR-003.md` (authoritative text in the headers) |
| Decisions | PH02-DEC-022 PROPOSED (CR-003); DEC-021 sync recorded; DEC-007/008/009 OPEN; TD-F32/F-33 OPEN (mandatory pre-release, non-elevated only, no waiver) |

### Checkpoints (remote SHAs, verified on `refs/heads/phase02/core-final` after each REST push, PH02-DEC-013)
| Remote SHA | Content | Windows CI |
|---|---|---|
| `d0b0e2becf570644bfd68a45cefce98528db044d` | checkpoint 0: plan (docs, `[skip ci]`) | — |
| `bd14e2d5480ead4c68c4631e8ed3316b48f1f58d` | checkpoint 1: v1.3.0 headers, F-34/F-35/F-36/F-37 (share-delete only), D-11 | dispatch 48151475732 (+ push 48151454497, PR 48151470148): **FAIL** in all three configs, only `test_platform` F-37: `replace=BBF_E_BUSY` — MoveFileExW cannot replace an open file even with delete sharing (evidence that drove the fix) |
| `e8a58a4f5db57f64e88eae136fe70cff185d53a7` | checkpoint 2: F-37 POSIX rename through the temp handle; CR-003.md; DEC-021 sync; DEC-022 | **PASS**: dispatch heavy=true [48152665343](https://github.com/hassan-anari/Blueberry/actions/runs/48152665343) (release 147783631142, debug-asserts 147783631661, stubs 147783631636); push 48152632745 success; PR 48152648010 success |

### Evidence on `e8a58a4` (run 48152665343, windows-2025, locked MSYS2 UCRT64 GCC 16, `-Werror`)
| Config | CTest | Skipped (not passes) | Heavy |
|---|---|---|---|
| release | 39/39 pass (100 %) | 5 BLOCKED: qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp (C/D/B seeds in the core tree) | soak 300 cycles PASS; threads 6→6, handles 58→58, modules 9→9, ws 4,288,512→4,321,280 |
| debug-asserts | 39/39 pass | same 5 | soak PASS; 6→6, 58→58, 9→9, ws 4,292,608→4,325,376 |
| stubs | 38/38 pass | same 5 + qa_crypto UNAVAILABLE-BY-CONFIG (17 pass) | NOT RUN by design |

- E suites (unmodified, every config): qa_cr002 **126/0**, qa_net_policy 69/0, qa_abi 49/0, qa_crypto 26/0 (stubs 17 + UNAVAILABLE-BY-CONFIG); qa_dll retention 6→6 / 58→58 / 9→9.
- A suites: test_platform 89/0 (debug 92/0), test_net 224/0, test_file 279/0, test_activation 137/0, test_trust_gate 20/0, test_longpath 60/0.
- New markers (gated in CI): `atomic_temp_scheme=checked leftover=0 planted_seen=1`; `partial_preserved=checked cases=20 kept=20` (Windows: the https case is not a refusal while authorized, so 10 kinds × 2); `reader_share_delete=checked replace=BBF_OK chunks=4 mixed=0`.
- Smoke: `contract=1.3.0 … source=e8a58a4f5db5…`, `network access: none`, `launcher_exit=3`.
- Imports: `blueberry.exe` KERNEL32, api-ms-win-crt-*, bcrypt; `winhttp_import=absent` in this tree (no production network call linked until D integrates). Allow-list behaviour checked locally with the exact CI expression: `{KERNEL32, WINHTTP}` accepted; `{WINHTTP, WININET}` and `{winhttp, CRYPT32}` rejected. Positive WINHTTP evidence is D's run 48115917902 (`blueberry.exe` imports `WINHTTP.dll`).
- Artifacts (unsigned, NOT A RELEASE): release `blueberry-ph02-win64-e8a58a4f5db5` 16209289660 sha256:26d55916ffc390558e6035c21b60b1ed31a26c4f7ad48f5806950476160467cb; evidence debug-asserts 16209229864 sha256:00eff8b2…e163c8; stubs 16211092977 sha256:6275cf59…ba8e97.
- Local cheap check (zig cc 0.17.1, linux-arm64, `-mcpu=generic`; not Windows evidence): release 39 tests, 34 pass + 5 skipped; F-35 regression run against the 2baa1ed `bbf_net.c` reports the partial truncated (`len=0`), i.e. the test detects the original defect.

### Contract-only (no implementation in the core tree; nothing calls them)
`bbf_pkgreg_commit_ex`, `bbf_pkgreg_installed`, `bbf_pkgreg_membership_json`, `bbf_pkgreg_installed_change` (C);
`bbf_pin_add_verified`, pin-list key `installed` (C); `bbf_pkg_bind_storage`, `bbf_pkg_reconcile_pins`,
`bbf_pkg_registry_restore` (D); `bbf_update_resume_restore` (D). Composition plan (CR-003 §6) specified, not wired.

### Not verified / limits
- No C/D implementation of the new interfaces exists, so S1–S18 are a required matrix for C/D/E, not results.
- F-36: static correction; the remaining handle-value-reuse window is recorded (async WinHTTP = later CR).
- F-37 fallback path (`MoveFileExW` when FileRenameInfoEx is unsupported) is not exercised on NTFS CI.
- TD-F32/F-33, F-30 live revocation, cloud placeholders, PW-03 non-elevated: unchanged, NOT RUN / OPEN.

### Exact commands
CI: `POST /actions/workflows/phase02-build.yml/dispatches {"ref":"phase02/core-final","inputs":{"ref":"<sha>","heavy":"true"}}`.
Local: `cmake -S . -B b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON && cmake --build b && ctest --test-dir b -LE heavy`.

### Next action
STOP. Independent E review of `e8a58a4f5db57f64e88eae136fe70cff185d53a7` (CR-003 §10). Then C and D adopt per CR-003 §7;
A wires §6 and removes the Lucide lock/notice entries only after those are integrated and on owner instruction. PR #14,
#15, #16 and #26 are not merged by A.

### CR-003 r2 (2026-12-09) — text-only correction after E NO-GO as written
- Source: `qa/CR003_REVIEW.md` on QA PR #25 @ `cd0027bfc732dbc83ef875a1bb66dd4ac857ed4b` (F-34/F-35/F-37/D-11 accepted, F-36 residual accepted; CR3-01..04 required as text).
- Resolved in header comments (`bbf_pkgreg.h`, `bbf_storage_ext.h`, `bbf_pkg.h`, `bbf_update.h`, `bbf_contract.h` change log) and `contracts/CR-003.md` (§2 schema increment, S19, §3 three-valued verification, §6 quarantine pins, §7 adoption, §11 r2 table).
- No executable code, prototype, struct, status, workflow or test change (comment-stripped header text identical). Tested executable source stays `e8a58a4`; runtime evidence preserved (A 48152665343, E 48156013623); Heavy CI not repeated. r2 verification: header self-containment C99 `-pedantic -Werror` and C++11 compile of all headers (zig cc 0.17.1, windows-gnu + linux targets).
- Next: E re-review of the r2 text only. No merge.

### Integration checkpoint (2026-12-09) — CR-003 r2 ACCEPTED, v1.3.0 frozen
- Owner-authorized: PR #26 @ `514ca1f` merged into `phase02/integration` (merge `b4bfb861f4d9ee16937ecd70570faf16230b6621`, parents `2baa1ed` + `514ca1f`), then QA PR #25 @ `ca81fb1` (merge `f3d7ab4e5f719333048a5f0e8c4b2bb66979702b`, parents `b4bfb86` + `ca81fb1`). PR #25 verified QA-only (15 files under tests/acceptance, qa/, agents/E-QA).
- This docs commit: CR-003 ACCEPTED + frozen, CR3-05 §3 cell fix (header unchanged, authoritative), contracts README, DEC-022 ACCEPTED.
- Verification: one standard (non-heavy) Windows matrix on this integration checkpoint; Heavy acceptance deferred to the combined implementation at G3.
- PRs #14/#15/#16 not merged. No main merge, release or Phase 03. All open findings and conditions preserved (CR-003 §11.1).
