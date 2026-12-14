# Independent QA validation copy (PH05-M02)

Verbatim copy of the QA-owned harness of PR #54 (`phase05/qa-director`, QA HEAD
`4d30a96a71b8dea69c16da1ded71cc2ce52fc8fb`, authoritative QA run 48353718987): `host/`, `gpu/`, `pm/`, `tools/` from
`qa/phase05/director/`, and the QA workflow as `upstream/qa-phase05-director.yml` (inactive copy).

The original QA sources and the QA branch are not modified. This copy exists so the QA suites can be re-run against the
remediated artifacts of PR #49. The first commit adding this directory is byte-identical to the QA sources; every later
change to it is a harness correction (version strings, pins, artifact provenance, re-parameterisation), listed with its
reason in `CORRECTIONS.md` and kept separate from engine changes. The active workflow is
`.github/workflows/phase05-director-qa-validation.yml`.
