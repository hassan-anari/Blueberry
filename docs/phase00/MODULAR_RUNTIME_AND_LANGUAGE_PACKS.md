# Modular runtime and language packs — owner direction, 2026-12-05

Status: product/architecture baseline, implementation NOT STARTED. Persian-first V1, bilingual desktop UI, local-first processing, downloadable optional capabilities. Applies to all modules, not just ASR. No performance remediation or new dependency integration is authorized by this document.

## Language boundaries
- UI locale is independent of content language and installed models. Ship Persian RTL and English LTR with Vazirmatn/Inter and Lucide.
- Persian is the only required operational content language in V1 across AI planning, direction, discovery, transcription, captions, analytics and automation; preserve Unicode and mixed-script names/terms. English UI does not imply English speech recognition.
- Future language support is additive: language registry and language-specific ASR models, normalization, dictionaries, tokenization, evaluation fixtures, prompts and subtitle layout rules where applicable. Use shared engine/runtime when compatible; permit multiple backends. Language packs declare actual supported capabilities; do not imply that installing ASR alone localizes every module.
- Cloud LLM capabilities use separate provider configuration; do not require local model downloads for cloud-only tasks.

## Package model
| Package class | V1 behavior |
|---|---|
| Core | Required lightweight desktop shell, FA/EN UI, project/brand data, workspace, calendar, package manager, shared network/storage/contracts. |
| ASR Persian | Download on demand before first transcription; native runtime, selected verified model, vocabulary and normalization data. Offline after installation. Future language packs optional. |
| Subtitle Studio | Install local media/subtitle processing components as needed; built-in minimal styles and separately downloadable fonts/templates. |
| Director 3D | Optional on-demand engines and low-poly asset packs after Phase 05 validation. Text/shot-list planning remains available without 3D. |
| AI/Discovery/Instagram | Core navigation and lightweight client adapters; server-side services configured independently. No unnecessary local model or runtime download. |
| Acceleration | Optional hardware-specific components only when required; CPU fallback and shared runtime reuse. |
| Video Editor / YouTube / TikTok | Disabled V1 placeholders, no production implementation or bundled dependencies; enable via future compatible releases. |

Package boundaries are proposed logical distribution boundaries, not a requirement for each tiny module to be a separate executable. Keep shared dependencies single-copy; avoid fragmentation or overengineering. Existing projects must remain readable when an optional pack is absent.

## Package manager contract
Manifest: package_id, version, kind, supported locales/capabilities, OS/arch, minimum core API version, runtime dependencies, compressed and installed sizes, hashes, signed manifest, source/provenance, state and incompatibilities. States: unavailable, available, downloading, verifying, installed, update_available, failed, incompatible; transactional install/upgrade, rollback, dependency checks and recovery. No arbitrary remote code execution. Packages are curated and verified; version compatibility and integrity enforced; resumable downloads, offline install from verified package, no unnecessary re-download, deletion with project-impact warning. Explicit user confirmation for downloads, visible size and progress, cancellation. Offline installed features remain usable without mandatory network checks where technically possible. Lazy load and unload optional engines, no idle resource consumption for inactive modules. No claim of measured footprint yet.

## ASR evaluation
Test Shenava Rizeh INT4/INT8 and Rizeh-Pizeh INT4 with pinned tract revision supporting streaming and quantization; also tinyasr en-fa as co-primary comparator, Vosk as lightweight baseline, existing Whisper Turbo Q5 as quality comparator. Use same corpus, normalization and timing protocol as PERSIAN_ASR_CANDIDATES.md. Include actual complete runtime/model sizes, CPU-only wall-clock time, peak private bytes, colloquial Persian WER/CER, timestamp accuracy and correction effort. Verify CTC token-to-word timing rather than assume native word timestamps. Benchmark evaluation of Tract is authorized irrespective of commercial-release licensing gate; record declared restrictions separately, do not claim commercial redistribution rights. No winner selected; tests NOT RUN.
