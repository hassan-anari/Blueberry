# Technical backlog — frozen feasibility, open implementation work

All rows OPEN unless noted. Priority is implementation ordering recommendation, not owner-approved release waiver. P0 = must address before affected feature production acceptance; P1 = bounded quality/coverage work. External blockers are independent of Native Freeze. No new standalone feasibility task authorized.

| ID | Phase | Priority | Finding / decision | Acceptance |
|---|---:|---|---|---|
| TB-001 | 02 | P0 | Foundation UI issues owner-reported; exact defects not enumerated | Real product shell/component design, keyboard focus, mixed RTL/LTR, layout/DPI tests with actual windows |
| TB-002 | 02 | P0 | IME inline composition / UIA missing | Actual supported IME and accessibility tree, Narrator and keyboard paths; unsupported cases explicit |
| TB-003 | 02 | P0 | Final module ABI adaptation; Foundation uses old Director/ASS fixture | Versioned capability accessors, no struct coupling, incompatible version rejection; final modules in 05/06 |
| TB-004 | 02 | P0 | Registry lifecycle and polling improvements | Preserve A/B/C/D lifecycle, NULL/cancel safety, thread-affinity assert, condition variable/backoff; no idle spin |
| TB-005 | 02 | P0 | Package trust and production transport | HTTPS, key custody/rotation/revocation, immutable pins, safe ZIP and trust classes, resume/cancel/rollback; negative tests |
| TB-006 | 02 | P0 | Disk-full/temp/log/recovery | Disk space preflight, cleanup, log rotation, crash-safe DB/package install; controlled fault injection, no destructive owner test |
| TB-007 | 02 | P1 | Foundation +5.6 MB retained private memory; not proven leak | Repeated lifecycle soak, heap attribution, bounded resource counts, no unbounded growth |
| TB-008 | 02/09 | P0 | Release signing / exact OS minimum | Decide supported Windows, clean signed installer/update, AV/SmartScreen, provenance/SBOM |
| TB-009 | 03 | P0 | Sync server NOT RUN | Real tenant/brand isolation, revision conflict, outbox restart/replay, offline reopen and checksum relink |
| TB-010 | 04 | P0 | AI same-workspace cross-brand apply concern (static inspection, not reproduced) | Reproduce or disprove; enforce brand in every read/mutation, hostile proposal tests |
| TB-011 | 04 | P0 | AI/Discovery provider eligibility and quality | G01/G10 live only with eligible provider/consent; offline manual mode and truthful capability limits |
| TB-012 | 05 | P0 | Interactive Director GPU switch freezes; standalone diagnostics works | Real UI switch/render/close, responsive no-input playback, timeout/fallback, GPU diagnostics; no assumption root cause proven |
| TB-013 | 05 | P1 | Director visual assets and catalog limited | Indexed catalog, scene-scoped loading, version-pinned materials/GLBs, optional packs; better actors/equipment |
| TB-014 | 05 | P0 | Photo-to-scene from agent/manual JSON, not live API | Consent, schema validation, uncertainty, measured layout where available, edit/approval/revision |
| TB-015 | 06 | P0 | Subtitle Play stalls; Space autorepeat advances intermittently | Native window test no input: timeline advances elapsed time, pause/seek/end correct, key-repeat no toggle, idle no spin; root cause TBD (wakeup/slider suspects) |
| TB-016 | 06 | P1 | Tract INT8 semantic long latency 10.48s owner | Same ONNX/corpus/threads vs ORT INT8; output parity, cold/warm, footprint/WS/unload; choose only material benefit, Rules remains default |
| TB-017 | 06 | P0 | Real Subtitle-to-ASR cross-Lab path NOT RUN; model/media missing | Integrate shared media@1 + tinyasr, actual Persian MP4/WAV, cancel, timestamp JSON, preview/export and clear error propagation |
| TB-018 | 06 | P1 | ASR mixed English/names/prices/dialects and human timing gap | Rights-cleared held-out representative corpus, WER/CER, correction effort, timing and memory; no broad model search absent evidence |
| TB-019 | 06 | P0 | Media hardware/HEVC/4K coverage, memory retention | Real hardware/format matrix, A/V sync, fallback, 50+ cycle soak and heap trace when needed; no unbounded growth |
| TB-020 | 06 | P0 | Template catalog integration | Common signed package API, immutable pins, post-build factory publication, preview/export parity, no arbitrary code |
| TB-021 | 07 | P0 | Meta G02–05 and SENDING crash recovery concern (static review) | Eligible live OAuth/reply/publish, durable unknown-effect reconciliation, restart tests; timed deletion manual; reminders gated |
| TB-022 | 08 | P0 | Insights G06 and causal limits | Actual permitted metrics, exact revision linkage, null missingness, approved plan changes |
| TB-023 | 09 | P0 | G11/G13 release/hosting/commerce | Legal/provider/rights, signed release, backup/restore/security, payment sandbox and owner approval |
| TB-024 | 09 | P1 | ASR evidence placeholders and source provenance | Update evidence references from exact run logs without claiming missing probes; preserve original benchmark failure |
| TB-025 | Future | P1 | Segmentation, animation, extra languages, V2 editor | Separately scoped owner approval; no V1 dependency |

Native Freeze does not authorize shipping any P0 unresolved behavior. Phase 02–09 exit criteria require applicable P0/P1 acceptance or explicit approved scope change. Owner can defer implementation timing but not relabel an untested scenario PASS.
