# PH06-SEM-ACT03 — Final engineering activation and RA integration: results

Verdict: **SEMANTIC-ENGINEERING-ACTIVATION-COMPLETE** (engineering behaviour under TEST trust only).
Draft PR #134, branch `phase06/semantic-personal-activation`. Not merged, not promoted, nothing signed or published.

| | |
|---|---|
| Accepted checkpoint | executable `63bb0b5f`, records `b4792e43` (B1/B2 closed; not reopened) |
| RA ancestry | merge `15b77f3e` (PR #135) of the RA branch at `d7dcf7d8` (RA01 `c221161a` + records `35f64620` + RA02 adapter contract) |
| ACT03 executable | `8c480f4a6f2052f57d62aa89b32562199c8ffa57` |
| ACT03 records | this commit (`[skip ci]`, docs only) |

## 1. Implemented engineering behaviour

**A — Resource Admission (RA02 contract, D1–D3).** Admission moved out of the job onto the main thread inside
`bbsem_act_request`, before prepare and before any job; optional admitted-submit hook (D2); idempotent release;
`bbsem_act_session_ended` (D3 listener) and `held` reconciliation when the state is read (no timer, no OS query);
`release_on_main` for a session that lives in the hosting module. `bbsem_ra_adapter` maps this onto RA02
(`bbf_adm_reserve` → `bbf_host_submit_admitted`, `bbf_adm_release_id`, `bbf_adm_reservation_state`,
`bbf_adm_set_end_listener`; `bb.subtitle` / `semantic.session`, 1564 MiB peak, 661 MiB retained). Details and the
test map: `RA02_INTEGRATION.md`. No RA-owned file edited; no second resource manager.

**B — the real provider path (Option A, preferred engineering candidate pending E3).**
- `bb.subtitle` FP32 engineering variant (`engines/subtitle`, `-DBBS_SEMANTIC_MODEL=eng|test`): the existing
  `subtitle@1` capability and existing `semantic_model` feature; compose with provider `model` loads the Semantic
  component's FP32 session through the host's verified services (`asset_acquire` of the pinned model package,
  `runtime_acquire` of the pinned runtime), product admission 2048/7168 mandatory (`BBSEM_ADMISSION_REQUIRED`), the
  session retained in the module instance and ended with it; any failure leaves no session; an explicit model request
  never yields a Rules result. A given `model_pin` must equal the compiled identity (never substituted).
- Identities: engineering candidate **`1.2.0-eng.1`** (D4 pins: runtime.semantic-ort 1.32.0-bb.2 / 83129ba3, FP32
  189cd1a5); CI fixture identities `1.2.0-eng.1.test-fake` / `1.2.0-eng.1.test-ort` (never packaged for use). All
  distinct from `1.1.0` and from the eventual production `1.2.0`. The CMake refuses a variant reusing 1.1.0;
  `make_packages.py --engine-version` refuses 1.1.0. The default build compiles unchanged code (every addition is
  `#ifdef BBS_SEMANTIC_MODEL`). **`bb.subtitle` 1.1.0 and `runtime.semantic-ort` 1.32.0-bb.2 are not altered or
  reissued.** The candidate `1.2.0-eng.1` is compiled and surface-checked in CI but **not issued**: its first
  issuance is one recorded build; any rebuild with other bytes takes a new version.
- Studio: the stub backend (`sem.err.hosting_not_admitted`) is gone. An FP32 choice is the Studio's own compose with
  provider `model`, routed to the controller (`bb_ss_set_model_route`): opt-in/installed checks → RA reservation →
  lazy `bb.subtitle` → ONE admitted job → host signed-feature gate → engine → services → runtime → truthful result or
  refusal shown as the compose result. With no route set the host gate decides as before (gate not weakened).
- Real finding fixed: the first real-runtime refusal returned `BBF_E_MODULE`, which is not an engine-result status;
  the host treated the result as invalid and **quarantined** `bb.subtitle` (run 49044938446, O05). Runtime/inference
  failures now map to `BBF_E_UNAVAILABLE` with the component's message; O05/ort asserts the module stays loaded.

**C — L2 local model construction (mechanics).** `make_packages.py --deterministic` (ZIP_STORED, sorted names, fixed
timestamp/creator/attributes, no extra fields); `build_local_model_package.py --deterministic --version V` (new version
required; upstream LICENSE must be pinned first). Content pins unchanged and enforced. Fixture test D1–D6; identical
archive `3217717216857b2b…` and manifest `7cf2a58969838fc4…` on Linux and Windows. **Not** real-weight
reproducibility: `L2_TWO_DEVICE_REPRODUCTION_PROCEDURE.md` is the owner-run procedure.

**D — owner decision package.** `OWNER_DECISION_PACKAGE.md`: E1–E4 exactly; the verifier enforces allow classes and
validity windows, **not** package-id scope; minimal option P1 (optional per-key scope) and its compatibility; signing
procedures for the runtime (1.32.0-bb.3), the L2 model manifest and `bb.subtitle` 1.2.0; the effect of production trust
on the other TEST-signed modules (nothing a product build has today is removed; the Studio needs its data packages
signed too; TEST keys never accepted in production); a practical offline ceremony.

## 2. Targeted acceptance (head-exact, executable `8c480f4a6f2052f57d62aa89b32562199c8ffa57`)

| Run | Result |
|---|---|
| act01 `49047401107` Linux | unit 23/0, host 12/0, svc fake 18/0, **optiona fake 15/0**, L2 fixture 6/0, FP32 variants built (test-fake, eng) |
| act01 `49047401107` Windows | unit 23/0, host 12/0, real 10/0, real-restart 4/0, **optiona fake 15/0**, **optiona ort 12/0**, L2 6/0; module surface of test-ort, test-fake, eng: exports only `bbf_module_entry`, imports only Windows system DLLs |
| act01 `49047401107` boundary | artifacts 0 hits, workflows 0 findings, custody 0 findings; **L2 cross-OS digests identical** |
| Regression on the same SHA | phase03-build 49047406676, phase03-e2e 49047406630, server-ci 49047406650, contracts-v1 49047406654 / 49047401102: success |
| Studio 49047411122 | Linux ASan+UBSan+LSan 229 PASS / 0 FAIL, 0 sanitizer errors; Windows 230 PASS / 0 FAIL; U121–U123 PASS (U122: reserves 0→1, one admitted job, `BBF_E_UNSUPPORTED` "needs the signed feature semantic_model", document unchanged) |

The path proven (optiona): signed engine package → real host + trust gate → RA02 reservation before the job → ONE
admitted job owned by `bb.subtitle` → signed-feature gate (O00: the same binary signed without `semantic_model` is
refused before the engine runs) → engine → host verified services → runtime: fake plugin returns the model result
(O05 fake, provenance names the model), the real ONNX Runtime 1.32.0-bb.2 rejects the 112 B fake model with a truthful
`E_INFERENCE` refusal (O05 ort). Retained account while resident, ended by the release (O06/O07); reuse without a
second reservation (O08); host unload → listener and reconciliation (O09/O10); queued cancellation (O11); Rules/off
unchanged through the variant (O12); no opt-in → no reservation (O13); RA-5 at launch/restore/rest (O02/O03/O14).
In the shipped Studio (U121–U123) with the accepted 1.1.0: not opted in → refused before admission; opted in → reserved,
ONE admitted job, the host's signed-feature gate refuses truthfully, the previous document stays; back to Rules
composes without admission. Existing Studio behaviour (U001–U120) unchanged.

## 3. Still owner-gated (not done here)

E1 keys/ceremony · E2 trust roots (+ P1 scope) · E3 production `bb.subtitle` 1.2.0 (and data/runtime/model successors)
· E4 activation · E5 release · C1–C3 licensing incl. FriBidi RS-5 · #105 A1–A10 physical on RD-A/RD-B · B1 Persian
review · L2 two-device reproduction with real weights. **QA4 remains FAIL (historical). M4 1 752.0 MiB remains
calculated.** No weights in GitHub, CI or caches; no private key anywhere.
