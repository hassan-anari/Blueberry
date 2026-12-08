# tests/acceptance — E-QA independent acceptance suite (Phase 02)

Owner: E-QA (OWNERSHIP.md). A-CORE does not write here; QA test code is reviewed by A before any merge.
Written only against the published contract headers `include/bbf/*.h` (contract v1.0.0); no production code is
modified and no private header is used.

## Outcomes (one per check, printed as `[TAG] suite/ID: ...`, then `QA-SUMMARY`)
| Tag | Meaning | Exit |
|---|---|---|
| PASS | behaviour verified against the contract | 0 if every check passes |
| FAIL | implemented behaviour contradicts the contract (real defect or open G0 finding) | 1 |
| BLOCKED | service returns `BBF_E_NOT_IMPLEMENTED`, or a fail-closed stub makes the check undecidable; nothing claimed | 79 |
| OPEN | contract undecided for this behaviour; finding id named; observed behaviour printed | 79 |

CTest maps exit 79 to **Skipped** (`SKIP_RETURN_CODE 79`), never Passed. 77 is avoided (reserved by `bbf_crash_point`).

**Outcomes:** PASS, FAIL, BLOCKED (service not implemented), OPEN (contract decision pending), UNAVAILABLE-BY-CONFIG (the CMake configuration deliberately excludes the implementation, e.g. Ed25519 in the stub build; never converted by strict mode). Any FAIL → exit 1; otherwise BLOCKED/OPEN/UNAVAILABLE → exit 79 (CTest Skipped).

**Strict mode** (`QA_STRICT`, set by CMake per suite once that suite's real implementation file is in the tree:
`src/platform/bbf_threads.c` → crypto/platform, `src/core/bbf_jobs.c` → jobs, `src/core/bbf_host.c` → host/dll):
any BLOCKED check becomes a FAIL, so a delivered service cannot regress into a silent CTest skip. Configuration-aware strictness (CR-001): `qa_storage`/`qa_settings` when `BB_STORAGE_REAL`, `qa_packages` when `BB_PACKAGES_REAL`, `qa_ui` when `BB_UI_NATIVE`. `qa_crypto` Ed25519 follows the build configuration (E-REQ-A2-01): with the Monocypher target every RFC 8032 vector is mandatory and NOT_IMPLEMENTED is a FAIL; without it Ed25519 must be exactly NOT_IMPLEMENTED and the vectors are UNAVAILABLE-BY-CONFIG. Suites for contract v1.1.0 report UNAVAILABLE-BY-CONFIG on a v1.0.0 tree.
A gate check (`*-01`) that is BLOCKED skips its dependent checks and names them.

## Suites
| Test | Area | Backlog / findings |
|---|---|---|
| `qa_abi` | status freeze, ABI 1 layout, negotiation, cap tables, allocator, errors, build identity, SemVer | TB-003, F-07, F-08 |
| `qa_crypto` | SHA-256 vectors/streaming/file, Ed25519 RFC 8032 + tamper/non-canonical, CSPRNG, UUID, hex | TB-005 |
| `qa_net_policy` | URL policy, transport registration, no implicit network | F-02, local-first |
| `qa_platform` | main thread, threads/cond (no spin), UTF-8 FS, atomic write, disk-full fault, roots, dl, stats | TB-004/006/007 |
| `qa_jobs` | completion/publication, cancel, timeouts, bounded queue, event wait without spin, shutdown, race | TB-004 |
| `qa_host` | E fixture module: lazy load, require, unload contract A–D, TIMEOUT keeps loaded, dependents, trust gate, 200 cycles | TB-004/007 |
| `qa_dll` | real DLL through `bbf_host` with an E trust gate: gate refusal/missing path/id mismatch all unmapped, retry, require across the boundary, non-cooperative TIMEOUT keeps the binary mapped, drained unload unmaps, 150-cycle retention, thread-affinity assert (child process, assert builds) | TB-003/004/007, F-03, BB-CORE-018 |
| `qa_jobs_list` | contract v1.1.0 `bbf_jobs_list`: arguments, header negotiation, caller stride, order, states/results, history bound after release, concurrent snapshot consistency, total beyond 1024 live jobs | CR-001 item 2, B REQ-2 |
| `qa_version` | contract v1.1.0 strict SemVer: validity, section 11 precedence, total order, F-08 identity, overflow, build metadata, constraint fail-closed, pre-release admission, downgrade guard | CR-001 item 4, F-08 |
| `qa_storage_mp` | two-process restore/downgrade exclusion (contract v1.1.0 r3 F-18.3): BUSY while another process or this process holds the workspace, nothing changed, crashed holder released by the OS, restore succeeds after release. Runs against the implementation only when `src/storage` defines `bbf_store_restore`; otherwise BLOCKED "pending implementation acceptance" (never PASS) | CR-001 r3, C milestone |
| `qa_storage` | workspace/brand isolation, forged scope, revisions/conflict, tx, outbox atomicity, persistence | F03, BB-CORE-006/007/008 |
| `qa_settings` | defaults/fallback, independent palettes, persistence, corrupt file not overwritten | SET-01 |
| `qa_packages` | kind→class, path predicate, 13 hostile ZIPs, empty trust store, unsigned import, catalogue policy | TB-005, F-04 |
| `qa_ui` | 46+11 route IDs and routes vs frozen map, disabled/external, frozen JSON hash | BB-CORE-005 |
| `qa_app` | headless start/stop, truthful status, no network at launch, 50 cycles | BB-CORE-001/008, D02 |

