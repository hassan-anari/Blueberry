# PH04-AB01 — Authority, permissions, consent and approvals (D5, D4 trust)

Status: **DESIGN PROPOSAL.** Reuses the accepted role/action model (`roles.v1.json`), proposal digest/approval/stale/
revert (`agent/proposals.py`, `ProposalDecision`), revision binding (`RevisionRef`, `bbf_rev_ref`, 1.4.0 RevisionRef-
bound approvals) and the OV-04 / OV-05 / OV-06 / OV-09 surfaces. No new permission system.

## 1. Least privilege by construction

| Layer | Privilege granted to the Agent | Not granted |
|---|---|---|
| Model | Choose among typed ops offered for this run (mode-filtered, catalogue-filtered); fill validated arguments | Scope, identity, device, paths, revisions to apply against (host resolves current heads), credentials, raw SQL/shell/network |
| Server tool | Act as the run owner, re-checked per call against current membership and role action | Act after the run is cancelled (fence), act on another brand (absent), call external tools |
| Desktop Bridge | Execute one declared op of an allowlist, inside the open scope, for the bound device, via existing module tables on a Job Center job | Load modules not verified by the shared trust path, read arbitrary files, install/update/activate packages, egress media, navigate to NOT_IMPLEMENTED routes, synthesise input |

## 2. Context isolation

- Scope immutability: a local action carries the run's scope; the Gate refuses when the open workspace/brand differs
  (`scope_changed`) or the account differs (`account_mismatch`).
- Cross-brand: ids of other brands are indistinguishable from absent on the server (existing) and on the desktop
  (storage queries scoped by `bbf_scope`).
- Per-device: only the bound device executes; others render read-only.
- Untrusted content (transcripts, captions, file names, reference pages, tool outputs, help text) is data, wrapped and
  never interpreted as instructions; prompt-injection text inside a transcript cannot add an op because ops are only
  created by the model's typed call and are re-validated against mode, catalogue and policy.

## 3. Agent modes (existing `SendMessage.mode`)

| Mode (UI label) | Contract value | Allowed effects | Typical use |
|---|---|---|---|
| Answer | `answer_only` | Read, local help, navigation offered as buttons (user clicks) | Questions, guidance, explanations |
| Plan | `plan` | + Draft (artifacts, proposed facts), proposals (pending), local actions **listed as plan steps but not executed** | "Show me what you'd do" |
| Execute | `auto` | + Local compute and export within §4/§5 rules; proposals still need approval | "Make captions for this video" |

