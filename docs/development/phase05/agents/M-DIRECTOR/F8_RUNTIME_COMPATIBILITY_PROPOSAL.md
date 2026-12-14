# F8 — runtime compatibility proposal for the optional GPU backend package (PROPOSAL ONLY)

Status: **proposal for owner / A-CORE / D-PACKAGES decision.** Nothing here is implemented as a shared-contract, Core
host or package-manager change. No dummy `bbf_module_entry` is added to `bb3d_gpu_r3d.dll`, no module wrapper is built,
and the optional GPU path stays disabled for product activation (GPU memory acceptance F4 is NO-GO, see
REMEDIATION_M02.md §F4). This proposal is about how the package could be loaded *if* the GPU gate is ever cleared.

## 1. Finding and current evidence
QA F8 (PR #54 REVIEW §9): `bb.director.gpu.r3d` is a native-class package whose `entry` is `bb3d_gpu_r3d.dll`, which
exports only `bb3d_gpu_get_backend` and no `bbf_module_entry`. The Core module host (`src/core/bbf_host.c`) loads every
native entry as a module and refuses it ("entry point bbf_module_entry missing"); no contract route lets the Director
engine obtain the verified backend path.

Evidence at tested SHA `757e2da` (run 48372999699 and QA validation runs on the same artifacts):

| Check | Result |
|---|---|
| Manifest | `kind: "runtime"` (class native via `bbf_pkg_class_of`), `signing_class: native`, `module_abi: 1`, `entry: bb3d_gpu_r3d.dll`, `dependencies: [bb.director 0.5.2]`, platforms `windows-x64` |
| Real `bbf_pkg` import (test trust) | P009 / QA PM06 PASS — imports, depends exactly on bb.director 0.5.2; QA PM11 / P020 refused without bb.director (`BBF_E_DEPENDENCY`) |
| Entry symbols | P010 / QA PM07: `bb3d_gpu_get_backend` yes, `bbf_module_entry` no → not loadable as a Core module (by design) |
| Test-only engineering resolver (windows-pm job) | `bbf_pkg_native_entry("bb.director.gpu.r3d")` returns the verified store path; the harness loads it as a runtime library: Mesa 12/12 (renderer llvmpipe, mapped `OPENGL32.dll` SHA-256 = pinned Mesa), system GL refused → CPU 5/5. **Test layout only**: Mesa was copied beside the backend in a CI store; no product code path exists. |

## 2. Requirements a route must satisfy
1. Every native byte that is mapped is verified by the single package-manager owner (N-12 trust gate) immediately before
   loading, as `bbf_pkg_native_entry` does for modules.
2. A runtime library is never treated as a module and never gets a module descriptor; the Core host must not
   `bbf_dl_open` it as a module, and an attempt to `load` it must fail closed with a clear status.
3. The consuming module (Director) learns the verified path only through the host table, never by inferring the store
   layout (same principle as IR-05).
4. The dependency direction stays as packaged: `bb.director.gpu.r3d` depends on the exact `bb.director` version; the
   engine treats a missing/refused runtime as "GPU unavailable → CPU" (already implemented and tested).
5. No new capability is advertised by `bb.director` (`director@1` stays CPU-only; IR-03 governs GPU through the ABI).
6. Unload ordering: the consuming module closes its GPU session (joins the GPU thread, `FreeLibrary`) before its own
   `destroy` returns; the host never unloads a runtime library itself while a module reports `active_work() > 0`.

## 3. Options

| Option | Description | Contract impact | Assessment |
|---|---|---|---|
| **A (recommended)** — runtime-library semantics for kind `runtime` | Define in the package-manifest/interop contract that class-native packages of kind `runtime` are *runtime libraries*: verified like native entries, never loaded by the module host. Add one host service (host table, additive minor): `int (*runtime_path)(const char *package_id, char *out, size_t cap)` that returns the trust-gate-verified entry path of an installed runtime package that the calling module's package declares as a dependency or optional companion (`requires_runtime`), or an error. The Director passes that path to its existing `dir_gpu_open`. | Additive: `bbf_host_api` grows by one pointer (size-checked; F11 already refuses tables it cannot read); manifest vocabulary documents `runtime`; Core host skips `runtime` in module discovery. Requires CR-002 / native contract 1.4.0. | Smallest change; keeps one trust gate; no fake module; matches what the test-only resolver proved (P010 + resolver 12/12, 5/5). |
| B — module wrapper | Ship a second DLL exporting `bbf_module_entry` with capability `director_gpu@1` that wraps the backend table. | New capability id and schema; a real module lifecycle around a backend that is designed to be owned by the Director's GPU thread. | Heavier; duplicates lifecycle; still needs a contract change. Not recommended. |
| C — dummy entry in the backend | Add a stub `bbf_module_entry` to `bb3d_gpu_r3d.dll` so the Core host accepts it. | None on paper, but the module would be meaningless. | **Rejected** (owner instruction: no dummy native module entry); it would also make the module host map GL code on module discovery. |
| D — keep GPU out of product scope | Leave `bb.director.gpu.r3d` as an engineering package only; no product route. | None. | Status quo while F4 is NO-GO. |

## 4. Proposed acceptance for option A (when the owner decides to pursue it)
- Contract: kind `runtime` semantics + `runtime_path` host service in one coordinated revision (CR-002 / 1.4.0) together
  with IR-03 (backend hint/result) and IR-07 (interactive capability).
- Tests: real `bbf_pkg` + real Core host: module discovery skips `runtime`; `load("bb.director.gpu.r3d")` refused;
  `runtime_path` returns the verified path only for a declared dependency, refuses tampered bytes (`BBF_E_VERIFY`), refuses
  an undeclared package; Director end-to-end GPU frame through the host on Mesa and on owner hardware; CPU fallback when
  the runtime is absent or refused.
- Still gated by F4 (GPU memory) and TB-012 (physical GPU) before any product activation.

## 5. Decision requested
Choose A, B or D (C is excluded). Until a decision: the GPU package stays importable for engineering tests only, the
optional GPU path stays disabled for product activation, and CPU-only Director acceptance is unaffected.
