# CR-002 review (E-QA, 2026-12-08) — verdict **CR-002-NO-GO**

| Item | Value |
|---|---|
| Candidate | PR #21, `phase02/core-cr002@3c2f22cf27abfddd26b1f0048e9398ac683d84cc` (contract v1.2.0) |
| Base | `phase02/integration@57cd39ad354ce4b2e53408ead2b2e2ca36c7c40a` (CR-001 / contract v1.1.0 ACCEPTED; not reopened) |
| QA suite | `phase02/qa@045c671a1b4f1a741f9bd78143013804c7f29f7b` (`tests/acceptance/qa_cr002.c`) |
| Review commit | R7b `dfaa4caa490e970a79feb15bf522b9fc3ec54764` (REVIEW-ONLY, not for merge). Parents `3c2f22c` and `045c671`. Verified: tree outside `tests/acceptance` is byte-identical to `3c2f22c`; `tests/acceptance` is byte-identical to `045c671` |
| Windows CI | [run 48080352920](https://github.com/hassan-anari/Blueberry/actions/runs/48080352920), workflow_dispatch `ref=dfaa4ca` |

## Provenance of this document
This document was **reconstructed** on 2026-12-08 from the remote source (`3c2f22c`, `045c671`, `dfaa4ca`), the public CI logs of run 48080352920 and the owner's finding list F-24..F-32. No unpublished draft from the earlier session was available or used. Every claim below cites a log line or a source line in `3c2f22c`.

## CI result (run 48080352920, all three configs)
| Config | Job | ctest | qa_cr002 |
|---|---|---|---|
| release | 147526390057 | 36/37 passed; skipped: storage, settings, packages, ui, storage_mp (BLOCKED: v1.0.0 stubs in tree); failed: qa_cr002 | **69 PASS / 1 FAIL** (NH-01) |
| debug-asserts | 147526389511 | 36/37; same skips; failed: qa_cr002 | **69 PASS / 1 FAIL** (NH-01) |
| stubs | 147526390025 | 35/36; skipped also qa_crypto (UNAVAILABLE-BY-CONFIG, expected); failed: qa_cr002 | **69 PASS / 1 FAIL** (NH-01) |

All other executed E suites PASS (abi 49, crypto 26 / 17+UBC, net_policy 69, platform 30, jobs 16, jobs_list 13, version 17, host 28, dll 15/14, app 8). The five skipped suites are BLOCKED by configuration on this tree (C/D v1.0.0 stubs), not by CR-002, and are not counted as PASS. Heavy CI was not part of this dispatch; CR-002 does not need it for a NO-GO.

Evidence excerpts: `evidence/cr002/win-dfaa4ca-{release,debug-asserts,stubs}-<job>-qa_cr002.log`. SHA-256 of the full downloaded job logs: release `21d8e79e…2d44913`, debug-asserts `60d7537d…b504d57`, stubs `d48b8889…a428f878`.

## Findings
Classes: **R** = reproduced on Windows CI; **S** = static inspection of `3c2f22c` only (not executed); **Rec** = recommendation / hardening, not a defect against the v1.2.0 text.

| ID | Sev | Class | Blocking | Summary |
|---|---|---|---|---|
| F-24 | P0 | R (Accept) + S (If-None-Match) | **yes** | CR/LF header injection |
| F-25 | P1 | S | **yes** | WinHTTP security-option calls unchecked |
| F-26 | P0 | R | **yes** | writer through a hard link modifies another file |
| F-27 | P1 | R | no | revocation does not stop an in-flight request's redirects / body |
| F-28 | P1 | R | no | duplicate keys accepted in the activation record |
| F-29 | P1 | S | no | `OpenProcess` failure treated as process exit |
| F-30 | P2 | S / Rec | no | no certificate revocation checking |
| F-31 | P2 | S / Rec | no | 8 GiB ceiling in the generic transport adapter |
| F-32 | P2 (reassessed) | S / Rec | no | locality check and open are not atomic |

### F-24 — CR/LF injection in Accept and If-None-Match (P0, blocking)
- **Reproduced:** `[FAIL] cr002/NH-01` in all three configs. `rq.accept = "text/plain\r\nX-QA-Injected: 1"` returned `BBF_OK` and the fixture server received `X-QA-Injected` as a separate request header.
- **Source:** `src/platform/bbf_net_winhttp.c:183-187` formats `Accept: %s\r\n` and `If-None-Match: %s\r\n` with no character validation and passes the block to `WinHttpAddRequestHeaders`, which splits on CR/LF. `If-None-Match` uses the identical path (static; NH-01 only exercised Accept). The values are also silently dropped above 200/150 bytes instead of refused.
- **Impact:** any caller-controlled ETag (e.g. a value echoed from a catalogue response) can add arbitrary headers (Authorization, Host, Range) to requests made under the user's authorization.
- **Required:** reject (BBF_E_ARG, nothing sent) any value containing CR, LF, NUL or other control characters (< 0x20 except HTAB, and 0x7F), and refuse over-length values instead of dropping them. Same rule in the POSIX fixture backend.

### F-25 — unchecked WinHTTP security-related option calls (P1, blocking)
- **Static:** `bbf_net_winhttp.c:174-177`: `WinHttpSetOption(WINHTTP_OPTION_DISABLE_FEATURE, REDIRECTS|COOKIES|AUTHENTICATION)` and `WinHttpSetOption(WINHTTP_OPTION_AUTOLOGON_POLICY, HIGH)` ignore their return values; `WinHttpAddRequestHeaders` (:187) and `WinHttpSetTimeouts` (:167) are unchecked too.
- **Impact:** the contract (CR-002 §Disabled) states redirects, cookies, authentication and auto-logon are disabled. If a call fails the request still proceeds with WinHTTP defaults (automatic redirects bypass the per-hop URL policy; automatic NTLM/Negotiate auth). The guarantee is asserted, not enforced: fail-open.
- **Required:** each security-relevant call must succeed or the hop fails closed (BBF_E_NETWORK/INTERNAL, connection closed, nothing sent). Not reproducible without fault injection; regression acceptance uses a fault-injection hook if A exposes one, otherwise source-presence check + review.

### F-26 — hard-link writes modify another file (P0, blocking)
- **Reproduced:** observation FL-11 in all configs: `BBF_FILE_TRUNCATE` on a second name of an existing file returned `BBF_OK`, and the other file was **modified** (`fl11_hardlink_writer=BBF_OK`).
- **Source:** `src/platform/bbf_file.c:122-137` opens with `OPEN_ALWAYS`, checks reparse/directory/device attributes and file type on the handle (`bi` is already filled by `GetFileInformationByHandle`), then truncates; `bi.nNumberOfLinks` is never checked. POSIX (`:158-163`) does not check `st.st_nlink`.
- **Impact:** `bbf_file` is the D-02 safe-write primitive for extraction, downloads and update staging. A pre-placed hard link in a staging/partial path redirects a bounded write into any file the user can write (including an installed version's executable), defeating the "never follow a link" model.
- **Required:** writers (CREATE_NEW excepted, which cannot hit an existing file) refuse an opened regular file with link count > 1 → `BBF_E_FORBIDDEN`, **before** any truncation or write (the check belongs next to the existing attribute check at `:126`, ahead of `SetEndOfFile`). Target content must be unchanged.

### F-27 — revocation permits subsequent redirect activity (P1)
- **Reproduced:** NA-11: revoked 250 ms into a request whose 302 arrives at 700 ms → `BBF_OK`, redirect hop opened **after** revocation (`na11_hop_after_revoke=1`). NA-12: revoked 300 ms into a 3.2 s download → `BBF_OK`, 65536 bytes written.
- **Source:** `bbf_net.c` `run()` checks `auth_load()` once before the first hop.
- **Assessment:** the v1.2.0 text says revocation applies "for later requests", so this is contract-conformant but weak: a redirect is a new connection to a new host. Required for GO: authorization re-checked before every hop (redirect → BBF_E_FORBIDDEN, no new connection). Aborting an in-flight body on revocation is recommended (Rec) and should be stated in the contract either way.

### F-28 — duplicate activation-record keys accepted (P1)
- **Reproduced:** observation AC-15: a record with a duplicated key → `BBF_OK` (selected "1.1.0", `ac15_duplicate_key=BBF_OK`). AC-08..AC-16 otherwise refuse malformed records.
- **Impact:** ambiguous record (last-wins) can select a version different from what another reader/tool sees; the parser is otherwise strict.
- **Required:** duplicate key → `BBF_E_FORMAT`, nothing selected, record untouched.

### F-29 — OpenProcess failure treated as process exit (P1)
- **Static:** `src/platform/bbf_activation.c:572-574`: `if (!h) return BBF_OK; /* not running (or not ours to see) */`.
- **Impact:** `--wait-pid` exists so the launcher does not select/replace a version while the old process runs. `ERROR_ACCESS_DENIED` (or any failure other than `ERROR_INVALID_PARAMETER`) means the process may be alive, yet the launcher proceeds → concurrent use of the version directory / activation record.
- **Required:** only `ERROR_INVALID_PARAMETER` (no such process) is "exited"; other failures → a distinct error (BBF_E_FORBIDDEN/BUSY) and the launcher does not proceed. POSIX: `EPERM` is already treated as alive (correct).

### F-30 — certificate revocation checking (P2, Rec)
- **Static:** no `WINHTTP_OPTION_ENABLE_FEATURE` / `WINHTTP_ENABLE_SSL_REVOCATION` is set; WinHTTP does not check revocation by default.
- **Assessment:** payload integrity is anchored in signed manifests (D), not TLS, so impact is limited to confidentiality/metadata of catalogue traffic. Recommend enabling revocation checks with a defined soft-fail policy for offline CRL/OCSP and recording the decision in the contract.

### F-31 — excessive generic transport adapter ceiling (P2, Rec)
- **Static:** `bbf_net.c` `tr_download`: `rq.max_bytes = 8 GiB`, `total_timeout_ms = 6 h`, because the v1.0.0 `bbf_transport` seam carries no bound.
- **Assessment:** a hostile/compromised mirror can fill 8 GiB of disk before the consumer's size/hash check. Recommend a substantially lower default (sized to the largest expected package) and a bounded seam variant so D passes the manifest size.

### F-32 — locality-check/open race (reassessed: P2, Rec)
- **Static:** `bbf_file.c:107` calls `bbf_path_is_local(path)` and then opens by path (`:122` / `:158`); an intermediate directory could be swapped between the two.
- **Reassessment:** the final component is verified on the **opened handle** (reparse attribute, file type), so a swapped final component cannot be followed. Exploiting an intermediate component requires an attacker who already has write access to the user's own app/staging directories (same privilege level), and creating a symlink to UNC needs SeCreateSymbolicLinkPrivilege or Developer Mode; junctions cannot target UNC. Impact is limited to an outbound SMB connection (credential-hash exposure) in an already-compromised profile. Not a privilege boundary crossing → **P2, non-blocking**. Recommend a post-open handle check (`GetFinalPathNameByHandleW` / volume is local) as defense in depth.

## Verdict
**CR-002-NO-GO** on `3c2f22cf27abfddd26b1f0048e9398ac683d84cc`.

Blocking: **F-24, F-25, F-26.** F-27, F-28 and F-29 must be resolved or explicitly dispositioned by the owner before GO. F-30, F-31, F-32 are recommendations; their disposition is recorded in the next contract revision.

What passed (not affected by the verdict): authorization default-deny (NA-01..10), bounds (NB-01..07), redirect policy (NR-01..10), status mapping (NS-01..04), resume (NM-01..04), timeout/cancel (NT-01/02, cancel latency 0.012–0.064 s), download-to-link (NF-01), bbf_file bounds/no-follow/BUSY/UNC/device (FL-01..15 except FL-11), activation record (AC-01..17 except AC-15), trust gate (TG-01).

## Next
- A-CORE: fix F-24..F-29 on PR #21 (no change requested to v1.1.0 / CR-001 behaviour).
- E-QA: regression acceptance for F-24..F-32 is prepared in `qa_cr002.c` (see HANDOFF). A new verdict is issued only on the corrected head, with Windows release / debug-asserts / stubs on a fresh review commit.

## Regression acceptance prepared (Task 3, test-only)
`qa_cr002.c` on `phase02/qa@197d176` turns F-24..F-29 into required cases and keeps F-30..F-32 (and NA-12, NH-08) as observations. Validated against the **defective** head to prove each case detects its defect:

- Review commit R10 `55cb749ff0baa5089603dbbfb23f8f900204096b` = `3c2f22c` + `tests/acceptance@197d176` (verified byte-identical). [Run 48084951308](https://github.com/hassan-anari/Blueberry/actions/runs/48084951308): release, debug-asserts and stubs each **qa_cr002 73 PASS / 16 FAIL**; every other suite unchanged (only qa_cr002 failed).
- Expected FAILs, all reproduced: NH-01..06 (F-24, `conns +1`, header injected), SRC-01 (F-25: unchecked `WinHttpSetOption` 2/4, `WinHttpAddRequestHeaders` 1/1, `WinHttpSetTimeouts` 1/1), FL-11, FL-11b, NF-02, NF-03 (F-26: other file modified), NA-11 (F-27: hop opened after revocation), AC-15, AC-15b, AC-15c (F-28), SRC-02 (F-29).
- Positive controls PASS: NH-07 (valid Accept with HTAB and If-None-Match still sent), PW-01 (live process times out), PW-02 (nonexistent pid is exited).
- PW-03 PASS on the runner but did **not** reach the ACCESS_DENIED path (the elevated runner could open every process), so F-29 rests on SRC-02 (static) on Windows CI. Recorded as a limitation, not as runtime evidence.
- Observations: F-30 revocation checking not enabled; F-32 no post-open locality check; NA-12 download completed after revocation; NH-08 399-byte If-None-Match silently dropped. The F-31 observation printed the wrong function (`tr_get_small`) in R10; fixed afterwards (observation only, no verdict impact).
- Status codes are not pinned where the contract revision has not fixed them; cases require refusal plus the safety property. If the owner's final CR-002 contract pins codes or dispositions F-27/F-28/F-29 differently, the cases are adjusted to that text before the re-review.

Evidence: `evidence/cr002/win-55cb749-regression-{release,debug-asserts,stubs}-<job>-qa_cr002.log`.
