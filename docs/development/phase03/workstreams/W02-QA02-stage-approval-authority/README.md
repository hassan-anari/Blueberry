# PH03-W02-QA02 — Final Content Domain I02 Acceptance (QA-only)

QA-only continuation of Draft PR #83. **Do not merge.** No change to the reviewed implementation (PR #81), no merge,
no contract/ABI/wire admission, no feature activation.

| Input | Value |
|---|---|
| Implementation PR | #81, executable `7f96d376e6876ea23b4b4bb032c0d939dc7ca65d`, records `90012da19dc88e5d371bd5bc70e963536340d801` |
| Previous QA | `9a9802fb87885dc021d1a38d1fc3073213cfdd7b` (this branch, QA01) |
| Exact-head Windows | run 48595278449 |
| Promoted baseline | `phase03/integration` `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` |

Files: `VERDICT.md` (FINAL-CONTENT-DOMAIN-I02-VERDICT), `probes/` (QA probes and their output).
The probes are evidence, **not registered in the build of this branch** (this branch is based on the I01 candidate and
lacks the I02 symbols). To reproduce: copy `qa_i02_probe.c` to `tests/storage/` of `7f96d37` (or trial tree `5b298a6`),
add `bb_storage_test(qa_i02_probe)` to `tests/storage/CMakeLists.txt`, build with `-DBB_FETCH_DEPS=ON`; copy
`test_qa02_probe.py` to `server/tests/` and run pytest against PostgreSQL.
