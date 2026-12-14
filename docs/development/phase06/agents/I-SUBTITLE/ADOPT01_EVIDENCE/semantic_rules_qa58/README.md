# Private Rules path vs the QA-accepted Semantic component (QA #58 tools, unchanged)

- Reference: `bbsem` built from the tested Semantic exec `48c124848abda6294d32488b5167b6a32c6bb071` (QA #58 Rules GO).
- Candidate: the adoption tree's Rules-only variant, compiled exactly as linked into `bb.subtitle` 1.1.0
  (`BBSEM_RULES_ONLY`, `bbsem_model_none.c`; no `dlopen` import), `bbsem` CLI front end.
- Tool: `qa/phase06/semantic/delta/tools/qa_rules_cmp.py` from QA final `0fc56e0b` (unchanged), cases = QA01 independent
  cases (`qa_tok_cases.py`, 170) + QA02 delta cases (`qa_delta_cases.py`, 3 109) + the author's eval sets (115 + 36);
  1 case skipped by the tool (outside the projection's word-length rule).
- Result (`qa_rules_cmp_result.json`): **3 429 transcripts, 18 660 words, 0 differences, 0 execution failures — PASS**
  (every recommendation field: importance, confidence, emphasis, highlight, break_after, flags, all *_source, uncertain, approved).
- Projection digest v2: QA's independent implementation (`qa_digest_v2.py` `enc`) of the compose transcript of the
  Windows product-host run = `a47a4e1fe03cee531aa5d770ae1733e162fa7f1a89473cdc4caebcdd5f3156ca` = the digest the module
  reported (P03).
- Linux arm64 run (component logic is platform-independent C; the Windows component suite ran in CI: bbsem_tests 24/24).
