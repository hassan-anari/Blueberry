# Gate register — Phase 01R-A

Status values: **PASS** (evidence in CI or measured), **OPEN** (decision/verification outstanding, does not block feasibility),
**BLOCKED** (could not be executed; reason given), **NOT RUN** (not attempted in this phase).

| ID | Gate | Status | Evidence / reason | Owner of next step |
|---|---|---|---|---|
| G-01 | Windows x64 build of C99 host + Rust/C engine plugins + CUI lab in GitHub Actions | see PR / §CI | workflow `.github/workflows/phase01r-a-persian-asr.yml`, job "Windows x64 build" | — |
| G-02 | Portable artifact runs without dev tools (no MSYS2/MinGW DLL dependency) | see PR | CI "Dependency check" step (ldd over every exe/dll) | — |
| G-03 | Synthetic contract tests (32) on Windows | see PR | `evidence/bb_asr_tests.txt` in build evidence artifact | — |
| G-04 | Real pack download → verify → remove → offline import on Windows | see PR | CI pack lifecycle step | — |
| G-05 | Offline inference after install (firewall-blocked bbasr.exe) | see PR | CI bench jobs tinyasr / tract | — |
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
| T-01 | Word timestamps vs forced alignment (MMS-FA, machine reference) | see TIMESTAMP_VALIDATION | CI `align` job + report job | — |
| T-02 | Word timestamps vs **human** word annotation | NOT RUN | no rights-cleared Persian corpus with human word boundaries available | owner / annotation effort |
| T-03 | tract-ctc constant word-onset delay (~+0.28 s) needs a held-out calibration before subtitle use | OPEN | TIMESTAMP_VALIDATION | Phase 02 if tract is used |
| O-01 | **Owner recordings (own speech, colloquial, long-form, names/prices)** | **NOT RUN** | requires owner; workflow in WINDOWS_VALIDATION_GUIDE §5 | owner |
| O-02 | **Owner hardware performance** (RTF, memory on owner PC) | **NOT RUN** | CI VM numbers only | owner |
| O-03 | Lab interactive use on a physical Windows desktop (DPI, fonts, IME, file dialogs) | NOT RUN | CI runs the lab only headless (`--auto`, software renderer) | owner |
| X-01 | GPU execution | NOT RUN (out of scope, CPU first) | — | — |
| X-02 | Code signing of the artifact | NOT RUN | unsigned feasibility build | Phase 02 |
| X-03 | Production package manager (signed catalog, resume, mirrors) | NOT RUN (out of scope) | LANGUAGE_PACK_CONTRACT §5 | Phase 02 |
