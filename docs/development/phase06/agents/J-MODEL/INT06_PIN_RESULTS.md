# PH06-SEM-INT06 — D4 pin applied; targeted acceptance; legacy branch disposition

Status: **D4 PIN APPLIED (engineering identity only). Targeted acceptance INCOMPLETE: the real package manager refuses
the accepted `runtime.semantic-ort` 1.32.0-bb.1 package (finding F-1). Owner decision O-1/O-2 required.**
Completion token NOT issued: `SEMANTIC-ENGINEERING-PINNED-AND-READY-FOR-INTEGRATION` is withheld until F-1 is closed.

**Superseded by PH06-SEM-INT07 (owner O-1):** F-1 closed with `runtime.semantic-ort` 1.32.0-bb.2 (draft 479658993); final
acceptance PASS (run 49001668349) — see [`INT07_PACKAGE_CORRECTION.md`](INT07_PACKAGE_CORRECTION.md).

Branch `integration/semantic-fp32-int05` (draft PR #132), base `phase03/integration` @ `829e4509` (not advanced).

| Item | SHA |
|---|---|
| INT05 records (start) | `c6520eefd1f584e8efe71787a1ec1a90fe20f1fe` (tree `e150bd55…`) |
| D4 pin + targeted workflow | `5df93499c2f6db935a6f21cbbc566064470a20ad` (tree `aa765149…`) |
| **Final executable** (evidence-completion workflow change) | `fff5e8effd65626743a80e8944bf176bfef5d145` (tree `d4d65942…`) |
| Records | the commit carrying this file (`[skip ci]`); see PR #132 |

## 1. What was applied (D4_PIN_DECISION.md §3a)

- `engines/semantic/src/bbsem_pins.h`: `BBSEM_PIN_ORT_STATIC_RUNTIME_ID` `ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering`,
  `BBSEM_PIN_ORT_STATIC_DLL_SHA256` `67beeb1e…1b11e`, `BBSEM_PIN_ORT_STATIC_PLUGIN_SHA256` `2b90e559…1b00`,
  `BBSEM_PIN_ORT_STATIC_PACKAGE_ID/VERSION` `runtime.semantic-ort` / `1.32.0-bb.1`, `BBSEM_PIN_ORT_STATIC_MANIFEST_SHA256`
  `da8b6079…e267e`. Engineering builds only (`#if defined(BBSEM_ENGINEERING_RUNTIME)`). Official ORT pin
  (`ort-1.32.0-cpu-win-x64`, `348c3d29…f042`) and FP32 content pin `189cd1a5…f3e6c2` unchanged.
- `engines/semantic/src/bbsem_model.c`
  - path route: a bundle naming the static runtime id must carry plugin `2b90e559…` **and** exactly one runtime
    library `67beeb1e…`; refused with `BBSEM_E_INCOMPATIBLE` before any library is loaded.
  - services route: runtime package `runtime.semantic-ort` is accepted only as version `1.32.0-bb.1` with manifest
    `da8b6079…` (the package manager verified both DLLs against it); refused before any runtime symbol is resolved.
  - product builds unchanged: every runtime plugin refused (`E_UNAVAILABLE`); Rules default and only product provider.
- Tests: `bbsem_tests.c` T25; `sem_svc_probe.c` modes `pin DIST_DIR` and `pinfixture`; `CMakeLists.txt` gives
  `bbsem_tests` the same `BBSEM_ENGINEERING_RUNTIME` definition as the `bbsem_testpins` library it links.
  `bbsem_gate_probe.c` message only.
- `packaging/distribution/package-inventory.v1.json`: `activation` + `d4_pin` on 1.32.0-bb.1; model 1.0.0-bb.1 row
  (UNAVAILABLE, never uploaded). Docs: `FP32_INSTALL_HANDOFF.md` §1–§2 re-issued, `CLOSURE_PLAN.md` D4,
  `PACKAGE_INVENTORY.md`, `OWNER_DECISIONS.md`.

Deviations from the §3a text (recorded, not silent): (a) the static pins sit in an engineering-only block that is also
compiled into the test-pins build, so T25 exercises the real values; (b) the services route pins the package manifest
digest (it has no per-file digest service), which binds both DLLs through the package manager; (c) the retired
`sem_svc_probe ort`/`j3` harness modes built fixture packages `runtime.semantic-ort` 1.32.0 and are now refused by the
pin by design (their workflows are retired).

## 2. Targeted acceptance (workflow `phase06-semantic-int06-pin.yml`)

Runs: **48997553033** (head `5df93499`) and **48999512065** (head `fff5e8ef`, evidence completion). Both concluded
**failure** because of F-1; every other check passed. Artifacts of 48999512065: `int06-evidence-linux` 16626758907,
`int06-evidence-windows` 16627680907, `int06-evidence-boundary` 16627701656 (text only).

| Check | Linux | Windows x64 |
|---|---|---|
| Semantic component tests (engineering test pins) | 25 PASS / 0 FAIL | 25 PASS / 0 FAIL |
| Rules-only build tests | 14 / 0 | 14 / 0 |
| T25 wrong plugin digest refused; static runtime without runtime library refused; official ORT pin unchanged | PASS | PASS |
| T25 accepted plugin + wrong runtime refused; wrong plugin + accepted runtime refused | n/a (Windows DLLs) | PASS |
| T25 accepted pair passes the pin gate (fake test model then fails in the real runtime: `E_INFERENCE`, protobuf parse) | n/a | PASS |
| `sem_svc_probe fake` (services route, product refusal S14–S16) | 18 / 0 | not reached (msys2 step stops at the first failing command) |
| `sem_svc_probe pinfixture` (validly signed 1.32.0-bb.1 with other DLL bytes refused by the pin; product refuses) | 6 / 0 | not reached |
| Package identity from Draft Release 479430840 (archive `0e40d40b…`, manifest `da8b6079…`, sig `0559c35e…`, members `67beeb1e…`/`2b90e559…`, no weights) | — | PASS |
| TEST signature (key re-derived from the public seed = `7b9eb51f…a5c2`; tampered manifest refused) | — | PASS |
| Real PM: refused while the TEST key is untrusted (P01) / tampered manifest (P03) / tampered archive (P04) | — | PASS |
| **Real PM import of the exact package (P05) and P06–P08, P10** | — | **FAIL — F-1** |
| Product component refuses the pinned runtime: services route (P13) and path route (`bbsem_gate_probe`, descriptor only, no model bytes) | — | PASS / PASS |
| Product admission probe | PASS | PASS |
| Restricted artifact scan of the run (21 files, 48 restricted digests, 0 hits), workflow storage check, repository custody audit | PASS / PASS / PASS | |

No weights were downloaded (only the 112 B fake test model; the product-gate descriptor names the content pin without
any ONNX byte). Nothing was rebuilt, re-measured, re-signed or re-issued. Recovered bytes lived under `RUNNER_TEMP` and
were deleted before the evidence upload; no cache holds package or model bytes.

## 3. Finding F-1 (blocking for the package-manager import requirement)

`src/packages/pkg_runtime.c:246` (Foundation 1.5.0 runtime manifests, `c714f85`, 2026-12-10) requires the inner
`runtime.manifest.json` `runtime_id` to equal the package id. The accepted package carries `runtime_id`
`ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering` with package id `runtime.semantic-ort`, so the real package
manager refuses it: `BBF_E_UNTRUSTED runtime.semantic-ort: runtime manifest runtime_id differs from the package id`.
The J3 services-route measurements (runs 48616018911, 48957649165) used probe-built test packages whose `runtime_id`
equals the package id; the distribution package itself was never imported before this task. The accepted DLL bytes
are not in question (identity, signature and the path route all pass).

Current behaviour is fail-closed: the services route accepts `runtime.semantic-ort` only as manifest `da8b6079…`,
which the package manager cannot install, so no other runtime bytes can be used under that id; the path route accepts
exactly the two pinned DLLs. Product builds are unaffected.

Owner decision required (not taken here; both are outside this brief's "no replacement packages" rule or change D4):
- **O-1 (recommended):** authorize one corrected TEST-trust package `runtime.semantic-ort` **1.32.0-bb.2** built from the
  two accepted DLLs byte-identically (no rebuild), inner `runtime_id` = `runtime.semantic-ort` (the engineering runtime
  identity string kept in provenance), new archive/manifest/TEST signature, staged as a new draft release; then re-pin
  `BBSEM_PIN_ORT_STATIC_PACKAGE_VERSION`/`MANIFEST_SHA256` and re-run this workflow. 1.32.0-bb.1 stays recorded as
  VERIFIED-RECOVERABLE but not PM-importable.
- **O-2:** keep D4 as the path-route pin only (DLL digests) and leave the services route fail-closed until the
  production package (#105 E1/E2) is issued as a new identity.

## 4. Legacy branch disposition (section C)

| Branch | Before | Executable legacy workflows found | Disposition |
|---|---|---|---|
| `phase06/semantic` | `a308d232` | `phase06-semantic.yml` (model-cache: convert, windows), `phase06-semantic-validation.yml` (model-cache: refs, windows) | **Retired**, non-force commit `6ead429c` (2 files removed; history, docs, evidence unchanged). Base of open QA PR #58: its head `phase06/qa-semantic` does not modify these files, so no conflict and no diff change. |
| `phase06/semantic-model` | `a07ec4cf` | 7 workflows (`phase06-semantic*.yml`, `-model*.yml` incl. reusable `-model-eval.yml`; model-cache, ort-static-out) + `fp32.trigger`, `ortstatic.trigger` | **Retired**, non-force commit `21f54133` (9 files removed). PR #82 closed; no open PR. |
| `phase06/semantic-fp32-recovery` | `598e9679` | `phase06-semantic-fp32-recovery.yml`, `-stage.yml` (model-cache, rec-out) + the 7 legacy workflows + 4 triggers | **Not retired by commit**: it is the head of open PR #131 and its accepted reviewed head; moving it would change the reviewed SHA. Prepared non-force commit `8071bb1c` (13 files removed) held on `retire/phase06-semantic-fp32-recovery`; fast-forward the branch to it after #131 is closed. |
| `phase06/qa-semantic` (noted, not in scope) | `0fc56e0` | `qa-phase06-semantic.yml`, `qa-phase06-semantic-delta.yml` (model-cache), old `phase06-semantic.yml` | **Not retired**: QA records and head of open PR #58 (Persian human review gate). Recorded. |

Interim repository control for the retired paths only: the 8 retired Semantic workflow files
(`phase06-semantic.yml`, `-validation`, `-model`, `-model-runtime`, `-model-fp32`, `-model-ortstatic`,
`-fp32-recovery`, `-fp32-recovery-stage`) are **disabled** in Actions (`disabled_manually`), which blocks push and
dispatch runs of those paths from every branch that still carries them (including #131's head and branches forked
from `phase03/integration` before #132). Reversible per workflow (`PUT …/actions/workflows/{id}/enable`). No other
workflow was disabled; `qa-phase06-semantic*.yml` and `phase06-semantic-int06-pin.yml` stay active. The retirement
pushes triggered only `contracts-v1`.

## 5. Gates preserved
Physical 8 GB validation (#105 A1–A10), Persian human review (#58 / B1), production signing and trust (E1/E2),
production model packaging, `semantic@1` (E3), activation (E4), release/deployment (E5): all **OPEN / NOT
AUTHORIZED**. Historical QA4 stays **FAIL**. M4 stays **calculated** (1 752.0 MiB), not measured. Licensing C1–C3
deferred. Rules remains the default and only active product provider. `phase03/integration` not advanced; integration
is coordinated with BB-PRODUCT-INT05.