The mode selector appears when `/agent/capabilities.modes` lists more than one (IR-L-07 existing behaviour). Plan →
execute: each plan step card has "Run this step" (creates the local action under the user's explicit click, bound to
the plan's revisions). Switching mode never upgrades a past run.

Amendment A: a future bounded execution session (M1b) lets one approved plan continue across steps; it never
widens the plan's scope or capabilities, and new authority, sensitive egress or an external effect still require a
separate approval. Approval and execution are bound to the complete action identity: action id, scope
(tenant/workspace/brand), account, originating device and session, op id/version, canonical arguments, input
revisions, catalogue digest and the policy version in force (EXECUTION_PROTOCOL §12.4).

## 4. Effect classes and required confirmation

| Effect | Examples | Without confirmation? | Confirmation / approval | Undo |
|---|---|---|---|---|
| Read | help.*, content.get, capability.list | Yes | — | n/a |
| Navigate | ui.navigate, walkthrough | Only when the user's own message asked to open it; otherwise a button | Click | Back |
| Draft (new object) | artifact.create, director.propose_scene, subtitle.draft_from_media (new project), template.apply on a draft | Yes, in plan/auto | — | Delete draft (normal UI) |
| Disposable preview | subtitle.render_preview, director.render_preview | Yes, in auto | — | n/a (expires) |
| Mutation of approved/accepted content | content.propose_changes, subtitle.propose_edits on accepted rev, director.propose_scene_changes, brand.propose_profile_changes | Never | OV-04 diff; approve digest bound to base rev/sha; role with `approve` | proposal.revert / new revision (internal only) |
| Local export | subtitle.export, render.export, director.export_shot_list | Never | Confirm settings + native save dialog (destination chosen by user) | n/a (new file; no overwrite) |
| Destructive | delete content/asset/fact | Not admitted as Agent op in V1 | Manual OV-09 only | — |
| Package install/update | any | Never by Agent | User completes OV-05 | Package manager rollback |
| External | publish/send/delete/automation | Never model-callable | Phase 07: user approval in OV-04 + provider policy; service executes; outcome reconciled | **No undo claimed** |
| Egress | raw media / photos / transcript to cloud | Never by default | Specific informed consent per §5 | Revocation stops future egress only |

"Safe draft creation" = creates a new object or new draft revision that no accepted state depends on. Anything that
changes what is currently approved, scheduled or exported is a mutation and needs OV-04.

## 5. Consent (explicit, specific, revocable)

| Consent kind | Covers | Asked via | Scope of grant | Default |
|---|---|---|---|---|
| `raw_media_egress` | Uploading original video/audio for any cloud processing | OV-06 consent | One asset, one purpose, one action | Denied; V1 subtitle workflow never needs it |
| `photo_analysis` | Location/reference photos analysed by a cloud model (Director DIR-02, location_assessment) | OV-06 consent | Per photo set, per purpose | Denied |
| `transcript_to_agent` | Sending transcript text (derived content) into a cloud Agent turn (e.g. "write a caption from this video") | Inline consent card (OV-06 variant) | Per action, or per project if the owner approves a remembered choice (OD-AB-09) | Denied: outcome summaries carry counts only |
| `optional_package_install` | Download/install of an optional package | OV-05 (existing; shows size) | Per package version | — |
| `sensitive_external_action` | Phase 07 sends/publishes | OV-04 approval + publishing policy | Per action | — |

Consent records live with the existing settings/consent mechanism of the workspace (no Agent-owned store), carry who,
when, what, purpose and expiry, and are checked by the Local Gate (`consent_required:<kind>` refusal otherwise).

## 6. Capability states the Gate distinguishes

`not_installed`, `incompatible`, `disabled` (user/policy turned off), `unavailable` (route/op NOT_IMPLEMENTED in this
build), `offline`, `busy`, `blocked:<gate>` (engine_activation_gate, gpu_not_admitted, provider_ineligible, legal gate),
`failed`, `ready`. Only `ready` (and `busy` → queued) dispatch; every other state is a truthful refusal with a remedy
(PRODUCT_GUIDANCE §4.1). An inactive tool is never advertised as executable.

## 7. Approval mechanics reused

- **Server proposals**: digest = SHA-256 of JCS `{scope, tool, ops, expires_at}`; decision consumes once, same
  transaction as the change, only if every target is at `base_rev/base_sha256`, else `stale`; subset approval via
  `op_indexes`. Unchanged.
- **Local draft → accepted revision** (subtitle/scene on the desktop): OV-04 shows the diff between the accepted
  revision and the draft revision; approval digest = SHA-256 of JCS `{scope, target RevisionRef, draft RevisionRef,
  diff_sha256}`; commit uses the 1.4.0 RevisionRef-bound approval (exact rev + sha256); a moved head → `stale`,
  nothing changes; the user may rebase (new draft) or discard.
- **Who approves**: the role holding `approve` for that brand (BRAND-04). The Agent cannot approve its own proposal;
  the approving click is the user's.
- **Undo**: reversible internal edits offer undo (existing `proposal.revert`; CP-K6 adds a direct route). Local
  revisions undo by proposing the previous revision as new head (same OV-04 path). External effects never claim undo.

## 8. Device/session binding and revocation

| Event | Effect on pending/active Agent work |
|---|---|
| Sign-out | Pending local actions refused; running local jobs continue only if the user chooses (local effect); no outcome sent for another account |
| Session expiry / grant revoked (`bbf_api_set_grant` 0) | No new sends; outcomes queued; AUTH-02 explains |
| Device unlinked / lost device | Server marks its pending actions `expired`; a later report from that device is refused (`device_unlinked`) |
| Role change mid-run | Server re-checks per call (existing); approvals re-check at decision |
| Workspace switch | §2 + EXECUTION_PROTOCOL §10 |

## 9. Runtime and asset trust: dependency on CR-002 (abstract, not frozen)

The Bridge consumes trust; it never implements it.

```
interface CapabilityTrust   (provided by the shared CR-002 / N-12 boundary; names illustrative)
  resolve_capability(cap_id, min_version)  -> { state, provider_package, version, table | none, reason }
  resolve_asset_pack(pack_id, version_req) -> { state, verified_root_ref | none, reason }
  acquire_identity_lease(provider)         -> lease | error   (held for the job's lifetime)
  operation_allowed(cap_id, op_name)       -> bool            (BBF_*_OPS membership + table {abi,size} check)
```

- Declarations (`agent/capabilities.v1.json`, help records) from a package are honoured only if
  `resolve_capability` says that package is the active verified provider. A path alone is not a trust boundary.
- Media, Director (F8 / IR-05), Subtitle and Semantic resolver proposals feed **one** coordinated CR-002 review; the
  Bridge adds no per-engine bypass.
- Until CR-002/N-12 acceptance: engine ops are `blocked:engine_activation_gate`; tests use fixture modules under the
  existing test trust only.

## 10. Prohibited capabilities (V1)

Unrestricted commands/shell, filesystem browse/read/write, arbitrary SQL, generic network/HTTP, DLL or path
arguments, MCP or external agents, UI automation (clicks, keystrokes), screen scraping/capture/OCR of the UI,
autonomous external publication/messaging/automation, automatic package download/install/update/activation, raw-media
egress without consent, GPU Director activation, V2 video editing.
