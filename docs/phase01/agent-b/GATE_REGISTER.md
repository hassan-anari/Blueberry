# Gate Register — Phase 01B (agent B)

Revision 0.1.0-01B | 2026-12-04. Status values: OPEN (not started), IN PROGRESS, EVIDENCE PARTIAL, BLOCKED (external), PASSED (live evidence), FAILED.
**No gate owned by agent B is PASSED.** Documentation and mock tests are recorded as partial evidence only.

| Gate | Status | Evidence collected | Missing to close | Blocker / owner action | Fallback |
|---|---|---|---|---|---|
| **G02 Meta account** | **BLOCKED** | Path comparison and recommendation (Instagram Login, v25.0); OAuth/state/token prototype + tests; scope list; App Review requirements; webhook signature prototype | Real developer app, verified legal entity, eligible region, OAuth with test account, live signed webhook, Advanced Access decision | Legal eligibility under Meta Commercial Terms (embargo clause); Business Verification; HTTPS domain | Disable online integrations; local production + manual export |
| **G03 Publication** | EVIDENCE PARTIAL | Endpoint/spec matrix; validation; scheduler; container lifecycle; reconciliation; 33 publishing tests (errors, timeouts, retries, expiry, crash points, cancel/reschedule, recurrence, token loss) | Live image/reel/carousel/story publish per account type (Business + Creator); quota_total value; carousel max; re-publish behaviour; scheduled Reel while desktop off on real infra | G02; test accounts; hosting | Manual export with honest status |
| **G04 Messaging** | EVIDENCE PARTIAL | Window/private-reply/consent rules encoded; evaluator + idempotent executor; webhook dedupe; duplicate-delivery and ambiguous-send tests | Live comment private reply, public reply, incoming DM, window rejection, webhook delivery/retries, rate limits, opt-out and handoff on real account | G02; Live-mode app; Advanced Access for comment webhooks; "Allow access to messages" | Disable unsupported rule types |
| **G05 Advanced automation** | EVIDENCE PARTIAL | Rich format limits documented; follow-status tri-state; reminder policy; first comment; timed deletion UNSUPPORTED → reminder | Live rendering of ice breakers/menu/templates/quick replies; follow-field availability; marketing opt-in on Instagram Login (UNCONFIRMED) | G02; Meta clarification on marketing messages | Supported subset + labelled manual fallback |
| **G06 Analytics** | EVIDENCE PARTIAL | Metric availability by media type; deprecations; freshness/retention; normalised contract; ID linkage; tests for zero vs missing vs unsupported | Live per-type metric enumeration; follower_count/online_followers; Creator vs Business differences; 48 h delay observation | G02; test account with ≥100 followers | Show available subset with nulls |
| **G12 Offline/sync (B's parts)** | EVIDENCE PARTIAL | Resumable upload (resume, gap, retransmit, torn tail, hash mismatch, expiry); approval-bound durable asset; publish idempotency via container; first-comment idempotency; automation idempotency keys; webhook dedupe; crash-point tests | Real object storage + PostgreSQL run; multi-worker lease contention; clock skew; desktop client side of upload | Phase 02 infra | Explicit BLOCKED/UNKNOWN states |
| **G-NH NovinHub verification** (new, proposed) | OPEN | Public audit of 50 capabilities + API reference | Account-level observation of Instagram behaviour | Owner authorisation of a trial/paid account | Keep claims at "documented (public)" |

## Live case register

| ID | Case | Features | Status |
|---|---|---|---|
| L-01 | OAuth connect Business test account | SOC-001/002 | BLOCKED |
| L-02 | OAuth connect Creator test account | SOC-001 | BLOCKED |
| L-03 | Token refresh after ≥24 h | SOC-003 | NOT RUN |
| L-04 | Deauthorize + data deletion callbacks | SOC-004, ACC-011 | BLOCKED |
| L-05 | Publish image | PUB-001 | NOT RUN |
| L-06 | Publish reel with cover | PUB-002/007 | NOT RUN |
| L-07 | Publish carousel 10 and 11–20 items | PUB-003 | NOT RUN |
| L-08 | Publish story image/video | PUB-004 | NOT RUN |
| L-09 | Re-publish same container rejected | PUB-017 | NOT RUN |
| L-10 | Scheduled Reel while desktop off | PUB-010 | BLOCKED (hosting) |
| L-11 | First comment | PUB-008 | NOT RUN |
| L-12 | Comment webhook → private reply → public reply | AUTO-001/002 | BLOCKED |
| L-13 | Second private reply rejected; >7 d rejected | AUTO-001 | BLOCKED |
| L-14 | DM keyword reply; out-of-window rejection | AUTO-003 | BLOCKED |
| L-15 | Follow fields before/after user message | AUTO-011 | BLOCKED |
| L-16 | Ice breakers, menu, quick replies, templates render | AUTO-007..010 | NOT RUN |
| L-17 | Media/account insights per type | ANL-001/002/007 | NOT RUN |
| L-18 | Webhook duplicate delivery observed | SOC-005 | BLOCKED |
| L-19 | Rate-limit headers captured | SOC-007 | NOT RUN |
