# Integration obligations and open gates

## Before Phase 04 integration (blocking)
1. Phase 03 remediation R1–R5 independently closed (QA on `phase03/backend` @ `0bf324d` or later). This branch does
   not contain or modify the remediation.
2. Migration chain: re-parent `ag01` onto the final remediation head and update `test_migrated_to_head` (MIGRATIONS.md).
   Local probe: merged tree passes `server/tests` (252/2 skipped) and `server/qa_validation/tests` (50).
3. Known textual overlap: `server/blueberry_server/jobs.py` `_ensure_handlers` (one added import line) — auto-merges
   with the remediation (verified in the probe); `server/tests/test_f1_bootstrap.py` head assertion conflicts (above).
4. Dependency alignment (owner, external): no new dependency was added; `requirements.lock` unchanged.
5. Independent Phase 04 backend QA of this PR (adversarial isolation, SSE, provider guard, approvals, memory, artifacts).

## Desktop / native UI obligations (other Phase 04 workstream; nothing native was changed here)
* Consume `run:<id>` with the SPEC §5.3/§5.4 procedure: subscribe with `Last-Event-ID = GET run.last_event_seq`
  (`0` for full history); `message.delta.byte_offset` must equal the local UTF-8 length of the block, else snapshot;
  the server ends the stream after the terminal event; a terminal `stream.reset` is connection-local (QA-O3).
* Treat `proposal_ref` blocks as `required=true` (approve UI must exist or show unavailable); approvals quote the exact
  digest; show `stale`/`expired` honestly.
* Show `capability_unavailable` / `blocked` / `quota_exceeded` (Retry-After) / `rate_limited` states; never retry a
  run in `unknown`.
* Attachments: OV-06 consent before upload (Phase 03 upload API), show which assets leave the device; PDF/audio/video
  are reference-only in Phase 04.
* Native rendering of the eight block kinds; Markdown as untrusted text; file_ref downloads through
  `createArtifactDownloadIntent` with hash verification.
* Visual evidence (FA/EN, themes, DPI, IME, UIA) per AGENT_CHAT_UX.md — owner visual review.

## Open gates (unchanged by this task)
| Gate | State |
|---|---|
| G10 AI provider eligibility / quality / privacy | **OPEN** — OpenRouter candidates not admitted; live smoke and Persian evaluation NOT RUN |
| G01 Discovery | **OPEN/BLOCKED** — honest unavailable state only |
| G06 analytics provenance, BB-AGT-010 | Phase 08 |
| G02–G05 Instagram external effects | Phase 07; tools registered non-model-callable |
| Retention/legal for real user data (O-15/O-16), production hosting | Phase 09 / owner |
| Contract proposals CP-K1…CP-K8 | owner/API review (CONTRACT_PROPOSALS.md) |
