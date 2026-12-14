# PH04-AB01 — Product knowledge and guidance (D3)

Status: **DESIGN PROPOSAL.** Record formats, file locations and ids are conceptual until reviewed by B-UI (owner of
`src/ui`, i18n catalogs, router) and the module owners who contribute records.

## 1. Goals (owner direction §2)

The Agent must: explain what Blueberry does; guide a new user through setup; explain the current screen; explain why
a capability is unavailable; suggest the correct next step; navigate to the right surface with intent; offer a guided
walkthrough; execute an admitted action when asked. In EN and FA, RTL-correct, keyboard-accessible, deterministic and
usable offline without a model or paid request. It must never invent a route, button, label, requirement or module.

## 2. Architecture: one knowledge source, two consumers

```
 Help index (data, versioned) ─┬─► Local Guidance Engine (deterministic; offline; signed-out)  ─► OV-01 / AGENT-01 help cards
  core records + module records │                                                               ─► walkthrough overlay
  + live state explainers       └─► Cloud Agent (as untrusted reference data, by id)            ─► generated answer that may
                                                                                                    only cite help ids/route ids
                                                                                                    the desktop resolves
```

- The **index is the single source of truth** for names of routes, anchors (buttons/fields), capabilities and
  prerequisites. The cloud model never receives free-form UI knowledge it could paraphrase into invented labels; it
  receives `help_id`s, route ids and anchor ids, and the desktop renders their labels from the local catalog.
- **Live state** (route availability, `bbf_caps` states, sign-in/sync state, package versions, setup facts) is read
  at render time by deterministic explainers, never stored in help text.

## 3. Help index data model (conceptual)

Location: core records in `assets/help/core.v1.json`, strings in the shared i18n catalogs (`assets/i18n/{en,fa}.json`,
consistent with IR-L-06); module records inside each module package under `agent/help.v1.json` (+ its string table),
loaded only from verified, installed packages.

```json
{ "schema": "blueberry.help.v1", "source": "core|<package_id>@<version>", "index_version": "2026.12.1",
  "records": [
    { "help_id": "sub.create_from_video", "kind": "task",
      "title_key": "help.sub.create_from_video.title", "summary_key": "…",
      "routes": [ { "route_id": "SUB-01" }, { "route_id": "SUB-02", "params": ["id"] } ],
      "anchors": [ "SUB-01.import", "OV-10.model_select", "SUB-02.preview" ],
      "requires": [ { "kind": "capability", "op": "subtitle.draft_from_media" },
                    { "kind": "setup", "fact": "workspace_open" } ],
      "steps": [ { "text_key": "…", "route_id": "SUB-01", "anchor": "SUB-01.import" },
                 { "text_key": "…", "route_id": "OV-10", "anchor": "OV-10.model_select" } ],
      "agent_ops": [ "subtitle.draft_from_media" ],
      "keywords_key": "help.sub.create_from_video.kw",
      "since": "1.0.0", "until": null } ] }
```

Record kinds: `overview` (what Blueberry / a module does), `screen` (one per route id, 46 screens + 11 overlays),
`task` (how-to), `glossary`, `troubleshoot` (one per reason code), `walkthrough` (ordered anchors), `onboarding`
(setup graph nodes).

### 3.1 Anchors

An anchor is a stable id for a real control (`<ROUTE>.<name>`), registered by the view that owns it, with its label
key and its enabled/disabled state + reason code. Anchors are the only things guidance can highlight or describe.
Views register anchors through a small B-UI registry (conceptual `bb_anchor_register`), the same objects used for
UIA names, so accessibility and guidance cannot drift.

## 4. Guidance capabilities (all local, deterministic)

| Need | Mechanism |
|---|---|
| What is Blueberry? | `overview` records (product, each module), shown as a help card; links to the sidebar routes that are AVAILABLE in this build; NOT_IMPLEMENTED modules labelled "not in this version" |
| Initial setup | Onboarding graph: `sign_in?` (optional; local-first) → `workspace_open` (AUTH-03/AUTH-04) → `brand_profile_reviewed` (BRAND-01) → `first_content` (PLAN-04) → optional modules (OV-05). Facts come from storage/composition, not from chat. Mirrors the HOME-01 empty-workspace checklist (single data source) |
| Explain current screen | `screen` record for the active route + live anchor states |
| Why unavailable | Deterministic explainer: `(op|route|anchor) → state → reason_code → troubleshoot record + remedy` (table §4.1) |
| Next step | Onboarding graph + current route's `task` records whose `requires` are satisfied; blocked ones explained |
| Navigate with intent | `ui.navigate` (router-validated route id + params + focus anchor); user click required for Agent-originated navigation unless the user asked |
| Guided walkthrough | User-started overlay that highlights anchors step by step; the user performs each action; Next/Back/Exit; stops truthfully if an anchor is absent |
| Execute when requested | The card offers "Do it for me" only when `agent_ops` are ready in the catalogue and the mode permits; otherwise "Show me how" |

### 4.1 Reason codes → remedy (deterministic explainer)

