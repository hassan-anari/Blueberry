# Gate register — Phase 01R-A

Status values: **PASS** (evidence in CI or measured), **OPEN** (decision/verification outstanding, does not block feasibility),
**BLOCKED** (could not be executed; reason given), **NOT RUN** (not attempted in this phase).

| ID | Gate | Status | Evidence / reason | Owner of next step |
|---|---|---|---|---|
| G-01 | Windows x64 build of C99 host + Rust/C engine plugins + CUI lab in GitHub Actions | PASS | run 47573513113 @ `6150097` job "Windows x64 build"; artifact id 15955227080, zip SHA-256 `663b3ea9575b5b108b8077ce8512de84d0c3ea14f2ac6855a2698579f790df73`; final-head build: FINAL_BUILD | — |
| G-02 | Portable artifact runs without dev tools (no MSYS2/MinGW DLL dependency) | PASS (CI) | CI "Dependency check" step (ldd over every exe/dll) | — |
| G-03 | Synthetic contract tests (32) on Windows | PASS 32/32 | `evidence/bb_asr_tests.txt` in build evidence artifact | — |
| G-04 | Real pack download → verify → remove → offline import on Windows | PASS | CI pack lifecycle step | — |
| G-05 | Offline inference after install (firewall-blocked bbasr.exe) | PASS (tinyasr, run 47573513113; tract INT4: PASS, RTF 0.106, load 20.6 s) | `evidence/offline_tinyasr.txt`: 16.9 s FLEURS dev clip transcribed, RTF 0.022, network blocked | — |
| G-06 | Native execution of the exact Rizeh v1.0 tract INT4 graph | PASS | tract-ctc plugin; Linux aarch64 local + Windows CI bench | — |
| L-01 | **tract model licence history & commercial distribution** — card Apache-2.0 since 2026-08-03 (d0b1f55), CC-BY-NC-4.0 before (b343d3f); parent model's training-data rights (visualears corpora, FLEURS) unverified | OPEN | MODEL_INVENTORY §1/§3 | owner / legal; contact model author |
| L-02 | tinyasr and Shenava TZF weights are **GPL-3.0-or-later** (code and weights) → application linking the tinyasr plugin is GPL-compatible open source only; the plugin is loaded as a separate DLL but this is not assumed to avoid copyleft | OPEN | upstream LICENSE / cards | owner (Blueberry licence choice) |
| L-03 | Vosk small-fa, whisper.cpp ggml: Apache-2.0 / MIT | PASS (recorded) | catalog.json | — |
| L-04 | FFmpeg LGPL media pack (BtbN autobuild 2026-12-03; autobuild assets are rotated upstream → pin may disappear) | OPEN | catalog.json, Phase 01A ADR-A05 | Phase 02 packaging |
| L-05 | MMS-FA aligner weights CC-BY-NC-4.0 — used only in CI to produce reference timings, never distributed | PASS (dev-only) | bench/align_mms.py | — |
| D-01 | **Common Voice mirror provenance**: CV 26 fa test taken from hf `aliyzd95/common_voice_26_0_fa` @ 842a582, not Mozilla's official distribution; content hash pinned, identity with the official release not verified | OPEN | bench/prepare.py, MODEL_INVENTORY §4 | verify against Mozilla Data Collective download |
| D-02 | **FLEURS training overlap for Rizeh tract (D/E/F)**: parent card lists `fleurs-fa-benchmark` among training data → FLEURS WER of D/E/F may be optimistic. tinyasr/Shenava TZF cards declare no FLEURS use (not independently verifiable) | OPEN (disclosed) | MODEL_INVENTORY §3 | model author |
| D-03 | Colloquial reference (HamBam) is Latin-script transcription → only approximate skeleton CER, no WER | OPEN (limitation) | bench/bb_norm.py | owner recordings (O-01) |
| D-04 | Names / numbers / prices / code-switching: measured only on the FLEURS/CV sentences that contain digits or Latin words; no dedicated rights-cleared corpus | OPEN | PERSIAN_BENCHMARK_REPORT | owner recordings (O-01) |
| T-01 | Word timestamps vs forced alignment (MMS-FA, machine reference) | PASS tinyasr family + Vosk; FAIL Whisper; tract-ctc: FAIL raw (+286 ms bias), conditional after calibration (T-03) | TIMESTAMP_VALIDATION §2/§6; align job run 47573513113 | — |
| T-02 | Word timestamps vs **human** word annotation | NOT RUN | no rights-cleared Persian corpus with human word boundaries available | owner / annotation effort |
| T-03 | tract-ctc constant word-onset delay (~+0.28 s) needs a held-out calibration before subtitle use | OPEN | TIMESTAMP_VALIDATION | Phase 02 if tract is used |
| O-01 | **Owner recordings (own speech, colloquial, long-form, names/prices)** | **NOT RUN** | requires owner; workflow in WINDOWS_VALIDATION_GUIDE §5 | owner |
| O-02 | **Owner hardware performance** (RTF, memory on owner PC) | **NOT RUN** | CI VM numbers only | owner |
| O-03 | Lab interactive use on a physical Windows desktop (DPI, fonts, IME, file dialogs) | NOT RUN | CI runs the lab only headless (`--auto`, software renderer) | owner |
| B-01 | Real-model CPU benchmark, tinyasr en-fa / Shenava v1.5 / v1.6 (10 sets, beam + greedy, 1/2/4 threads) | PASS (66/66 runs rc 0) | run 47573513113 job "Bench tinyasr" (job marked failed only by the probe-print crash below) | — |
| B-02 | Real-model CPU benchmark, Vosk small-fa (10 sets) | PASS (10/10 runs) | job "Bench vosk" (same probe-print crash) | — |
| B-03 | Real-model CPU benchmark, Whisper turbo q5_0 (dev40 + core120 matched; CV/noise/long/HamBam) | dev40/core PASS; rest: WHISPER_B | jobs "Bench whisper_a" (success), "Bench whisper_b" | — |
| B-04 | Real-model CPU benchmark, Rizeh tract INT4 / INT8 / FP32, Pizeh INT4 | PASS (39/39 runs rc 0; job marked failed only by the probe-print crash) | job "Bench tract" | — |
| P-01 | Streaming probe (`bbasr stream`, 60 s file, 320 ms pushes) | PASS tinyasr en-fa + Vosk (run 47573513113); others: PROBE_STATUS | `results/runs/probe__*__stream.json.gz` | — |
| P-02 | Cancellation latency probe (`bbasr cancel-test`, 180 s file) | PROBE_STATUS | run 47573513113 lost it: `run_bench.py` crashed printing Persian text to the cp1252 console after the stream probe; fixed in `8a088a1` (UTF-8 stdout) | — |
| P-03 | ASR Lab end-to-end headless (real model, EN + FA screenshots, TXT/SRT/JSON export) | PROBE_STATUS | skipped in run 47573513113 because the preceding step failed (same crash) | — |
| X-01 | GPU execution | NOT RUN (out of scope, CPU first) | — | — |
| X-02 | Code signing of the artifact | NOT RUN | unsigned feasibility build | Phase 02 |
| X-03 | Production package manager (signed catalog, resume, mirrors) | NOT RUN (out of scope) | LANGUAGE_PACK_CONTRACT §5 | Phase 02 |