Not automated here (manual / native G2 / owner physical): visual comparison with canonical PNGs, IME/UIA/Narrator,
DPI/min size, keyboard, clean-machine launch, signing, OS minimum.

## Fixtures (E-authored, never shipped)
- `qa_routes_expected.h` ← `tools/gen_expected_routes.py <repo>` from the frozen routing JSON (hash re-checked by `qa_ui`).
- `qa_zip_fixtures.h` ← `tools/gen_zip_fixtures.py <repo>` (deterministic hostile/benign archives, no keys).
- `qa_host.c` contains the `qa.echo` / `qa.dep` builtin module fixtures.

## Run
```
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build -L acceptance --output-on-failure
./build/tests/acceptance/qa_storage        # one suite, full per-check output
```

## QA-side fixes (documented)
- 2026-12-08 (A1 review): `qa_host`/`qa_dll` now initialise `bbf_mod_info` {abi,size} as `bbf_contract.h` requires (v1 left it uninitialised; the implementation correctly returned INCOMPATIBLE). `HST-18` accepts refusal of an incompatible builtin at declare time (contract does not fix where). `qa_platform` DISK-02 is not applicable when fault injection is compiled out; FI-01 verifies the hooks refuse.
- 2026-12-08 (A1 review, Windows run 47959636821): test-side file helpers used narrow `fopen()`, which on Windows uses the ANSI code page, so `crypto/SHA-06` wrote its Persian-named fixture under a different name (false FAIL) and `platform/FS-06` could not see a `.tmp` residue under a Persian directory (would-be false PASS). Helpers now convert UTF-8 to UTF-16 (`qa_fopen` → `_wfopen`).
- 2026-12-08 (A2 review): `qa_storage` OUT-01..OUT-04 and PER-02 counted outbox entries by the key `"op_id"`, which `bbf_storage.h` does not specify (C emits `"op"`); entries are now counted structurally. OUT-03 reused the `op` buffer as the out parameter of the deliberately failing update, so a cleared buffer made `strstr(j, "")` match (false FAIL); it now uses its own buffer and requires a non-empty id. `qa_crypto` Ed25519 handling follows the build configuration (E-REQ-A2-01, above).
- 2026-12-08 (A2 review, push run 47974644448 on integration v1.0.0): `qa_net_policy` F09-01 asserted the v1.1.0 mapped-drive rule on a v1.0.0 tree (false FAIL); F09-01..03 are now UNAVAILABLE-BY-CONFIG below contract 1.1.0.
- 2026-12-08 (A2 delta review, CR-001 r3): `qa_version` asserts the r3 range grammar (NULL/empty/whitespace/empty-alternative/malformed ranges invalid and matching nothing), the single pre-release admission rule, partial caret/tilde bounds, and package identity (`bbf_version_package_valid`, `bbf_version_identical`). `qa_settings` implements E-REQ-A2-02: stored → `fell_back` 0, first run or no saved appearance → 1, corrupt-file recovery → 2 (1 on v1.0.0 trees), and an explicit save after recovery → 0. `qa_net_policy` F14-01..F14-18: network-targeted symlinks, junctions crafted with `FSCTL_SET_REPARSE_POINT` (including lower-case and `Global` NT prefixes), file symlinks, chains, loops, depth > 16, links into a mapped drive, and no false positives on local links or junctions. `qa_jobs_list` JL-12 (concurrent readers while more than 1024 jobs drain) and JL-13 (a snapshot outlives the pool). New `qa_storage_mp` (above).
- 2026-12-08 (A2 F-21 delta review, CR-001 r4): `qa_net_policy` F14-19..F14-29. Junctions crafted in unsupported namespaces (mixed-case `UnC`, `GLOBAL??`, `gLoBaLrOoT`, `pipe`, a malformed `Volume{}`, `Device`) must be refused. A local `Volume{GUID}` (upper or lower case) must be allowed and walked, and a volume-GUID path that reaches a symlink to UNC must be refused. A drive-relative symlink target must be handled, and a lower-case drive junction allowed.
- 2026-12-08 (F-23 and the F14-28 tightening, E-QA):
  - `qa_storage_mp.c`: `rel[]` is widened from 700 to 720 in `child_hold` and `main`. `ready[700]` + ".release" + NUL needs up to 708 bytes, so GCC `-Werror=format-truncation` fired at line 90 once `QA_HAVE_STORAGE_EXT=1`. This was a QA defect (F-23, reported by C, evidence branch `phase02/storage-evidence@9dd9d9e`). No assertion or logic changed, and `-Werror` is kept.
  - `qa_net_policy` F14-28 is tightened. The r4 case let CreateSymbolicLinkW normalise "d:" into an absolute target and accepted OK or FORBIDDEN, so it proved nothing.
    - It now writes raw IO_REPARSE_TAG_SYMLINK data with SYMLINK_FLAG_RELATIVE (`qa_raw_symlink`) and requires `BBF_E_FORBIDDEN` for four targets: drive-relative `C:Windows` (F14-28), root-relative `\Windows` (F14-28b), stream syntax `sub:stream` (F14-28c), and UNC with the relative flag (F14-28d).
    - If the reparse data cannot be written, the case reports BLOCKED, never PASS.
