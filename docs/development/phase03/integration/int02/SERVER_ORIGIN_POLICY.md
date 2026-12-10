# Server-origin configuration policy (PH03-INT02 R2, F-INT-02) — OWNER APPROVED (ODR-INT02-02 / P03-D-25)

## Mechanism (implemented, controlled)
1. **User setting `api.origin`** (AUTH-01 → *Blueberry server*). The user types an exact origin; the UI accepts
   `https://host[:port]` (no path, query or user info) or `http://` only to `127.0.0.1`/`localhost` (local test servers —
   the same rule `bbf_api_new` enforces). It can be changed only while signed out (no session moves to another server).
   Saving writes the setting and **connects nothing**; the composition reads it only when the user signs in, registers,
   verifies, recovers, links, syncs or exports (`settings_origin`, `src/app/bbf_app_online.c`).
2. **Build-time default `BB_API_ORIGIN_DEFAULT`** (CMake cache string). **Empty in every stock build and in CI.** If set,
   CMake refuses anything but an exact `https://host[:port]`. It is only a default: the user's own setting overrides it,
   and it enables no network access by itself (startup stays offline; the grant comes from the user's action).
3. `status_json.server` tells the UI which origin is in effect and where it came from (`setting` / `build` / `none`).

Nothing hardcodes an endpoint: no production or staging hostname exists in the source tree.

## Approved policy (exact non-empty default still requires owner approval)
| Build | `BB_API_ORIGIN_DEFAULT` | Who may set it | Notes |
|---|---|---|---|
| Engineering / CI (all current workflows) | empty | — | users (and tests) enter a server explicitly |
| Staging build | the owner-approved staging origin | owner, in a dedicated workflow input | https only, real public CA or owner-approved trust; never a test CA |
| Production build | the owner-approved production origin | owner, at release time (with DEC-009 signing decision) | https only; same build otherwise identical |
Conditions: the default is recorded in `BUILD_CONFIG.txt`; changing it is a release decision; no build ever embeds
credentials or trust anchors; test-only trust (R5 throw-away CA) exists only inside a disposable CI runner.

## Owner decision — ODR-INT02-02 / P03-D-25
Mechanism and table approved. Exact staging and production origins are not yet authorized; until separately approved all builds ship with an empty default. Preserve signed-out-only edits, explicit user network authority, TLS validation, and no embedded credentials/test trust.
