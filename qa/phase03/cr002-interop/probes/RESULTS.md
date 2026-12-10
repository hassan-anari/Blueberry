# Owner close-wait probe — results (PH03-CR002-QA01, Q3)

Protocol: `probes/PROTOCOL.md`. Each binary executed once per platform; one recorded deviation (`DEVIATIONS.md`).

| Platform | Run / artifact | Fixed `3b77cfb` (CW-1 / CW-2 / CW-3, ms) | Pre-fix `d7cfd43` owner code (ms) |
|---|---|---|---|
| Linux x64, gcc 13.3 Debug | 48506881223 / `qa-cr002-close-wait-linux` 16384381661 | PASS 303.9 / 304.0 / 304.0 (waiter OK) | FAIL 52.1 / 55.1 / 52.1 |
| Windows x64, gcc 16.2.0 UCRT64 Release static | 48507389871 / `qa-cr002-close-wait-windows` 16383563108 | PASS 317.9 / 316.6 / 303.7 (waiter saw "closed", `BBF_E_ARG`) | FAIL 62.5 / 52.5 / 66.1 |
| (local pre-check, Linux aarch64 — not x64 evidence) | — | PASS 301.6 / 301.9 / 301.5 | FAIL 50.4 / 50.5 / 50.4 |

Conclusion: `bbf_pkg_close` waits for the current owner on both platforms from the main thread and from a worker, and a
concurrent waiter returns either its result or "closed" — never freed memory (no crash). The probe detects the pre-fix
regression deterministically on both platforms (close returned after one bounded-wait slice while the owner still held
the manager). Proposed for adoption as G-3.
