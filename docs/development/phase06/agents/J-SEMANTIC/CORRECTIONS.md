# PH06-J02 — Author validation: adaptations of the independent QA harness

The independent QA harness of PR #58 (QA head `0bdc47f2865ba711a5fb88341fd66dc79faba551`, `qa/phase06/semantic/` and
`.github/workflows/qa-phase06-semantic.yml`) is copied **byte-identically** into
`engines/semantic/author-validation/qa01/` (the workflow as `qa01/qa-phase06-semantic.yml`). The validation workflow
`.github/workflows/phase06-semantic-validation.yml` re-checks the byte identity of every copied file against the QA head
before anything runs (C5). Files that had to change are **not** edited in place: adapted copies live in
`engines/semantic/author-validation/qa01-adapted/` and are listed below. The QA branch and PR #58 are not touched.

This is **author validation, not independent QA**. The pre-declared QA criteria (REVIEW.md "Pre-declared acceptance
criteria", QA1–QA6) are not changed: no threshold, tolerance, case set, classification formula or pass condition is
modified. Every adaptation below exists only because the candidate changed (new artifacts, a deliberate interface
change, or a stricter contract behaviour), or to fix the QA workflow's own evidence-hashing defect (F14) in this copy.

| # | Where | Adaptation | Why | Effect on criteria |
|---|---|---|---|---|
| C1 | workflow `on:`/`concurrency`, `QA`/`QAX` paths | Runs on `phase06/semantic` for `engines/semantic/author-validation/**` and the validation workflow; harness paths point at the copy | isolated author-validation directory; QA paths and branch are not used | none |
| C2 | workflow `env` | Candidate run id, tested SHA, artifact ids/digests, inner zip and binary SHA-256 replaced by the J02 author run values; `ORT_PLUGIN_SHA`, `RT_MANIFEST_SHA` added | exact new artifacts are validated | none (same verification logic) |
| C3 | `qa01-adapted/host/qa_sem_host.c` | The host's synthetic transcripts (A6, G1/G2/G3 malformed-document header, H1/H2 ASR-confidence documents) now carry the members the frozen transcript schema requires (`content_id`, `source`, `engine`, `low_confidence_threshold`, `created_at`) and one segment `s000001` | J02 R2 validates required members and word→segment references (QA F5). Without the members, QA's positive cases (G3 20 000-word transcript, H1/H2) would be refused, and negative cases (A6 U+0000, G1/G2) would be refused for the wrong reason (missing members) and pass vacuously | none: every check, word, value and expectation is unchanged; negative cases now fail only on the defect they test |
| C4 | `qa01-adapted/host/qa_sem_host.c` E7 case 0 | Unsupported plugin ABI probed with `BBSS_FAKE_ABI=4` instead of `3` | J02 R3 introduced bbss ABI 3 (verified in-memory model handoff, `bbss_open3`); the new fake plugin implements it, so 3 is now a supported version. 4 is the first unsupported one | none: the check still requires an unsupported ABI to be refused as E_INCOMPATIBLE with Rules kept |
| C5 | refs job provenance step | QA's checks "QA head contains final head / only J-SEMANTIC docs after the tested source / QA branch touches QA paths only" replaced by: validation head contains the tested source; only J-SEMANTIC docs, the author-validation harness and its workflow changed after it; contracts and the author workflow identical to the tested source; every copied harness file byte-identical to the QA head | the validation runs on the author branch, not on the QA branch | none (same intent: exact candidate, no executable change after it) |
| C6 | windows "P" step | The TB-016 ORT plugin artifact is replaced by the J02 runtime artifact (`bbsem-runtime-ort-engineering`: bundle directory + engineering ZIP); `bbss_ort.dll` is also verified inside the engineering zip; the bundle manifest SHA-256 is verified | J02 R3 ships the ORT plugin only inside a verified runtime bundle | none |
| C7 | ORT step | The official ORT 1.32.0 zip is still downloaded and hash-checked; instead of copying its `onnxruntime.dll` beside the plugin, the step requires the bundle's `onnxruntime.dll` to be byte-identical to the official one | ABI-3 plugin performs no runtime discovery; the host loads only the verified bundle | none |
| C8 | QA6 static | VC++ runtime DLLs of the bundle are listed and treated as informational exactly like `onnxruntime.dll` | they are third-party Microsoft-signed closure files, not Blueberry binaries | none (Blueberry binaries still must import system DLLs only, no network) |
| C9 | QA host build | Both QA host builds (test pins, production pins) add `/DBBSEM_ENGINEERING_RUNTIME`; a third build without it (`qa_sem_host_product.exe`) is added for C12; the "component source unchanged" check excludes `author-validation/` | J02 R5: the product variant of the library refuses every executable runtime plugin, so QA3 `decide` with the real model needs the engineering variant (the CLI `bbsem.exe` is an engineering build) | none |
| C10 | QA6 offline | The clean folder receives the whole verified runtime bundle (`C:\clean\ort\`) instead of `bbss_ort.dll` + `onnxruntime.dll` | same as C7; also proves the bundle runs from a clean folder with PATH = Windows only | none |
| C11 | evidence step (**F14**) | SHA256SUMS is computed into `$RUNNER_TEMP`, excluding itself, and moved into `ev/` afterwards | QA's step wrote `ev/SHA256SUMS.txt` while enumerating/hashing `ev/` and exited 1 (F14). Fixed in this copy only; evidence content and integrity rules unchanged | none |
| C12 | two added steps after QA6 | (a) the QA impostor DLL against the PRODUCT library variant and renamed into the verified ORT bundle; (b) the R4 decision-policy proposal (`decision_quantum` 0.02 / 0.05 vs 0) measured with QA's unchanged `qa_int8.py` | J02 R5/R4 evidence; clearly labelled author additions | additions only; reported separately, never used to pass a QA criterion |

Residual, deliberately not adapted: QA steps still set `BBSS_ORT_DLL`; the J02 ORT plugin ignores every environment
variable, so it has no effect (recorded so the reader does not assume otherwise).

Artifact names of the copy are `author-validation-refs` / `author-validation-evidence-win64` so they cannot be confused
with QA's `qa-sem-*` artifacts.


## PH06-IJ-ADOPT01 (Issue #69 N1/N2/N3) — annotations, history not rewritten

- **N1** `contracts/v1/fixtures/native/transcript-fa.json.out.json` (a generated output added by PR #52 at `a308d232`,
  the only contracts change against `001b5419`) is **not part of the adoption tree**: frozen contract fixtures are not
  modified by this adoption. Generated outputs stay in CI artifacts.
- **N2** `bbsem bench` wrote the plugin path into its JSON report unescaped (a Windows path with `\` or `"` produced
  invalid JSON). Fixed in `tools/bbsem_cli.c` (`json_str`, RFC 8259 escaping incl. control characters); regression
  probe `bbsem json-probe PATH OUT.json` run on Windows CI (backslashes, quote, tab; must round-trip exactly).
- **N3** TEST_EVIDENCE.md's AV table quoted QA01 tokenizer as 145/170 (QA01: **149/170**) and the QA4 criterion as
  "ORT ≥ 5× faster, peak WS ≤ 110 %" (pre-declared: **≥ 10× for both inputs at 4 threads, peak WS ≤ 110 %, and
  QA3-C3**). Both rows are annotated in place; the reported J02 outcome is unaffected (the optional model path stays
  out of activation and its footprint condition remains not met). The misquoted values must not be reused as thresholds.
