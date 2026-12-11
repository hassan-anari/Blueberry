# PH04-AB-QA05 — Final Agent delta acceptance (C-03, C-04, C-05, R03 account isolation)

**FINAL-AGENT-DELTA-VERDICT: ACCEPTED (engineering) — integration RECOMMENDED.**

- **C-03 (QA04-F01):** CLOSED. **C-04 (QA04-F02):** CLOSED. **C-05 (QA04-F03):** CLOSED.
- **R03 account isolation:** ACCEPTED. No cross-account read, display, overwrite, send, undo or settlement found;
  no automatic duplicate submission.
- **No blocking finding.** Four non-blocking observations (QA05-O1..O4, §6). None needs a change on PR #67 before the
  integration PR.
- **Engineering integration recommendation:** open the integration PR from `5218271a` onto the promoted baseline with
  IP-1..IP-8 as amended in §5. Every item is mechanical. No functional blocker was found. IP-5 needs the
  corrections in §5 or the server suite cannot run after the merge.
- **Scope:** engineering acceptance only. MockProvider / labelled fixture data, unsigned builds, no live provider.
  Not production readiness. No implementation edit, contract admission, merge, activation or deployment was made by QA.

Owner: E-QA (independent). Record: Draft PR #92, branch `phase04/qa-agent-combined`, on top of QA04 `54e372bd`.

## 1. Inputs and provenance

| Input | Verified |
|---|---|
| Final executable `5218271add1539631ce7af4a57e0b601e0271ef9` | Parent `037f3a62` (R02 records). `37aa7c7..5218271` non-doc changes: `bb_agent.c/.h`, `bb_shell_agent.c`, `bb_shell_priv.h` (1 declaration), `test_agent_core.c`, `test_ui_agent.c`. **No change** under `bb_bridge*`, ledger, controller or `server/`. |
| Records `3055ea64f411d8573b6e70736700170e0f819987` | Docs only over `5218271` (R03.md, evidence, HANDOFF). |
| R02 executable `37aa7c7c` | `9997bde..37aa7c7` non-doc: CUI patch 0008 + its hash/PROVENANCE, `bb_agent.c/.h`, `bb_shell_agent.c`, strings, Agent tests. Patch 0008 sha256 `b9e13360…f095e75d` = `src/ui/CMakeLists.txt:88` (recomputed). |
| Run 48664801569 phase04-m1-r01 | push, head `5218271`, **attempt 2: 12/12 success**. Attempt 1: only "Windows TLS run 2" failed, in step *S3-compatible store binary (SeaweedFS Windows build, pinned SHA-256)* — infrastructure fetch, before any product step (job 149574912948). |
| Run 48664836701 phase04-agent-ui | dispatch, head `5218271`, success. Job log: `test_agent_core` 363/0, `test_ui_agent` 123/0, `test_ui_agent_bidi` 97/0, `test_ui_agent_l02` 181/0, QA probes pass=124 fail=0 finding=1 (U-05 unchanged). |
| Run 48668979420 phase04-win-agent-e2e | dispatch, head `5218271`, success. |
| Run 48668995925 server-ci | dispatch, head `5218271`, success (compose + test). |
| Run 48664801543 contracts-v1 | push, head `5218271`, success. |
| Artifacts | 16463449602 runnable ZIP `sha256:f02fb323…856c74c`, 16465478019 review build `sha256:e138635f…cdaa24`, 16467373266 win-agent-e2e evidence `sha256:312a0e18…eb06289`: GitHub digests equal the R03 statement, not expired. No claim here rests on their contents. |
| Promoted baseline | `phase03/integration` = **`d16969a0`** (PH06-DUR-I01 cp2). `3e549f73..d16969a0` touches only `integrations/media_asr/**` + 1 workflow (disjoint from the Agent). |
| Content Domain | **PR #81 merged through PR #103** (merge `3e549f73`, CONTENT-DOMAIN-INTEGRATED). QA04's "Content Domain I02 `823c1d8`" references are superseded (§5). |
| PR #67 base | `phase03/integration-candidate` = **`07efc78e`** = `d16969a0` + Calendar PLAN-02 (PR #87, W03-INT01-R01), not yet promoted. Considered in §5 because it changes route counts. |

