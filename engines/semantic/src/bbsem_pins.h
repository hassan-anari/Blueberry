/* Frozen ShenavaSanj identity and verified model inputs (ARCHITECTURE_FREEZE F07, DEPENDENCY_REGISTER "Semantic").
 * Recovered from PR #8 @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a:
 *   spikes/subtitle_intelligence/shenavasanj/PIN.txt (upstream snapshot hashes)
 *   docs/phase01r/agent-d/results/windows_ci_run2/semantic/onnx_sha256.txt (converted ONNX, run 47663681173)
 * A model data package is accepted only when its descriptor and every file match these pins exactly. */
#ifndef BBSEM_PINS_H
#define BBSEM_PINS_H
#define BBSEM_PIN_MODEL_ID "shenavasanj-v1.0"
#define BBSEM_PIN_REPO "Reza2kn/ShenavaSanj-v1.0"
#define BBSEM_PIN_REVISION "c1f2c771b50e3febf38c095d2c2093063128e195"
#ifdef BBSEM_TEST_PINS
/* unit-test build only (bbsem_testpins library): fake fixture model in tests/fixtures/fake_model, never shipped */
#define BBSEM_PIN_VOCAB_SHA256 "d793fedeade4adb8e2f77f9eb7f353abc4c6da9603f039cd1e572e47e3b0f90c"
#define BBSEM_PIN_VOCAB_BYTES 324
#define BBSEM_PIN_INT8_SHA256 "61ea2f7c6b7060e3d71965b68c5f24f6bb38993eb1e7e3e36f6bad5139594dab"
#define BBSEM_PIN_FP32_SHA256 "0000000000000000000000000000000000000000000000000000000000000000"
#else
#define BBSEM_PIN_VOCAB_SHA256 "8d960672ac78c1c4c7adcf44dcfe0a4a4073f24ae575fd4ad6b8c7c8d5493a3c"
#define BBSEM_PIN_VOCAB_BYTES 1215509
#define BBSEM_PIN_INT8_SHA256 "ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168"
#define BBSEM_PIN_FP32_SHA256 "189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2"
#if defined(BBSEM_ENGINEERING_RUNTIME) && !defined(BBSEM_TEST_PINS)
/* PH06-J-MODEL01 F2 (ENGINEERING ONLY, compiled out of product builds): the two pre-declared alternative quantisations
 * of the frozen FP32 ONNX, produced by model/f2_candidates.py (ORT 1.32.0 quantisation tooling, onnx 1.23.2, onnx-ir
 * 1.2.0) on the canonical converter host (ubuntu-24.04 x86_64 CI, like the frozen FP32/INT8 pins). C1's MatMulNBits
 * quantiser output is host-architecture dependent (linux-aarch64 gives 2f995f7f...5599), so the x86_64 CI bytes are
 * the identity. Candidate identities for measurement; neither is an accepted or activated model. */
#define BBSEM_PIN_INT8W_SHA256 "a5dfc3e7695f2d881a6b9f4cd120717be32ea093c6ed70c9df0de4a9f2009e50"   /* C1 weight-only INT8 MatMulNBits */
#define BBSEM_PIN_INT8PC_SHA256 "fad041ca27f0d82bf29afafa0bc939cfac8feada8cb6a8ca85547c8538be7aa1"  /* C2 dynamic INT8 per-channel */
#endif
#endif
/* PH06-J02 R3: selected engineering runtime candidate. The runtime library of a bundle whose manifest names this
 * runtime_id must be the official ONNX Runtime 1.32.0 win-x64 onnxruntime.dll (from the release zip pinned in CI,
 * SHA-256 aaa1d04f...d127); identity only, not trust (D4). */
#define BBSEM_PIN_ORT_RUNTIME_ID "ort-1.32.0-cpu-win-x64"
#define BBSEM_PIN_ORT_DLL_SHA256 "348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042"
#if defined(BBSEM_ENGINEERING_RUNTIME)
/* PH06-SEM-INT06, owner decision D4 = PIN (engineering identity only; docs/development/phase06/agents/J-MODEL/
 * D4_PIN_DECISION.md). The recovered static-CRT runtime of PR #131 (ORT 1.32.0 fab30a46, /Brepro, accepted by verdict
 * 7650731735): a bundle or runtime package that names it must carry exactly these bytes. Compiled into engineering
 * builds only (identical in the test-pins build so the refusal tests exercise the real values); product builds refuse
 * every runtime plugin before these are consulted. TEST trust only: not production signing, not activation.
 *   path route     bbsem-runtime.json runtime_id == BBSEM_PIN_ORT_STATIC_RUNTIME_ID -> plugin and runtime library digests
 *   services route runtime package id == BBSEM_PIN_ORT_STATIC_PACKAGE_ID -> exact version + manifest digest (the package
 *                  manager has verified every file of that manifest, so both DLL digests are bound through it). The
 *                  package's inner runtime_id is the package id (Foundation 1.5.0); the engineering runtime id above is
 *                  the path-route identity, kept separately (draft release 479658993, PH06-SEM-INT07). */
#define BBSEM_PIN_ORT_STATIC_RUNTIME_ID "ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering"
#define BBSEM_PIN_ORT_STATIC_DLL_SHA256 "67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e"      /* bb_onnxruntime_mt.dll, 24 392 192 B */
#define BBSEM_PIN_ORT_STATIC_PLUGIN_SHA256 "2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00"   /* bbss_ort.dll, 32 302 B */
#define BBSEM_PIN_ORT_STATIC_PACKAGE_ID "runtime.semantic-ort"
#define BBSEM_PIN_ORT_STATIC_PACKAGE_VERSION "1.32.0-bb.2"   /* PH06-SEM-INT07 (owner O-1): corrected package identity; same two DLLs */
#define BBSEM_PIN_ORT_STATIC_MANIFEST_SHA256 "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d" /* TEST key test-j-semantic-runtime; supersedes 1.32.0-bb.1 da8b6079 (not PM-installable) */
#endif
#define BBSEM_DESCRIPTOR_NAME "bbsem-model.json"
#define BBSEM_DESCRIPTOR_SCHEMA "blueberry.internal.semantic_model.v1"
/* tokenizer/window configuration (PR #8 bbsi_sem_model_score; upstream card max_length 64) */
#define BBSEM_MAX_LEN 64
#define BBSEM_WINDOW_SUBWORDS 62
#define BBSEM_CONTEXT_SUBWORDS 16
#endif