- 2026-12-08 (CR-002 review, contract v1.2.0): new suite `qa_cr002`. It is built against the implementation only when `include/bbf/bbf_net.h` exists; otherwise it reports UNAVAILABLE-BY-CONFIG. It is strict when `src/platform/bbf_net.c` is present. It runs against an in-process loopback HTTP fixture only; no live endpoint is contacted. Coverage:
  - **Network authorization:** NA-01..10 deny-by-default and revocation for later requests. NA-11 and NA-12 are observations of revocation while a request is in flight.
  - **Bounds:** NB-01..07.
  - **Redirect policy:** NR-01..10.
  - **Status mapping:** NS-01..04.
  - **Cancellation and timeout:** NT-01 and NT-02.
  - **Resume integrity:** NM-01..04.
  - **Header injection:** NH-01.
  - **Link at the download destination:** NF-01.
  - **bbf_file:** FL-01..15. FL-11 (hard link) is an observation.
  - **Activation record:** AC-01..17. AC-15 (duplicate key) is an observation.
  - **Trust gate:** TG-01.
- 2026-12-08 (package acceptance, D PR #16): the PKG-10 and PKG-11 placeholders are replaced with independent tests.
  - **`qa_packages` PKG-10a..c**, run against the production library through bbf_app:
    - runtime trust insertion is refused for a test-* key and for any root, and the key count stays 0;
    - a package correctly signed by a fixture key is UNTRUSTED. This uses E-built signing through `qa_pkg_sign.h`, Monocypher and miniz, and is built only when those dependencies exist.
  - **`qa_pkg_isolation` (PKG-10d):** a CMake string probe. The fixture-trust markers must be present in `bb_packages_testtrust` (positive control) and absent from `bb_packages` and `blueberry`.
  - **`qa_packages_signed` (PKG-11 → PKS-01..19):** links D's test-only `bb_packages_testtrust` and never bbf_app. Coverage:
    - E-signed install;
    - tampering: manifest, archive, cross-domain signature, missing signature;
    - unknown signer, wrong-class key, executable in a data package;
    - update, downgrade floor, replay, rollback, on-disk payload tamper;
    - crash recovery at `pkg.install.staged`, `moved` and `committed`, through `BBF_CRASH_AT` in a child process.
  - Production network, signing custody (DEC-009) and clean-machine update evidence stay out of scope; these are fixture results only.
- 2026-12-08: qa_cr002 NT-02 QA defect fixed. The case required a non-empty partial file at cancellation, but how many bytes arrive within 300 ms is a timing property of the fixture, not a contract rule. Windows release run 48079313571 cancelled before the first chunk arrived. The case now requires CANCELLED within 0.5 s and a partial file that exists and is shorter than the full body.
- 2026-12-08 (CR-002 regression acceptance, after CR-002-NO-GO on PR #21 @ 3c2f22c): `qa_cr002` cases for F-24..F-32.
  - **F-24** NH-01..06: CR/LF, bare LF, bare CR, 0x01 and 0x7F in `accept` / `if_none_match` are refused before any connection and nothing is injected; NH-07 positive control (valid values incl. HTAB still sent); NH-08 over-length value is an observation.
  - **F-25** SRC-01 (static): every `WinHttpSetOption`, `WinHttpAddRequestHeaders` and `WinHttpSetTimeouts` result in `bbf_net_winhttp.c` is checked.
  - **F-26** FL-11 / FL-11b (TRUNCATE / APPEND through a hard link refused, other file untouched), NF-02 / NF-03 (download and resume onto a hard-linked `.part`).
  - **F-27** NA-11 is now an assertion (no redirect hop after revocation); NA-12 stays an observation (recommendation).
  - **F-28** AC-15 is now an assertion; AC-15b/c add duplicate `schema` and `pending`.
  - **F-29** PW-01 (live, positive control), PW-02 (nonexistent pid), PW-03 (live process that cannot be opened is never "exited"); SRC-02 (static: only `ERROR_INVALID_PARAMETER` means exited).
  - **F-30 / F-31 / F-32**: observations only (revocation checking, adapter ceiling, post-open locality check). Never PASS/FAIL.
  - Status codes are not pinned where the contract revision has not fixed them: cases require refusal plus the observable safety property and print the status.
- 2026-12-08 (CR-002 r2 review, PR #21 @ 78780ce): `qa_cr002` adds r2 cases, built only when the r2 symbols exist (`BBF_NET_GET_MAX`; otherwise R2-00 FAIL):
  - **F-27 refinements:** NA-13 (a request started under a new grant succeeds), NA-14 (revoke then re-grant mid-request never revives it), NA-15 (grant while authorized never aborts), NA-16 (24 revoke/cancel points; only OK/FORBIDDEN/CANCELLED).
  - **F-31:** NB-08/09 (16 MiB `bbf_net_get` ceiling), NB-10 (adapter refuses a 3 GB Content-Length, 2 GiB ceiling), NB-11/12 (exact-size streaming bound). NH-09 is an observation (is a partial file truncated before a refused header?).
  - **REQ-6:** JC-01..09 (`bbf_jobs_cancel_id`: ARG/NOT_FOUND, queued never runs, idempotent, non-blocking, terminal STATE, release, 500-job lifetime race).
  - **REQ-7:** PR-01..06 (`bbf_path_check_local` status identical to `bbf_path_is_local` over a 17-path corpus, reason LOCAL iff OK, NETWORK/INVALID/DEVICE, names). ONLINE_ONLY / CLOUD_PROVIDER are NOT RUN.
  - **CR-C-05:** LP-01..09 (Persian long paths beyond MAX_PATH: mkdirs, atomic write/read, sha256, bbf_file, is_local walk, rename/remove, `..` normalisation; long UNC and `\\?\UNC\` still refused), SV-01 (sharing violation gives BUSY in read_file, sha256_file and bbf_file), AW-01..03 (atomic write over a hard-linked destination, planted `<path>.tmp` untouched, no temporary file left), F-34 observation (temporary name).
  - **QA fix:** SIGPIPE is ignored on POSIX (the fixture writes to peers that hang up on purpose; A reported Linux runs dying).
