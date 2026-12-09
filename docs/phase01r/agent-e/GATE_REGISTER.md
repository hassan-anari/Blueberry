# Gate Register — Phase 01R-E

Final acceptance run: **https://github.com/hassan-anari/Blueberry/actions/runs/47669960365** — tested source **4901a42b67a12a98b3a374ea7790b4f0f55b6b84** (`tested_source_sha.txt`). Later commits on the branch are documentation/evidence only (no file under `spikes/unified_foundation/` or the workflow changed after 4901a42; verify with `git diff --stat 4901a42 HEAD`).

Status terms: PASS (executed, evidence attached) · FAIL · PARTIAL · NOT RUN (not executed) · OPEN (known gap needing future work/decision).

## Windows CI gates (authoritative)
| Gate | Job / step | Outcome | Evidence |
|---|---|---|---|
| G-BUILD | build: compile core, CLI, Lab, ASR + Director adapters (MinGW-w64 UCRT GCC, Release) | PASS | job 146146572452 |
| G-INTEROP | Ed25519 bbf_pack/Monocypher ↔ OpenSSL 4.1.0 both directions, tamper rejected | PASS (4 signed, 4 verified) | `build/ed25519_interop.txt` |
| G-SYN | synthetic suite, build job | PASS 25/0 | `build/selftest_windows.jsonl` |
| G-UI | headless UI suite (29 checks incl. strict word selection, multiline, timeline undo, calendar views, DPI) | PASS 29/0, exit 0 | `build/ui_results.jsonl` |
| G-CLEAN | extracted core ZIP, Windows-only PATH: diag, 10 s idle, UI suite (exit code and rows now gate) | PASS (UI 29/0) | `build/core_clean_*` |
| G-CLOSURE | DLL imports are system DLLs or staged package DLLs (build + full) | PASS | `dll_closure_*.txt` |
| G-E2E1 | real-engine e2e phase 1 E01–E09 (exit code + JSONL summary + required ids) | PASS 9/0 | `integration/e2e_phase1.*` |
| G-E2E2 | phase 2 E10, new process, offline, phase-1 marker | PASS 1/0 | `integration/e2e_phase2.*` |
| G-SYN-FULL | synthetic with real module packages present | PASS 25/0 | `integration/selftest_windows_full.jsonl` |
| G-DIR-NEWER | newer Director bbb9a9d: A/B/C verdict (now part of the integration gate) | PASS | `integration/director_newer.txt` |
| G-LAB | extracted Integration Lab: files present, SHA256SUMS 144/144, catalogue usable, packages install, model missing → clean rollback, `fetch_models.ps1` import → install, e2e phase 1+2 from extracted binaries | PASS (9/0, 1/0) | `integration/lab_*` |
| G-NATIVE (non-gating investigation) | real Win32 window starts, UIA tree, WM_CLOSE | window created, UIA: 1 Window element, **0 descendants**, closed with exit 0 | `build/native_window_investigation.json` |

## Requirement register
| Requirement | Status | Note |
|---|---|---|
| E04 crash root cause established | PASS | reproduced (`e04_repro/`), fixed, T25 |
| Lifecycle contract A/B/C/D consistent across registry, ABI, UI, tests | PASS | `bbf_registry.h`, NATIVE_MODULE_ABI §5, Lab, T25, E04 |
| Real Persian transcription WAV + MP4, native timestamps, CER < 0.35 | PASS | CER 0.075, 13 native words |
| Shared minimal FFmpeg for ASR, no 81 MB pack | PASS | E04 |
| Safe model/module unload, engine DLL unmapped | PASS | E04, E07 |
| Template fixture + static ASS + local MP4 export | PASS | E05 |
| Director render/edit/save/unload; ABI boundary preserved | PASS | E06, G-DIR-NEWER |
| Module switching, idle, missing package protection | PASS | E07–E09 |
| Offline reopen of persisted project | PASS | E10 |
| Package security regressions (signatures, trust classes, tamper, unknown root, UNC/device paths, DLL search policy, transactions, rollback, dependencies, pins, loaded-package protection) | PASS | T02–T10, T19, interop, E09 |
| Atomic outbox, UTC/timezone boundary, loopback-only HTTP | PASS | T22, T23, T24 |
| Portable artifacts published with SHA-256 | PASS | see PR #9 / HANDOFF |
| Resource measurements and classification | PASS (indicative) | PERFORMANCE_REPORT |
| 19 reports | PASS | this folder |
| Physical keyboard / real IME composition | NOT RUN | owner checks O-1, O-2 |
| Screen-reader accessibility | OPEN | UIA shows no descendants; ADR-E07 |
| IME inline composition drawing | OPEN | CUI limitation |
| Per-monitor DPI change, multi-monitor | NOT RUN | O-4 |
| GPU presentation, hardware H.264 encoders | NOT RUN | O-5, O-6 |
| Power loss, disk full | NOT RUN | O-9 |
| Representative Persian corpus | NOT RUN here | PR #7 owns the benchmark |
| Production HTTPS transport, signing key custody/revocation (G-PKG-PROD) | OPEN | ADR-E06/E09 |
| Post-unload private-bytes retention proven as allocator behaviour | OPEN | heap profiling (R8) |
| Out-of-process module isolation | OPEN (not planned) | owner decision |
| Code signing of EXE/DLL | OPEN | O-8 |

## Superseded runs (for traceability)
47659556266 (bd58453): E04 crash, exit 139. 47668657471 (c2bf0a9): E01–E10 PASS but gate red on two harness defects (metric truncation, SHA256SUMS parsing). 47669882148 (07d8e2d): cancelled by me, superseded by 4901a42.
