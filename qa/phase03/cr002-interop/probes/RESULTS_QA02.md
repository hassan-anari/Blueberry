# Owner close-wait probe on the final candidate `097c4b9` — results (PH03-CR002-QA02)

Protocol: `PROTOCOL_QA02.md` (predeclared at `7b2df7d`). QA run [48524817410](https://github.com/hassan-anari/Blueberry/actions/runs/48524817410); each binary executed once; no deviation.
`pkg_owner.c` SHA-256 in the build = `0d8d9823…f4e0bc` (exact candidate file).

| Platform | Job / artifact (SHA-256) | CW-1 / CW-2 / CW-3 (ms) | Verdict |
|---|---|---|---|
| Linux x64, gcc 13.3 Debug | 149076638972 / `qa-cr002-qa02-close-wait-linux` 16393488557 (`63971f53…b562`) | 302.8 / 302.1 / 301.2 (waiter saw "closed") | **PASS** 3/3 |
| Windows x64, gcc 16.2.0 UCRT64 Release static | 149076639470 / `qa-cr002-qa02-close-wait-windows` 16394990373 (`84a37604…0bbe`) | 316.0 / 324.6 / 312.0 (waiter saw "closed") | **PASS** 3/3 |

The re-entrant / concurrent-close changes of `c6944ee` did not regress the N-12 owner wait: close from the main thread
and from a worker waits for the current owner; a concurrent waiter gets `BBF_E_ARG` (closed), never freed memory.
Sensitivity (pre-fix FAIL on both platforms) was established in QA01 and not repeated.
