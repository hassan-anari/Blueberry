# Feasibility Report — Phase 01R-E Unified Native Foundation

**Verdict: FEASIBLE for the Phase 02 foundation, with the OPEN items below.** This is a feasibility result, not release approval (AGENTS.md).

Final acceptance: Windows x64 CI run https://github.com/hassan-anari/Blueberry/actions/runs/47669960365 on source `4901a42b67a12a98b3a374ea7790b4f0f55b6b84` — build gate PASS, integration gate PASS (`e2e1=success e2e2=success synthetic=success director_newer=success lab_extracted=success`).

## Question and answer
*Can one lightweight C99/CUI Windows host combine the frozen media (PR #4), Persian ASR (PR #7) and Director (PR #6) engines as optional, signed, lazily loaded packages around one project model, with safe unload, offline persistence and Persian UI editing?*

Yes, demonstrated end to end on Windows with the real engines:
- **Lightweight core**: starts in ~10 ms, 7.2 MB WS, 13 DLLs, no optional engine mapped; the core-only ZIP (3.35 MB, 14.4 MB installed) runs in a clean environment.
- **Optional packages**: media, ASR engine/module/model, Director, template, font and assets install from a signed catalogue in dependency order; installing loads nothing.
- **Real work**: Persian transcription of WAV (0.24 s for 9.5 s, CER 0.075, native word timestamps) and MP4 through the shared minimal FFmpeg; MP4 export with Persian subtitles (1.24 s); Director render/edit/save (28 ms render).
- **Lifecycle**: modules load in 1–17 ms and unload in < 10 ms with DLLs unmapped; 10 switching cycles keep threads, handles and DLL counts constant; idle CPU 0.
- **Persistence**: a new offline process reopens the project with its transcription, caption, template pin, scene and export.
- **Security**: signature classes, tamper/untrusted/hostile-archive rejection, OpenSSL interop, DLL search policy, loopback-only HTTP.
- **UI**: 29 headless interaction checks (Persian RTL editing incl. exact word selection, ZWNJ, multiline; Kanban; Jalali calendar; timeline; virtual lists; DPI) pass in the build tree and in the extracted clean ZIP; a real Win32 window starts and closes cleanly.

## What pass 3 changed
The previous blocker (E04, exit 139) was a test that used the destructive cancel-and-unload as a busy probe, followed by a wait on a NULL job; confirmed by reproduction. The lifecycle contract is now explicit (normal completion / explicit cancel / non-destructive check / cancel-and-unload), the job API is NULL-safe and synchronised, and a deterministic test (T25) guards it. Four UI assertions that could never fail were made strict. CI gates were tightened (newer-Director and extracted-Lab tests in the integration gate, clean-environment UI propagated, JSONL summaries required, artifacts required). Details: HANDOFF.md, MODULE_INTEGRATION_REPORT.md, GATE_REGISTER.md.

## Open / not run (explicit)
Screen-reader accessibility (OPEN), inline IME composition (OPEN), physical keyboard and real IME (NOT RUN), per-monitor DPI changes (NOT RUN), GPU presentation and hardware encoders (NOT RUN), power loss/disk full (NOT RUN), representative ASR corpus (PR #7), production HTTPS and signing infrastructure (OPEN), proof that post-unload private-byte retention is allocator behaviour (OPEN), code signing (OPEN). Owner checks: WINDOWS_VALIDATION_GUIDE.md.

## Report index
UNIFIED_ARCHITECTURE · NATIVE_MODULE_ABI · PACKAGE_MANIFEST_SPECIFICATION · PACKAGE_LIFECYCLE_REPORT · SHARED_DEPENDENCY_INVENTORY · PROJECT_DATA_MODEL · STORAGE_ARCHITECTURE · PERSISTENCE_RECOVERY_REPORT · OFFLINE_SYNC_CONTRACT · MODULE_INTEGRATION_REPORT · CUI_COMPONENT_FEASIBILITY · PERSIAN_TEXT_EDITING_REPORT · UI_ACCESSIBILITY_DPI_REPORT · PERFORMANCE_REPORT · WINDOWS_VALIDATION_GUIDE · ADR_PROPOSALS · GATE_REGISTER · PHASE02_FOUNDATION_RECOMMENDATIONS · HANDOFF
