# L-AGENT-UI — non-blocking observations / polish backlog

Recorded during the PH04-L01 Windows evidence review (2026-12-09). None changes an approved layout; none is fixed on
this branch unless marked FIXED.

| Id | Surface | Observation | Disposition |
|---|---|---|---|
| L-O1 | Win32 preview selftest | States captured after OV-06 kept its attachments in the composer; their unconsented sends were refused, so ~16 of 32 Win32 preview shots (1280×720 rich, OV-07, failed-partial, dock, stopped, delete) showed stale transcripts and duplicated chips at `af6193d`. | FIXED `eea3ec6` (composer reset per state, per-state validity checks fail the selftest) |
| L-O2 | Model | `bb_agent_attach_add` accepted the same local file twice (two chips, two consent rows). | FIXED `eea3ec6` (idempotent; test_agent_core 198) |
| L-O3 | AGENT-01 / OV-01 transcript | OV-07 notices and the run row were laid out below the fold: the content signature ignored the notice and the scroll-to-end ran one frame before the new height was known. | FIXED `4edca5a` (notice in the signature; end pinned for 3 frames) |
| L-O4 | OV-07 quota | EN quota notice promised conversations "stay … exportable" while export (CP-K2) is not exposed. FA text never said it. | FIXED `4edca5a` (EN text only) |
| L-O5 | Fixture | Fixture held 16 proposals; the 32-state preview exhausted it and the last OV-04 shot showed "Not found". | FIXED `4d18c4f` (64; preview asserts pending + digest_ok) |
| L-O6 | Composer during Retry-After | The CUI composer's Send stays visually enabled while Retry-After is pending; pressing it is refused by the model (no request), the notice shows the countdown. A send-only disabled state needs a CUI composer option (vendored patch). | OPEN, non-blocking → **FIXED PH04-L02** (= QA-L-04; L02/DISPOSITIONS.md) |
| L-O7 | tool_step in an `unknown` run | A tool step the provider left `running` keeps its spinner after the run ends `unknown`; the outcome-unknown notice beneath it is correct. Rendering terminal-run steps as "not finished" is a visual-spec question. | OPEN, owner decision → **FIXED PH04-L02** (no spinner once the run is terminal; the step reads "outcome unknown"; L02/DISPOSITIONS.md) |
| L-O8 | Duplicate run in preview | Two locale variants of one state share a conversation, so OV-07 run-unknown shows two "Publish the reel now" turns. Harness only. | OPEN, cosmetic (evidence) → **FIXED PH04-L02** (own fixture server + conversation per state and variant; L02/DISPOSITIONS.md) |
| L-O9 | Fixture / Win32 preview OV-04-stale | `fx_proposal_force` marked the *first* pending proposal stale; with earlier proposals pending in the preview the shown one stayed pending, so the "OV-04-stale" Win32 shots showed an approvable proposal. | FIXED (fixture forces the newest pending; preview asserts the 409 re-read shows `stale`) |