| Source state | reason_code | Remedy shown | Never |
|---|---|---|---|
| Route `NOT_IMPLEMENTED` | `not_in_this_version` | Explain; manual alternative if any | Suggest download |
| `BBF_CAP_NOT_INSTALLED` | `module_not_installed` | Package name, version, download size → OV-05 (user confirms) | Auto-install |
| `BBF_CAP_INCOMPATIBLE` | `module_incompatible` | Update via SET-02/OV-05 | Force load |
| `BBF_CAP_FAILED` | `module_failed` | Diagnostics SET-05, retry load | Hide |
| `BBF_CAP_BLOCKED` (gate) | `blocked_gate:<gate>` (e.g. `engine_activation_gate`, `gpu_not_admitted`, `provider_ineligible`) | Plain explanation; manual path | Claim it will work |
| `BBF_CAP_BUSY` | `module_busy` | Job Center OV-03 | Queue silently |
| Offline / server unreachable | `offline` | Local help mode; what still works | Send later silently |
| Signed out / no `api.origin` (F-INT-02) | `not_signed_in` / `no_server_configured` | AUTH-01 | — |
| Grant revoked / session expired | `session_expired` | AUTH-02 | — |
| Role lacks action | `insufficient_permission` | Who approves (BRAND-04) | — |
| Consent missing | `consent_required:<kind>` | OV-06 consent | Assume consent |
| Quota | `quota_exhausted` | Quota state from `/agent/capabilities` | Paid fallback (`paid_fallback: false`) |
| Discovery G01 | `discovery_source_unavailable` | Manual references DISC-02 | Scrape |

## 5. Search and ranking (offline, deterministic)

- Tokenisation over title, summary and keyword strings of the active locale **and** the other locale (users mix FA/EN).
- Persian normalisation: Arabic ي/ك → ی/ک, remove tatweel and diacritics, ZWNJ-insensitive matching, Persian/Arabic-
  Indic digits → ASCII; Latin lower-casing. Same normalisation rules as the server's `normalize_for_match` (documented
  once, implemented natively).
- Ranking: exact anchor/route id match → title → keywords → summary; ties broken by record order. No embeddings, no
  model, stable across runs (AG-BRIDGE-01 offline determinism).
- Budget: index ≤ 1 MiB per locale for core; lookup < 50 ms on the reference machine.

## 6. Contribution model (every module, every phase)

Each module delivery (Director, Media/ASR, Subtitle/Semantic, Render, Publishing, Analytics) must ship, in its package:

1. `agent/capabilities.v1.json` — op declarations (TOOL_MATRIX rows it owns): schemas, effect class, required
   capability ids/versions, limits, cancel semantics, outcome summary keys, manual twin anchors, help ids.
2. `agent/help.v1.json` + EN/FA strings — `screen` records for its routes, `task`, `troubleshoot` (one per reason code
   it can produce), optional `walkthrough`.
3. Anchor registrations in its views for every anchor referenced.
4. Tests: catalogue consistency (below), refusal tests for each non-ready state, FA/RTL screenshots of its help cards.

Records from a package are loaded only when that package is installed and verified (shared trust path); uninstalling
removes them. Core keeps a minimal `overview` + `troubleshoot` record for every module so "what is X / why can't I"
works before installation.

## 7. Anti-invention controls (AG-BRIDGE-06)

| Control | Enforcement point |
|---|---|
| CI catalogue check: every `route_id` exists in `NAVIGATION_ROUTING.json`; every anchor is registered by a view in the build (anchor manifest emitted by the UI build); every `agent_ops` entry exists in a declaration; every string key exists in EN and FA | Build/CI (new check script owned by B-UI; data-only inputs) |
| Router validation of every navigation (id, params) and route state | Runtime |
| Cloud answers render route/anchor/help references only through ids the desktop resolves; an unknown id renders as "unknown reference" and is logged, never as a link | Agent UI block renderer |
| Model instruction + server post-check: help text from the model must cite `help_id`s; free-text UI labels in quotes are not rendered as actionable | Server orchestrator (prompt) + desktop renderer |
| Disabled actions are never offered as buttons; offered as explanation with reason code | Guidance Engine |
| Release gate: at the exact release revision, the catalogue and the help index are generated, hashed and recorded with the build | Release (Phase 09) |

## 8. Locale, RTL and accessibility

- EN and FA for every record; FA reviewed by the owner (same process as IR-L-06). Missing FA string = CI failure,
  not a runtime fallback.
- RTL: help cards and walkthrough callouts mirror layout; route ids, file formats and Latin product names are wrapped
  in bidi isolates; numbers per locale setting.
- Keyboard (OD-AB-13 as amended; checked against the shell shortcut registry: Ctrl+K search, Ctrl+J dock,
  Alt+←/→ router history, Ctrl+Shift+L showcase): F1 opens local help with focus in its search field; Tab order
  through cards; Enter activates the primary action; Esc closes a walkthrough; walkthrough Next/Back/Exit are
  buttons in the callout (PageDown/PageUp step only while the callout has focus, so router history keys are never
  shadowed); focus returns to the composer on exit.
- Screen readers: each card has a UIA name/description from the same strings; walkthrough step changes are announced
  (live region); highlighted anchor receives programmatic focus only after the user presses Next.
- Visual: accepted design system (VISUAL_DIRECTION, THEME_AND_BRANDING); highlight uses the focus ring token, no new
  colours.

## 9. Offline and signed-out behaviour

Everything in §4 works signed-out and offline, including onboarding and explanations of unavailable cloud features.
"Do it for me" is offered offline only for local ops whose declarations are local-only (e.g. `subtitle.draft_from_media`
when its modules are ready) **and only through the manual UI** in Phase 04–06: offline the composer cannot reach the
cloud planner, so local execution without the cloud is a manual action triggered from the help card's button — the
same button the user would press in the module (OD-AB-08 asks whether a local-only "intent → op" mapping without a
model is wanted in V1).

## 10. Versioning

`index_version` = app help version + sorted list of `(package_id, version, help_sha256)`; included in the capability
snapshot so the server knows which help ids exist on the desktop. A help record has `since/until` app versions; records
referencing removed routes fail CI.