## 2. Independent evidence (this QA)

Linux aarch64, gcc 14.2, Debug + `BB_ASSERTS`, exact `5218271` with the QA hook (`qa_hook.cmake` → `qa_targets.cmake`).
Curated logs: `evidence/qa05/linux/` (`SHA256SUMS.txt`).

| Suite / probe | Result |
|---|---|
| Author `test_agent_core` | 363 / 0 |
| Author `test_ui_agent` (real shell, 51 captures) | 123 / 0 |
| Author `test_ui_agent_bidi` | 97 / 0 |
| QA03 `qa_sending_probe` (C-01 inverted) | 9 / 0; P1/P2/P3 identical to QA04 |
| QA04 `qa_bidi_oracle` + `delta/oracle.py` (python-bidi UAX #9) | report **byte-identical to QA04** (C-02 layout unchanged) |
| QA04 `qa_bidi_render`, `delta/answer3.md` | 8 looks, `logical_text_byte_exact=3`, every digit/symbol drawn (`evidence/qa05/QA05_C03_answer3_fa-dark_1600x1000_linux.png`) |
| QA04 `qa_c01_delta` unchanged | 27 ok / 1 FAIL (D3) — **probe artefact, see QA05-O3**; D2 and D6 (the QA04 failures) pass |
| `qa05_c01_delta_rebase` (QA04 probe, D2 strengthened, D3 re-baselined) | **31 / 0** |
| **New** `qa05_r03_probe` (targeted R03 gaps, §4) | **34 / 0** |
| ASan+UBSan, `MALLOC_PERTURB_=165`, `detect_leaks=0` (CI setting): `test_agent_core`, `qa05_r03_probe` | 363/0 and 34/0, no ASan/UBSan report |
| Same with `detect_leaks=1` | leaks reported, **all allocated in the test fixture** (QA05-O4); none in product code |

Windows: no QA Windows run was repeated. The changed code is the platform-independent model plus shell glue; the
author's exact-head Windows runs (§1) cover the same suites, and QA04's Windows run already established Linux/Windows
parity for these probes.

## 3. C-03 / C-04 / C-05 against the QA04 findings

| QA04 finding | Required (DELTA_REVIEW §5) | Result | Evidence |
|---|---|---|---|
| **QA04-F01** RTL neutrals byte-reversed (U+FFFD, digits lost) | odd-level pieces shaped (or UTF-8-aware reversal); no U+FFFD; advance = measured; digits in order; goldens + hash | **CLOSED** | QA's own `answer3.md` (`10 – 12`, `14 — 16`, `2 × 3`, `5 … 7`, leading `—`, `«»`) renders correctly in all looks; independent oracle unchanged; author `test_ui_agent_bidi` part 3 97/0 local + Windows; old-code control 28 failures / 134 U+FFFD (R02 §3, log reviewed). `cui_markdown` still has no caller outside `bb_shell_agent.c` in `d16969a0` or `07efc78e`. |
| **QA04-F02** Not-sent echo shown in next new conversation, then lost | retained with its origin, only shown there, survives reloads until copy/dismiss | **CLOSED** | `qa05_c01_delta_rebase` D2: after the newer draft is sent, not shown in the created conversation; after leave/return, shown again **in its origin new chat** (`conv=''`, byte-exact head `SENT-START`); Dismiss removes it. |
| **QA04-F03** scope switch mid-create: busy for good, text lost | settle in flight: busy cleared, text to origin draft, key bound to origin | **CLOSED** | QA04 D6 now passes unchanged: `busy=0`, brand 1 draft holds the in-flight text, brand 2 never replays brand 1's key, a refusal arriving after the switch writes nothing into brand 2. |
| QA04-O1 restart | declare | Declared (R02 §6, R03 §6) | Carried as PH04-AG-DRAFT-PERSIST (§7). |

Old-code negative control for C-04/C-05: independently, QA04's own run at `9997bde` (artifact 16453831948) is the
before-state for D2/D6; the same probe passes on `5218271`. The author's R02 control (35 failures with the R01
model) was reviewed and is consistent.

