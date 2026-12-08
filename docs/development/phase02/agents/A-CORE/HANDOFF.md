# A-CORE handoff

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
