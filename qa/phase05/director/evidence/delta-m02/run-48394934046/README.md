# QA delta run 48394934046 (QA head 687c5a5) - AUTHORITATIVE

Workflow qa-phase05-director-delta, conclusion success. Artifacts: qa-delta-m02-host, qa-delta-m02-core, qa-delta-m02-pm.
- host (exact bb_director.dll, MSVC): checks 42 PASS / 0 FAIL / 5 INFO; res: 3 fresh processes x 1200 renders -
  R020 (unchanged L001 criterion, clean baseline) FAIL 3/3, R030 (unchanged L002 criterion) PASS 3/3; see DELTA_REVIEW §3.
- core (rebuilt bb3d_core 757e2da, exact DLLs): refuse 5 PASS / 0 FAIL; idle: T010 (I013 as in QA01) FAIL 3/3 on OS
  workers present from process start, T012 (same criterion, clean baseline) PASS 3/3.
- pm (real bbf_pkg test trust 757e2da, exact packages): 14 PASS / 0 FAIL; INFO Q03-06b, Q05-IR1, Q05-IR2 (the Q05-IR2
  line prints id and status swapped: "Q05-IR2 INFO" - cosmetic).
Provenance: PR #49 head 54901bd; no implementation source changed after 757e2da; DLL identities exact.