## 4. R03 account isolation

Source read (`5218271`): `bb_ag_draft.acc`; `draft_for()` matches account + workspace + brand + conversation;
`bb_agent_set_account()` = settle under the old account → drop requests, stop stream, `gen++`, `cgen++` → park
scope-less draft → switch → unpark → clear transcript/run/proposal/attachments/notice/caps → `unsent_sync`;
shell `account_leave()` before unbinding (host change and sign-out); composer and edit textarea under
`cui_push_id(account)`.

| Requirement | Result | Evidence |
|---|---|---|
| Account / workspace / brand / conversation ownership | PASS | author R03 (B sees neither of A's drafts; B's send carries B's text only) |
| Sign-out and return to the original account | PASS | author R03; `qa05_r03_probe` P1 (host order: unbind → account → bind) |
| Draft and consent isolation | PASS | author `test_ui_agent` R03 (OV-06 closes, waiting text returns to A); old-shell control 2 failures (reviewed) |
| Unsaved edits | PASS (isolation); **O1** (UX) | `account_leave` returns `edit_text` to A's draft; never visible to B. See QA05-O1. |
| Composer undo state | PASS | author: 4× Ctrl+Z in B restores nothing of A. The per-account `cui_push_id` is defence in depth (the R02 shell also passed); QA agrees with R03 §4's wording. |
| In-flight **create** settlement | PASS | author R03 (failing create + late 404); QA04 D6 |
| In-flight **send** settlement | PASS | `qa05_r03_probe` P1 ×2: B not busy, sees no record; back in A shown **once**, `sends +1` (never re-sent). The author's test stopped at B's view; P1 closes the return path. |
| In-flight **edit** settlement | PASS | `qa05_r03_probe` P2: B not busy, nothing of A; back in A reconciled, `sends +1` (not covered by the author's R03 block) |
| Late callbacks | PASS | P4: a **successful** create answering after the switch changes neither B's selection, transcript nor draft; A's text gives at most one conversation. Author covers the late 404. |
| Scope-less drafts | PASS | author R03 (A/B/A/B); P5: signed-out (`""`) scope-less draft and A's are isolated both ways and restored |
| Unsent / uncertain records, no automatic duplicate | PASS | P3: A's uncertain create (reply lost) → B's create in the same scope is a new conversation (no replay of A's identity) → back in A the replay reuses A's identity: `convs_created +2` total, `sends +2`. Records are never re-sent (P1/P2 `sends +1`). |

**QA negative control:** `qa05_r03_probe` against the R02 model (`bb_agent.c/.h` from `37aa7c7` + a naive
`bb_agent_draft_restore` shim, `evidence/qa05/linux/NEG_qa05_r03_probe_R02model.log`): **8 failures**: B busy after A's send (P1) and edit (P2); A's uncertain text in B's new-chat draft and a duplicate
send (P3); the late answer changes B's selection and shows A's text (P4); the signed-out draft visible to A and then
lost (P5). The author's R03 control reproduces exactly: `test_agent_core` **363 checks, 9 failed**
at lines 1070, 1076, 1079, 1097, 1109, 1112, 1126, 1137, 1140 (`NEG_test_agent_core_R02model.log`).

**Sanitizer / lifetime:** run 48664801569 attempt 2 — Linux lifetime job 149589699084 (`-fsanitize=address,undefined`,
`MALLOC_PERTURB_=165`): `test_agent_core` 363/0, `test_bridge` 671/0, `test_bridge_ctl` 101/0,
`test_bridge_lifetime` 20/0. Windows lifetime job 149589668975 (full page heap, `PageHeapFlags 0x3`): same suites
green (`test_bridge` 670/0). These jobs do not run `test_ui_agent` (shell) under a sanitizer; R03's shell change is
small (`account_leave`, push/pop id) and is exercised by the Debug/asserts runs above.

## 5. Integration readiness (IP-1..IP-8 re-checked)

Trial merges (local `--no-commit`, aborted, nothing pushed) of `5218271` with **`d16969a0`** and with
**`07efc78e`** give the **same 7 conflicted files**: `server/tests/test_f1_bootstrap.py` (1 hunk),
`src/app/bbf_app_online.c` (1), `src/ui/CMakeLists.txt` (1), `src/ui/bb_router.c` (1), `src/ui/bb_shell.c` (4),
`src/ui/bb_shell_priv.h` (1), `tests/ui/test_ui_router.c` (1). R03 did not change the conflict set.

| # | Status | Mechanical or functional | Update |
|---|---|---|---|
| IP-1 selftest API | Confirmed | Mechanical (compile error until unified) | The W01 form `{route, light, fa, w, h, collapsed, jobs, uia; label}` + `bb_shell_selftest_shots(shots, n)` now has **three** callers: `test_ui_content_window.c`, and on the candidate `test_ui_calendar_window.c` and `test_ui_calendar_pref_window.c`. Keep that signature; port the Agent (`agent_preview_main.c`, `ST_TAG`/`tag`) to it plus `bb_shell_selftest_set_prepare(fn, user)`. |
| IP-2 route counts | Confirmed, **count depends on landing order** | Mechanical | `d16969a0`: 13 available (`test_ui_router.c:37`) → **14** with AGENT-01. If Calendar (`07efc78e`, `PLAN-02` available, count 14) is promoted first → **15**. The test asserts the count of the actual base. |
| IP-3 unavailable-route fixtures | Confirmed; **ANL-03** still `NOT_IMPLEMENTED` on both bases | Mechanical | QA04's ban on PLAN-02 is confirmed: Calendar makes PLAN-02 AVAILABLE on the candidate. The drift guard ("pick another unavailable route") stays required. |
| IP-4 PLAN-01 / PLAN-04 | Unchanged | — | PLAN-04 guide admission stays owner-gated (§7). |
| IP-5 Alembic | **Corrected** | Mechanical, but **must be in the integration PR** (without it the server suite cannot start) | Both lines are **forward-only**: `0007.downgrade()` and `ag01.downgrade()` raise `NotImplementedError`. Replace "downgrade to each parent" with "downgrade refused, `alembic_version` unchanged". Two heads make every `command.upgrade(cfg, "head")` fail (`conftest.py:61`, `cli.py:27`), so add the no-op merge revision. Tests outside the conflict set that need updating together with it: `test_k02_migration_chain.py:162` (`== "ag06"`), `test_qa_w02_r01r02.py:269` (`glob("0*.py")` equals Foundation + 0007, so **do not name the merge revision `0*`**, or update the list), `:304/:313/:317/:323` (`== ("0007", True)`), and its injected interruption (`calls["n"] == 2`), which assumes only 0007 runs after 0006: ag01..ag06 are now also pending from 0006, so pin that test to `upgrade(cfg, "0007")` or count per revision. Keep `alembic heads` = 1; upgrade from empty, from `0007`-only, from `ag06`-only. 0001..0006 bytes are unchanged on both sides (the Foundation pin holds). |
| IP-6 `bbf_app_online.c` | Confirmed | Mechanical | Keep both includes. |
| IP-7 CUI | Confirmed | None | Baseline and candidate carry 0001-0006; the Agent carries 0007-0008. No number collision; 0008 hash `b9e13360…`. |
| IP-8 combined regression | Confirmed, **one addition** | Functional check, not a blocker | The Content Domain added `_check_stage_policy()` and the `approve` action for `approval` entities **inside `domain.apply_op`**. Agent proposals apply only through `apply_op` (`agent/proposals.py:161`, `OpOutcome` handled at :168). QA found no direct Agent write to `entity_heads`, `entity_revisions` or `revision_provenance`. The authority boundary is therefore correct: the domain stays the single writer, and Agent proposals inherit W02 stage policy. The combined server run must include the Agent proposal suites, and E2E must cover a proposal on a stage-controlled field that is refused as `validation_failed`, shown truthfully and not applied. With the candidate base, also run the Calendar suites. |

**Functional blockers: none.** Everything above resolves by editing the conflicting hunks or the listed tests. The
one behavioural interaction (stage policy on Agent proposals) is the intended authority boundary and is verified by
IP-8.

## 6. Observations (non-blocking)

- **QA05-O1 — Low (UX, L-AGENT-UI).** `account_leave()` returns `edit_text` to the draft whenever an edit is open.
  The edit box is pre-filled with the original message (`bb_shell_agent.c:932-933`), so an **unmodified** open edit
  puts a copy of an already-sent message in front of A's draft after sign-out/return. Nothing is sent automatically,
  and B never sees it. Suggest restoring only when `edit_text` differs from the message, or re-opening the edit.
  Wording and visuals belong to BB-UX02.
- **QA05-O2 — Info (bound).** The draft table (`BB_AG_DRAFTS` = 16, oldest non-empty evicted) is shared by every
  account in the process. `qa05_r03_probe` P6: after B writes 18 drafts, A's draft is gone on return. This is loss,
  not a leak. R03's "returning restores" holds within that bound. It is noted against PH04-AG-DRAFT-PERSIST and is
  not a new obligation.
- **QA05-O3 — Info (QA probe).** The unchanged QA04 probe fails D3 because C-04 now correctly shows D2's retained
  Not-sent record whenever its origin new chat is opened, and D3 opens one. After D2's record is dismissed,
  `qa05_c01_delta_rebase` passes 31/0 with no pending echo in D3.
- **QA05-O4 — Low (test fixture, pre-existing since `b3a38171`).** `bb_agent_fixture.c:260` `ev_run_status()` leaks
  the `run_json()` string: 101 leaks in `test_agent_core`, all allocated in `dupf` (fixture). CI runs
  `test_agent_core` with `detect_leaks=0`, so it is not seen there. Product code is clean. Fix with the integration
  PR or later; not a gate.
- **Stale references (records only):** R02 §1/§8 and R03 §8 name `3e549f73` as the latest baseline and "PR #81 …
  separately gated". #81 is merged through #103 (`3e549f73`). The promoted baseline is now `d16969a0`, and PR #67
  targets `phase03/integration-candidate` `07efc78e`. QA04 DELTA_REVIEW §6's `ac7f57b` / `823c1d8` are superseded by
  this section. No code impact.

## 7. Remaining obligations (unchanged; referenced, not duplicated)

- **PH04-AG-DRAFT-PERSIST** (R03 §6): drafts, Not-sent / Not-confirmed records and uncertain-create identities are
  **in memory only**. **QA does not claim restart recovery.** No persistent replay was implemented or tested here.
  The obligation stays open as written (encrypted account-scoped persistence, durable keys with bounded retention,
  reconciliation against `UNIQUE(account_id, client_request_id)`, purge on account removal, tests across a restart).
- F09 §12.1 owner annotation; PLAN-04 guide admission (IP-4); Agent Undo; physical Narrator / keyboard / IME
  (incl. QA03-O1) / per-monitor DPI; live providers / provider enablement; M1b, signing, release and deployment.
- Shared visual refinements, including R02's Dismiss and Not confirmed and QA05-O1 wording, are covered by **BB-UX02**.

## 8. Reproduce

Linux: configure exact `5218271` with
`-DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DCMAKE_PROJECT_INCLUDE=<qa>/qa_hook.cmake`; run `./build/qa05_r03_probe` and
`QA_SHOTS=out ./build/qa05_c01_delta_rebase`. Negative control: replace `src/ui/agent/bb_agent.c/.h` with
`37aa7c7`'s and add the 6-line `bb_agent_draft_restore` shim (as in the author's control). Sanitizers: add
`-fsanitize=address,undefined` with `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`.
