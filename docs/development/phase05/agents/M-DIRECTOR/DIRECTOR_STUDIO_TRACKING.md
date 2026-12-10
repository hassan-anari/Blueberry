# M-DIRECTOR — Director Studio tracking record (finite)

Created by PH05-M-INT01 from the QA03 Director Studio handoff (`qa/phase05/director/ADOPTION_ACCEPTANCE_QA03.md`, PR #54)
and ADOPTION_M_ADOPT01.md §7/§8. This list is **closed-ended**: Director Studio is done when every item below is DONE (or
explicitly re-scoped by the owner with a recorded decision). Adding an item requires an owner decision recorded here.
Nothing in this record is started by PH05-M-INT01: no Studio work, no `director_view@1` admission, no GPU change.

Baseline facts: bb.director **0.6.0** (archive `1dde7de8…0d9a`, manifest `060b8ea6…8d27`, DLL `0ba9d9e3…233f`) advertises
`director@1` only; `director_view@1` is compiled in but unreachable (OD-12 (a)). Studio evidence S001–S022 so far is an
adapter path (statically compiled engine over `bbf_pkg_lease_*`), **unverified on the product path** (QA03 Q3-04).

| ID | Item | Owner | Exit criterion | Status |
|---|---|---|---|---|
| DS-01 | Admission of `director_view@1` under CONTRACT_DELTA §9 | TBD | Owner decision recorded; package manager has `director_view@1` as an approved capability; contract text (CONTRACT_DELTA §9) admitted into the native contract by its owner; independent QA confirms the host resolves `bbf_host_require("director_view@1")` only for the new version (DS-02) | OPEN |
| DS-02 | New immutable engine version | TBD | A new bb.director version (> 0.6.0; 0.6.0 stays exactly `1dde7de8…`/`060b8ea6…`/`0ba9d9e3…`, never re-signed or re-emitted) declares `director_view@1` in the signed manifest and `engine.manifest.json`, `query("director_view@1")` returns the table; Q3-02 `provenance.task` corrected; produced once, digests recorded, superseded builds marked not-for-use | OPEN |
| DS-03 | S001–S022 via the canonical DLL and the real host | TBD | S001–S022 re-run through the real native host's asset services (not the `AD_SVC` adapter) on the canonical packaged DLL of DS-02 (not `dir_host_engine`), under an ASCII and a Persian / mixed-Unicode root, including X002 (Studio shot = host render, byte-identical); all pass; independent QA verifies on the product path | OPEN |
| DS-04 | Viewport, frame ownership, picking and editing | TBD | B-UI hosts the Studio viewport: producer-owned BGRA8 **premultiplied** `bbf_video_frame`, each frame **released exactly once** (leak / double-release tests), `pick` on the last orbit frame, `edit` (move_object, set_shot_camera, set_light) with redraw, explicit install prompts for missing pinned packs showing NOT_FOUND and VERIFY distinctly; verified in a real window on Windows | OPEN |
| DS-05 | Session lifecycle and safe unloading | TBD | Through the host's own unload paths: session leases count as active work, remove of a leased pack → `BBF_E_BUSY` while a session is open, `bbf_host_unload_check` → BUSY with an open session / undelivered frame, `destroy()` closes any open session and releases every lease; 0 leases and DLL unmapped after unload; repeated open/close/unload cycles without handle growth | OPEN |
| DS-06 | Revision-aware persistence and package pins | TBD | Through C-STORAGE: `commit` → revision + 1 with base-revision check (stale base → `BBF_E_CONFLICT`), parent and provenance stored; the scene's pack pins recorded with `bbf_pkg_pin` so a pinned pack cannot be removed under a saved scene; reopen restores the committed revision byte-identically | OPEN |
| DS-07 | IR-10 consent and approval binding (TB-014) | TBD | Proposal envelope (proposal id, base revision, consent reference, approval digest) bound by the host before any agent-proposed edit is committed; an unapproved or digest-mismatched proposal is refused; IR-10 moves from DEF to CLOSED only with this evidence | OPEN |
| DS-08 | IR-02 lighting decision | TBD | Owner decision recorded: lights become part of the scene contract (schema + persistence + tests) **or** are documented as session-only (`set_light` not persisted) with the UI saying so | OPEN |

Not in this record (separate gates, unchanged): GPU backend selection in Studio only after F4 (NO-GO), TB-012 and F8/IR-11
clear; production signing (TB-008); licensing G11 / TB-023; photo consent; N-12 production activation.
