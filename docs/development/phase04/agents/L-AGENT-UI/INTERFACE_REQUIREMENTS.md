# L-AGENT-UI — interface requirements (requests to other owners; nothing here is applied by this branch)

The Agent UI consumes the accepted contracts only. Where a product binding or a contract operation is missing, the
UI shows an honest unavailable state and records the requirement here. Shared native contracts, `contracts/v1`,
the backend and the Core transport are **unchanged** by this branch.

| Id | Owner | Requirement | Why | Until then |
|---|---|---|---|---|
| IR-L-01 | A-CORE (Phase 03 desktop composition) | Additive `bbf_ui_context` member giving the UI the authorised `bbf_api *` client of the signed-in account (API origin, storage origins from `/capabilities`, the account's network grant), plus the **server** ids of the open online workspace and brand. The UI wraps it as a `bb_agent_transport` (submit / cancel / poll are exactly `bbf_api_submit`, `bbf_api_cancel`, `bbf_api_poll`) — no second transport. | Product binding of every Agent request (REST, run SSE, uploads, downloads) through the accepted Core transport and network-grant model (N-11, SPEC §8). | `bb_agent_set_transport` is never called by the product: AGENT-01 and OV-01 show "not connected" (OV-07). |
| IR-L-02 | A-CORE | A UI-thread wakeup for that client (`bbf_api_set_wakeup` → post a message to the shell's window) owned by the composition root. | Event-driven rendering: the shell must not poll on a timer when a transport is bound. | The model asks for 50 ms timed wakes only while a request is in flight (fixture/preview). |
| IR-L-03 | A-CORE | Promote `src/net/bbf_json.h` (strict JSON reader, raw spans) to a documented internal library header, or accept its use by `bb_agent`. | JCS digests and envelope parsing reuse the Core reader instead of a second JSON parser. | `bb_agent` includes `src/net/bbf_json.h` through a private include path (no copy, no change). |
| IR-L-04 | API owner (contract 1.1 candidate) | A branch listing operation (`GET /conversations/{id}/branches` or `Message.sibling_count`). | AGENT_CHAT_UX "version selector only when branches exist" needs to know other branches after a restart. | The version label counts only branches this device created or opened in this session ("versions known on this device"). |
| IR-L-05 | API owner | A run → job link (`Run.job_id`) or the job's `run_id` in `Job` so OV-03 can label an `agent.run` job next to the run outcome. | QA-K-O11: the job can read `cancelled` while the run is `completed`. | The conversation shows the run snapshot only; `bb_ag_run_job_label()` gives OV-03 the label "run completed (job cancelled)" once a job row can be matched. No server job appears in OV-03 in this build. |
| IR-L-06 | B-UI | Shared catalogs: move the L-AGENT-UI strings (`src/ui/bb_shell_agent_strings.h`) into `assets/i18n/{en,fa}.json` after owner FA review. | Key parity and one catalog. | Local EN/FA table beside the view; FA pending owner review. |
| IR-L-07 | Owner / API | CP-K1 (route modes), CP-K2 (export), CP-K3 (memory history), CP-K4 (artifact versions/delete), CP-K5 (`Run.provider_error`), CP-K6 (revert), CP-K7 (reconcile), CP-K8 (approval semantics) remain **unapplied**. | — | None of these is exposed. Mode selector appears only for the contract's `auto/answer_only/plan` when `/agent/capabilities` lists more than one. `unknown` runs offer no retry and no reconcile. Provider class is read from `Problem.code` only. |
| IR-L-08 | API owner | `artifact_ref` file download needs the artifact's `file` metadata; the UI downloads `file_ref` blocks (which carry size + SHA-256). A `generated_file` `artifact_ref` would need `GET /artifacts/{id}` before its intent. | Verify size + hash against metadata the user saw. | `artifact_ref` cards offer copy and an "open in module" button that is disabled with its reason (target modules not in this build). |

## Shared files touched (minimal, documented)
* `src/ui/CMakeLists.txt` — adds the `bb_agent` library and `bb_shell_agent.c`, links `bb_agent` into `bb_ui`.
* `src/ui/bb_shell.c` — AGENT-01 content without the page scroll, "New chat" in the AGENT-01 header (Overview header
  untouched), dock body delegates to the Agent, Agent tick + dialogs in the frame, Agent freed on destroy.
* `src/ui/bb_shell_priv.h` — `struct bb_agent_view *ag` and the Agent entry points.
* `src/ui/bb_router.c` — `AGENT-01` is AVAILABLE (it states its own availability); `tests/ui/test_ui_router.c` count
  11 → 12 accordingly.
* `tests/ui/CMakeLists.txt` — `add_subdirectory(agent)`.
