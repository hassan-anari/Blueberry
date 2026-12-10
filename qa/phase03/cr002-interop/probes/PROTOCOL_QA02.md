# Owner close-wait probe on the final candidate — predeclared (PH03-CR002-QA02)

Reason: `src/packages/pkg_owner.c` changed after `3b77cfb` (`c6944ee`: re-entrant close refused, concurrent second close
returns, main-thread close waits 5 s then logs and keeps waiting without a bound). The QA01 probe
`qa_owner_close_wait.c` is executed **unchanged**, once, on `097c4b96602b9e19f7b7f5933e2eeec6fc26bdaa`, on Windows x64
(locked UCRT64, Release static) and Linux x64 (gcc Debug), by jobs `close-wait-final-*` on a commit marked
`[qa-followup:close-wait-097c4b9]`. Pass criterion unchanged (PROTOCOL.md): every case PASS. The pre-fix mutation is not
repeated (sensitivity established in QA01, runs 48506881223 / 48507389871). A FAIL is reported as FAIL; no re-run.
