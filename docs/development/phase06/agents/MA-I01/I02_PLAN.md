# PH06-MA-I02 — Media product completion and UX correction (plan and running record)

Started 2026-12-11 from PR #101: tested executable `613e14da9e5c10c8e43d43040d1f883d23acb5c6`, records
`8cdd760f7abe560ec0eeb023160f227e0f61e6d7`, run 48637690362, Issue #100. Same branch `ph06-ma-i01-media-workflow`,
same Draft PR, no force-push, no merge, no activation, no model redistribution, no independent contract admission.

Preserved without change: Media→PCM→ASR host sequence, job lifecycle/cancel/recovery, exact pins and issued package
identities (runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0, the three model manifests), the
engineering configuration boundary (`BB_ENG_MEDIA_WORKFLOW`, default OFF).

## Work items

| Id | Item | Approach | Owner coordination |
|---|---|---|---|
| U1 | MEDIA-01, MEDIA-02, OV-03, OV-06, OV-10 conformance | region-by-region matrix in `DESIGN_CONFORMANCE.md`; implement every region that has a real capability; regions without one are present and say so (never fixture data) | BB-UX01 reviewer (material improvements), owner (material redesigns) |
| U2 | Windows reference ↔ implementation comparisons | CI renders the product windows; `ux_compare` composes canonical PNG and product capture side by side per surface and configuration | — |
| F1 | MA-06 real producer → consumer handoff | CI job builds a throw-away merge of this branch and PR #93 pinned `44c3b108` with `BB_ENG_SUBTITLE_STUDIO=ON` + `BB_ENG_MEDIA_WORKFLOW=ON` (nothing of #93 is committed here, no consumer patch); `ma_ss_handoff` drives #93's own `bb_ss_import_transcript`: identity, timing, provenance, overrides (shared) and reuse / idempotence / long-transcript gate (consumer findings) | PR #93 |
| F2 | 256 KiB transcript limit (D5) | range parts: a long transcript is stored as N NEW `document` entities, each a valid `blueberry.transcript.v1` body (admitted schema and entity, unchanged limit) covering a contiguous `source.range_us`; the job record lists the parts with per-part and whole-transcript SHA-256; reopen and handoff reassemble and verify; nothing is ever truncated. The linkage convention is proposed to Content Domain I02 (`TRANSCRIPT_PARTS_PROPOSAL.md`), not admitted here | Content Domain I02 (PR #103 / Issue #79) |
| F3 | Asset hashing off the UI thread | import becomes a pool job (`bbf_jobs`): fingerprint with real byte progress and cooperative cancel on a worker, registration on the worker's own store connection (WAL), then the existing probe; an import that is running, cancelled or interrupted is never listed as a ready asset | — |
| A1 | MA-07 BUSY / NOT_FOUND / VERIFY visual evidence | self-test shots after the functional suite triggers each state for real | — |
| A2 | MA-08 contrast, keyboard, 4 configurations | contrast measured on the captured pixels of every text role on the Media surfaces + token ratios; scripted Tab/Shift+Tab traversal through UIA with focus order recorded; EN/FA × Light/Dark | — |
| A3 | Unknown download size | unchanged rule: "unknown" until a verified catalogue supplies the exact version's size | D2 |

Physical IME, Narrator and per-monitor DPI stay separately tracked physical owner tests.

## Checkpoint log
| Checkpoint | SHA | Content | CI |
|---|---|---|---|
| I02-CP0 | `8cdd760f` | start (I01 records) | — |
| I02-CP1..CP4 | `95cc1203`, `cfecefc3`, `54a7164d` | see commit messages (CP4 run 48659067517: ma_func 41/41, contrast FAIL 192, keyboard 1/0 stops) | 48659067517 |
| CONT-0 | `5a80ebfe` (local id) | promoted baseline `d16969a0` (Content Domain #103 + artifact recovery #107) merged, no conflicts | with CONT-A |
| CONT-A | `0706048b`, `497daae8` | A: contrast harness pairing (tree written at the capture, verified), real defects fixed (transport ids, inactive-state annotation, Media secondary text ≥5.6 nominal), keyboard traversal keys after cui_begin_frame, Tab + Shift+Tab on MEDIA-01 and MEDIA-02, `ma_keyboard.py` K1–K6 | 48667587183 (keyboard FAIL) |
| CONT-B | `482826c9` | MA-06 dependent patch (now retired), range-parts set identity/reconcile/cleanup, CD-1/CD-2 documented | — |
| CONT-C | `1e47a979` | artifact recovery per PR #107 (DUR-5 bundle) | 48672926040: keyboard FAIL + capture timeout, ctest 1 FAIL; everything else PASS |
| FINAL-1 | `5e8ca421` | keyboard hold fix, content_bounds tie (test-only), MA-06 on PR #93 `44c3b108` with no patch (findings CF-1..CF-3), kit from preservation artifact 16431312166, CD-2 transcript-reference prep | 48679362747: keyboard 399 stops, MA-06 merge conflict (bb_shell.c) |
| FINAL-2 | `dd356d19` | hold without touching the shared capture line; first Tab after the page is built; tiles as named groups | 48681545520: keyboard PASS, MA-06 PASS + 4 findings, contrast 20 FAIL (tile checkboxes renamed by an id-0 annotation) |
| **FINAL-3** | **`44994093`** | tile annotated by its own id; label-less checkbox measured under WCAG 1.4.11 | **48684191228: all jobs SUCCESS** |

## Status
READY-FOR-MEDIA-WORKFLOW-FUNCTIONAL-AND-DESIGN-ACCEPTANCE on `44994093` (HANDOFF.md, EVIDENCE_I02_FINAL.md). F1 (MA-06)
is verified on PR #93 `44c3b108` through #93's own handoff entry: shared requirements PASS; transcript reuse,
idempotent re-import and the long-transcript gate are consumer findings for PR #93 (CF-1..CF-3). F2 stays a proposal
(CD-1); CD-2 transcript reference prepared, not admitted. Audio playback and glossary additions pending owner approval.

