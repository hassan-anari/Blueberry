# PH03 Core and Network — independent acceptance review of PR #36 (E-QA)

| Field | Value |
|---|---|
| Reviewed PR | #36 `phase03/core` → `phase03/integration` |
| Reviewed candidate HEAD | `d39267b3ac8f8039598fc47ca212c729f497ec14` |
| Tested implementation | `196ab4413c130de0e3db48755f3a16ce3ea2d049` (`d39267b` adds only `docs/development/phase03/contracts/PH03-CR-002.md`) |
| Integration baseline | `823c40a62c5a132a29c6cbaee1296cb4587d6d27` |
| QA branch / Draft PR | `phase03/qa-core` → `phase03/integration`, PR #37 |
| QA head tested on Windows | `ab9bef49054bad834414eac8718748291a33c059` = candidate + QA-owned files only (no diff in `src/`, `include/`, `CMakeLists.txt`, `cmake/`, `tools/`, `.github/` vs `196ab44`) |
| Verdict | **NO-GO for integrating PR #36 as is** — one material defect (QA-PH03-01, High). GO after the finite remediation below and a green `qa_ph03_core` on Windows. |

## 1. Evidence read
AGENTS.md; contracts/v1/SPEC.md §3, §4.2–4.7, §5.3–5.5, §8, §9; docs/backend-v1/DESKTOP_API_REQUIREMENTS.md and
HANDOFF.md; A-CORE HANDOFF; PH03-CR-001; PH03-CR-002; PHASE02_DISPOSITION_REGISTER N-7/N-11/N-12 and
G3_FINAL_ACCEPTANCE N-7/N-11/N-12. Source reviewed: `src/platform/bbf_net.c` (grants), `src/app/bbf_app.c` (shutdown order),
`src/platform/bbf_net_internal.h`, `include/bbf/bbf_api.h`, `src/net/bbf_api.c`, `bbf_api_sse.c`, `bbf_api_reconcile.c`,
`bbf_api_cred.c`, and the A-CORE tests under `tests/net/`.

