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
