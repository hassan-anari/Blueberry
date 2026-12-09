Blueberry ASR Lab - Phase 01R-A (Persian ASR engine selection spike)
=====================================================================
Unsigned portable feasibility build for Windows 10/11 x64. NOT a product build.
No development tools, Python, browser or installer are needed. No model weights are
included: models are separate packs downloaded from their upstream source (or imported
from a local folder) and verified by SHA-256 before use.

Folder layout
  bb_asr_lab.exe     minimal CUI lab (open audio/video, pick model, run, compare, export)
  bbasr.exe          command-line runner (same C API; used by the benchmarks)
  bb_asr_tests.exe   synthetic contract tests (fake engine, no speech)
  engines\           engine plugins: tinyasr, tract-ctc, vosk, whisper.cpp (DLLs)
  catalog.json       pack catalog: URLs, sizes, SHA-256, licences, capabilities
  packs\             installed model / runtime / media packs (empty in the zip)
  fonts\, licenses\  Vazirmatn + Inter (SIL OFL 1.1), third-party licences
  SHA256SUMS.txt     checksum of every file in this folder

Quick start (double-click the .cmd files, or run from a terminal in this folder)
  1. run_install_recommended.cmd   downloads the recommended Persian pack(s) + FFmpeg media pack
  2. run_lab.cmd                   starts the lab; File > Open audio/video, choose a model, Run
  3. run_compare.cmd FILE [REF.txt] transcribes FILE with every installed Persian model one after
                                    another and writes TXT/SRT/JSON per model to .\out\ ;
                                    WER/CER are only printed when REF.txt (reference text) is given
  4. run_tests.cmd                 synthetic self-test

Model packs (command line)
  bbasr packs catalog                 list all packs with size and licence
  bbasr packs install <ID>            download from upstream + verify SHA-256
  bbasr packs import <ID> <FOLDER>    install from files you already downloaded (no network);
                                      the files must have the exact names/SHA-256 in catalog.json
  bbasr packs verify <ID>             re-check every installed file
  bbasr packs remove <ID>             delete the pack
  After installation everything runs offline.

Licences of model packs differ (GPL-3.0 tinyasr / Shenava TZF, Apache-2.0 per card for the
Shenava tract ONNX graphs, Apache-2.0 Vosk, MIT whisper.cpp ggml). See catalog.json and
docs/phase01r/agent-a/MODEL_INVENTORY.md in the repository. Packs are fetched from upstream;
Blueberry does not redistribute them.

Owner hardware results are NOT RUN until the owner runs run_compare.cmd on their own machine.
