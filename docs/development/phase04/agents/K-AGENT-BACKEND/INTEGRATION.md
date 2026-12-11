# Integration obligations and open gates

## Before Phase 04 integration
1. ~~Phase 03 remediation R1–R5 independently closed~~ — **done**: PR #40 @ `7d4520e` FINAL-DELTA-VERDICT GO for
   `0bf324d`. PH04-K02 merged exactly `0bf324d` into this branch (merge `970e9f5`, no history rewrite, Phase 03 branch
   untouched).
2. ~~Migration chain~~ — **done**: `ag01.down_revision = "0006"`, single head `ag05`, migration evidence in
   MIGRATIONS.md.
3. ~~Textual overlap~~ — **done**: `jobs.py` `_ensure_handlers` auto-merged (Agent import kept; remediation reaper,
   bounded claim and `uncertain_effects` registry intact); `test_f1_bootstrap.py` conflict resolved to `ag05`.
   `agent.run` keeps the default `uncertain_effects=False`: an exhausted run *job* ends `failed`. Integration
   regression fixed in K02: the reaper now calls the Agent's `on_exhausted` hook in the same transaction, so the *run*
   also ends (`failed`/partial, `unknown` on a started tool, `cancelled` on a cancel request) — HANDOFF.md §PH04-K02.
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

* Job Center (OV-03): cancelling an `agent.run` job cancels its run (PH04-K03 RK-3); the run's `run.cancelled` event
  and the job's `job.updated` both follow. Prefer the run cancel in the chat UI.

## Open gates (unchanged by this task)
| Gate | State |
|---|---|
| G10 AI provider eligibility / quality / privacy | **OPEN** — OpenRouter candidates not admitted; live smoke and Persian evaluation NOT RUN |
| G01 Discovery | **OPEN/BLOCKED** — honest unavailable state only |
| G06 analytics provenance, BB-AGT-010 | Phase 08 |
| G02–G05 Instagram external effects | Phase 07; tools registered non-model-callable |
| Retention/legal for real user data (O-15/O-16), production hosting | Phase 09 / owner |
| Contract proposals CP-K1…CP-K8 | owner/API review (CONTRACT_PROPOSALS.md) |