## 2. CI and artifact provenance (author's evidence)
- Run [48231018868](https://github.com/hassan-anari/Blueberry/actions/runs/48231018868) (`pull_request`, head `196ab44`):
  release / debug-asserts / stubs all **success** on `windows-2025`.
- It built the PR merge ref `0f3d15a8a39576598543e98d1ffc5608312dc8f0`: parents `823c40a` + `196ab44`, and the GitHub
  compare `196ab44...0f3d15a8` shows **no file differences** (tree-identical to the tested implementation).
- Engineering artifact `blueberry-ph03-win64-0f3d15a8a395` (id 16250072854): Actions digest
  `sha256:a32b3016bb8871bd373ba5d4d7fb6c30c15ae28018f41f24f30fcd88611d59ba` re-verified by download. Inner ZIP
  `338a33422257085c8169c834b314b79728fb4769a8faac168a8ee83124314750`, `blueberry.exe`
  `fa4a4163bc635810d3020d89150d4a8ffc1a34e20f821fa09a3d9451b1055a1a` match `evidence/SHA256SUMS.txt`;
  `ENGINEERING_BUILD.txt`, `smoke_version.txt`, `build_config.txt` and `toolchain.txt` all name source `0f3d15a8…`,
  contract 1.3.0, locked toolchain (lock sha256 `bf0b0b5e…`). Unsigned, "NOT A RELEASE". Provenance: **consistent**.
- Release ctest log: 103/103 passed, 0 skipped; markers `grants=checked backend=winhttp`, `api_transport=checked
  backend=winhttp`, `credential_store=credential-manager`, `refresh_single_flight=5/5 calls=1`, `n7_join_after_revoke_s=0.015`,
  `sse_fixture_cases=23`, `reconcile_vectors=14`; Phase 02 E suites cr002 126/0 and cr003 17/0 PASS.
- Gaps in that evidence (why independent tests were needed): N-7 is exercised only synthetically (own thread +
  `bbf_net_revoke_all` + join), never through `bbf_app_shutdown`; refresh single-flight only on the happy path (no
  cancellation, no refresh failure); the Credential Manager check is a round trip through the client (record type,
  persistence, rotation and deletion are not inspected); no concurrent SSE identities; no origin-validation negatives.

## 3. Independent tests (`tests/acceptance/qa_ph03_core.c`, suite `ph03_core`)
Own loopback server (refresh-family model with reuse detection per SPEC §3), real platform backend, strict on
`src/net/bbf_api.c`. Windows results: §6.

| Area | Cases | Linux fixture backend | Windows WinHTTP (run 48235148780, all 3 configs) |
|---|---|---|---|
| N-11 grants (other holders, legacy mapping, last-release abort, 256 bound/BUSY, never-reused ids, 8×1000 concurrent churn under a held grant, revoke_all, legacy after revoke) | N11-01..14 | PASS | PASS |
| N-7 through the composition root: in-flight transfer aborted by `bbf_app_shutdown`, grant revoked, source order revoke → UI free → drain → pool free | N7-02..04 | PASS | PASS |
| Offline startup: no authority after `bbf_app_init` | OFF-01 | PASS | PASS |
| Bearer/credential isolation: signed-in storage download carries no Authorization/Cookie; transfer to API origin, userinfo, host-prefix, bearer transfer, forbidden/injected TransferTarget headers refused; same-origin 307 refused and not followed | ORG-01..06, ORG-10 | PASS | PASS |
| API origin validation (config) | ORG-07, ORG-08 | **FAIL** (QA-PH03-02), ORG-07b fail-closed PASS | **FAIL**, ORG-07b PASS |
| Bounds without Content-Length, total timeout, cancel latency | BND-01..03 | PASS | PASS |
| Refresh under cancellation | RF-01 | **FAIL** (QA-PH03-01), deterministic 3/3 | **FAIL** (calls=2 reuse=1 signed_in=0) |
| Refresh failure (500, dropped) keeps the session and recovers with one refresh; replay bounded to one; keyless effectful bearer requests refused; keyed replay keeps the key; logout never replayed | RF-02..08 | PASS | PASS |
| Real Credential Manager record (GENERIC, LOCAL_MACHINE, user = account id, blob = current refresh token only, rotation, no access token in any blob, restore, forget deletes) | CM-01..05 | UNAVAILABLE-BY-CONFIG | PASS (real Credential Manager) |
| SSE: two identities concurrently, watermark + duplicates, unknown type, foreign-stream frame, invalid UTF-8, missing watermark, queue-4 backpressure over 200 frames | SSE-01..07 | PASS | PASS |
| Recovery driver: buffer during snapshot, last = W, idempotent drain, gap, overflow, bounded attempts → degraded, replay, reset without Last-Event-ID and no reset loop, must_understand | RCV-01..10 | PASS | PASS |
| Reconciliation: 22 hand-written ReconcileResult vectors (exact ACK, head advanced, delete digest, evidence rules, not_applied consistency, superseded/same_effect, unknown state, tampered key, malformed) + query rule | REC-ALL, REC-23 | PASS | PASS |

## 4. Material defects

### QA-PH03-01 — High — refresh is not single-flight when a waiting request is cancelled (session family revoked)
- **Source:** `src/net/bbf_api.c` `refresh_tokens()` (wait loop `while (a->refreshing && !a->closing && !r->cancel)`).
  When `r->cancel` ends the wait while another refresh is still in flight, the function falls through, sets
  `a->refreshing = 1` and sends a second `POST /auth/refresh` with the same, about-to-be-rotated refresh token (its hop
  uses a private `tmp.cancel = 0`, so the user's cancel does not stop it). When either refresh finishes it clears
  `refreshing`, so further waiters can start more refreshes.
- **Contract:** SPEC §8 "Refresh is single-flight"; SPEC §3 "reusing a rotated token revokes the session family".
- **Effect:** an ordinary UI cancellation (navigating away, closing a view) during an access-token refresh signs the user
  out: the server detects reuse, answers `session_revoked`, the client erases tokens and deletes the stored credential.
- **Reproduction:** `qa_ph03_core` RF-01: sign in, expire the access token, refresh endpoint delayed 1.2 s; submit two
  bearer GETs 150 ms apart; cancel the second after 350 ms. Observed: `refresh calls=2 reuse=1 signed_in=0`
  (expected 1 / 0 / 1). Deterministic.
- **Remediation validated locally (not committed):** return `BBF_CANCELLED` right after the wait loop when
  `r->cancel` is set (one line). With it RF-01 passed and `test_api_transport` still passed; the implementation was then
  restored unchanged.

### QA-PH03-02 — Low — API/storage origin validation accepts loopback-prefixed hosts over plaintext http
- **Source:** `src/net/bbf_api.c` `origin_ok()`: the loopback exception uses prefix comparisons
  (`strncmp(h, "127.0.0.1", 9)`, `"localhost"`, `"[::1]"`), so `http://127.0.0.1.evil.invalid` and
  `http://localhost.evil.invalid:8080` are accepted by `bbf_api_new` as an API (or storage) origin.
- **Contract:** DESKTOP_API_REQUIREMENTS "Exact scheme/host/port check with canonical parsing"; `bbf_api.h` "http:// only
  to loopback fixtures".
- **Effect:** configuration-time only, and it **fails closed**: the shared `bbf_net_url_policy` refuses every request on
  such an origin (ORG-07b: BBF_E_FORBIDDEN), so no bearer token leaves the process. Not exploitable as shipped; it is a
  validation gap in the reviewed boundary.
- **Reproduction:** `qa_ph03_core` ORG-07, ORG-08.
- **Remediation:** after the scheme, require the authority to be exactly `127.0.0.1`, `localhost` or `[::1]`, optionally
  followed by `:<port>` and nothing else, for plaintext http.

No other material defect was found. Not reported as defects (non-blocking observations):
- O-1: `bbf_net` (package) requests carry no grant; they are bound to the authorised period. After B's migration,
  releasing an action's grant aborts its transfer only when it was the last grant; B must keep cancelling its own
  operations with their cancel flag (it already does). Documented behaviour (P03-D-05).
- O-2: a fresh SSE subscription without `Blueberry-Event-Seq` (server contract violation) is tracked from 0; the first
  frame is reported as a gap and nothing is applied (SSE-06): fails safe.
- O-3: after a refresh transport failure whose request may have reached the server, the next refresh re-presents the
  same token; if the server had rotated it, SPEC §3 reuse detection revokes the family. Protocol-inherent; recovery is
  sign-in.

## 5. Integration obligations (documented, not defects of the reviewed implementation)

| Obligation | Owner | Blocks integrating #36 | Blocks feature activation | Blocks final Phase 03 acceptance |
|---|---|---|---|---|
| B: migrate `bb_shell_packages.c` from `bbf_net_authorize` to per-action grants (N-11 closure for the UI) | B | No — the core keeps single-caller legacy behaviour; concurrent UI actions still share one legacy grant (Phase 02 behaviour, fails closed) | Yes — per disposition register N-11 must be closed before real backend/network operations are enabled | Yes |
| B/composition: drain `bbf_api_poll` on the UI thread, recovery driver per scope stream | B | No — `bbf_api` has no consumer in the tree; nothing calls it | Yes (no backend feature without it) | Yes |
| C: outbox transitions consume `bbf_api_reconcile_decide`; sync metadata per SPEC §4.7 | C | No — the decision function is pure and unused | Yes (sync) | Yes |
| F/E: native contract 1.3.0 → 1.4.0 in one commit (header + `validate.py` + `qa_cr003`) | A + F + E | No — 1.3.0 is asserted exactly by accepted F/E checks; the additions are additive | Yes — before any consumer outside A depends on `bbf_api.h` | Yes |
| N-12: single pm owner for the trust gate | D (+A) | No | Yes — native engine packages only | Yes (Phase 03 task board item) |
| PH03-CR-002 | A + D | No — documentation only (`d39267b` adds one `.md`; nothing compiled) | Yes — not before N-12 acceptance | Only as far as Phase 03 scope includes it |

## 6. Windows execution of the independent suite
Run [48235148780](https://github.com/hassan-anari/Blueberry/actions/runs/48235148780) (`workflow_dispatch`, `ref` =
`ab9bef49054bad834414eac8718748291a33c059`, `windows-2025`, locked MinGW-w64 UCRT64 toolchain, `backend=winhttp`):

| Job | CTest | `qa_ph03_core` | Evidence artifact (Actions digest) |
|---|---|---|---|
| [release](https://github.com/hassan-anari/Blueberry/actions/runs/48235148780/job/148068281071) | 103/104 pass; only `qa_ph03_core` fails | 61 PASS, 3 FAIL (RF-01, ORG-07, ORG-08) | `blueberry-ph03-evidence-release-1` `sha256:d5c406403730a569a1d9d4141a7e0130cf8128768331f419180810a1e65694bd` |
| [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48235148780/job/148068280627) | 103/104 pass; only `qa_ph03_core` fails | same 3 FAIL | `blueberry-ph03-evidence-debug-asserts-1` `sha256:fd45487daccf091468af99f4799287b344827bac4d10aded3547dda3930fd5d5` |
| [stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48235148780/job/148068280909) | 57/58 pass or configuration skips (pre-existing UNAVAILABLE/BLOCKED-by-config suites); only `qa_ph03_core` fails | same 3 FAIL | `blueberry-ph03-evidence-stubs-1` `sha256:7193a9bb9c15673b86c7a729d9388f001a7f86e3bb8a6c7cf929917668091f1b` |

The job conclusion is "failure" **only** because of the QA findings above; every A-CORE and Phase 02 suite passed on the
exact candidate in release and debug-asserts. Real Windows measurements: N-11 last-release abort 0.030 s (release) /
0.031 s / 0.006 s; N-7 abort through `bbf_app_shutdown` 0.016 s / 0.032 s / 0.011 s; revoke_all on a `bbf_api` request
0.031 s; cancel 0.030 s; SSE queue-4 backpressure 200/200 frames, max 4 per poll. **Credential Manager CM-01..05 PASS on
real Windows** (GENERIC, CRED_PERSIST_LOCAL_MACHINE, user = account id, blob = current refresh token, rotation persisted,
no access token in any `Blueberry/*` blob, restore on a new client, forget deletes). RF-01 reproduced identically on
WinHTTP: `calls=2 reuse=1 signed_in=0`.

An earlier dispatch [48234698347](https://github.com/hassan-anari/Blueberry/actions/runs/48234698347) on `92900f8` failed
at compile time in the QA test itself (MinGW `winsock2.h` include order, `-Werror`); fixed in `ab9bef4`. No
implementation file was involved.

## 7. Remediation list (finite)
1. **R-1 (QA-PH03-01, required for GO):** in `refresh_tokens`, a request whose cancel flag ends the wait returns
   `BBF_CANCELLED` without starting a refresh; keep `refreshing` owned by the one refresher. Add a regression case to the
   A-CORE suite (or rely on `qa_ph03_core` RF-01).
2. **R-2 (QA-PH03-02, Low):** exact loopback authority in `origin_ok`. Fix with R-1, or the owner records an explicit
   deferral (then ORG-07/08 stay a tracked FAIL).
3. Re-run `phase03-build` (workflow_dispatch, exact new SHA) on the fixed head merged with `phase03/qa-core`;
   GO when `QA-SUMMARY suite=ph03_core … fail=0` in release, debug-asserts and stubs and the A-CORE markers still hold.

## 8. Component acceptance vs complete Phase 03 acceptance
This review covers the **component** only: N-7 and the N-11 core, the PH03-CR-001 client, SSE tracker, recovery driver and
reconciliation boundary. After R-1 (and R-2 or its deferral) it can be **component-accepted** and integrated. It is **not**
Phase 03 acceptance: N-11 is closed for the UI only after B's migration, `bbf_api` is not yet consumed by the UI or
storage, the contract version bump is pending, N-12 is open, CR-002 is preparation only, and no live backend has been
exercised (loopback fixtures only; a CI fixture is not production provider approval).
