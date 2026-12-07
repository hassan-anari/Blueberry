# Owner scope addendum — 2026-12-05

Status: owner-directed scope clarification; technical selections remain PROPOSED / NOT RUN.
Applies to the Phase 00 v0.1.0 baseline and subsequent phases. Preserve the original feature IDs and frozen baseline; this addendum supersedes conflicting language-scope statements. Reconcile the machine-readable inventory and acceptance criteria during the next baseline revision.

## Owner decisions
- Blueberry is intended to be open source. GPL components are not disqualified by copyleft alone. Select the project's exact compatible license before distribution and retain all source, notice, attribution and model/data obligations. Open source does not imply non-commercial use.
- Persian is the only required operational content language across V1 modules (AI, Discovery, Director, ASR, subtitles, analytics and automation); FA/EN desktop UI remains unchanged. English-only or additional language processing is not a V1 acceptance requirement. Naturally occurring Latin names and loanwords remain relevant quality cases. Future languages and optional module resources are downloadable through a shared package manager.
- Continue building the feasibility baseline. Do not start performance remediation, integration or production development solely because of this document.
- Director Studio must evaluate 3D scene previsualization in Phase 05. No 3D dependency is approved for shipping until practical validation.

## Requirement changes
- BB-SUB-001: local Persian transcription; compare Persian-focused models with the existing Whisper baseline. Multilingual parity deferred.
- BB-SUB-002: Persian default; no mandatory language detection or English transcription for V1. Explicitly identify unsupported inputs.
- BB-SUB-003/004/005/007/008/011/020/021/023: retain timestamp, faithful script-assisted alignment, alternative model, offline install, editing, word highlight, glossary and export requirements.
- BB-SUB-019: translation/bilingual subtitle output deferred as a language-expansion feature; confirm scope separately if requested. Do not remove Unicode text handling.
- G09: choose on Persian quality, timestamp fidelity, CPU throughput, correction effort, peak memory and installed/download footprint, not multilingual coverage.
- G11: check exact component and weight licenses, GPL compatibility and dataset provenance. No non-commercial-only weights for a commercial release without permission.
- See [DIRECTOR_3D_EVALUATION.md](DIRECTOR_3D_EVALUATION.md) and [PERSIAN_ASR_CANDIDATES.md](PERSIAN_ASR_CANDIDATES.md).

## Modular distribution clarification
- See [MODULAR_RUNTIME_AND_LANGUAGE_PACKS.md](MODULAR_RUNTIME_AND_LANGUAGE_PACKS.md) for the owner-directed on-demand architecture across all modules. Phase 02 must define shared package and language contracts; later modules implement them within their assigned scope.
- Tract INT4/INT8 Persian models are approved for feasibility evaluation; do not exclude them from benchmarking solely because commercial distribution permission is unresolved. Record restrictions separately. No commercial redistribution approval is implied.
