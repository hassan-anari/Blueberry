# PH06-SEM-ACT01 A2 — Personal-use signing and trust ceremony: decision-ready proposal (refined in ACT02)

Status: **PROPOSAL — nothing generated, nothing signed, production trust store unchanged.** Owner decisions #105 E1/E2.
Everything in this branch runs under the existing ENGINEERING trust (TEST keys derived from public seeds, accepted only by
test-trust builds; F-04 production refusal unchanged).

## 0. Decision package (ACT02): L2 is the preferred local-model trust route

**Decide:** L2 — one production-signed **content manifest** for `bb.semantic.shenavasanj-fp32` (a new version, D4),
reproduced byte-for-byte on the user's machine by the local builder; weights never leave the device; no device key.

| Requirement for L2 | State in this branch | Before signing |
|---|---|---|
| Deterministic local archive | `build_local_model_package.py` writes the archive through `make_packages.py`, which uses ZIP **deflate** (level 6) | switch to ZIP **stored** with fixed order/timestamps; owner proves two machines give the same archive digest |
| Content pins | ONNX `189cd1a5…f3e6c2`, vocab `8d960672…3a3c` (`bbsem_pins.h`) | unchanged |
| Signing class | `model` (kind `semantic-model`, `include/bbf/bbf_pkg.h`) | a production key with allow `model` only |
| Installer | `bbsem_install` verifies the runtime manifest pin and the model content pins; the package manager verifies signature + every file | add the production manifest digest pin of the new model version |
| Trust store | production roots compiled in and **empty** (`src/packages/pkg_trust.c`, PH02-DEC-009) | one reviewed source change (E2) |

**Correction (ACT02) to §4.1 below:** the existing trust store scopes a key by **allow class** (`data`, `model`,
`asset`, `native`, `placeholder`, `catalog`, `update`) and **validity window** only (`pkg_key`,
`src/packages/pkg_internal.h`); it has **no per-package scope**. "package X only" is therefore a ceremony/policy rule,
not a verifier guarantee, unless E2 also authorises a verifier change. Compatible use of the existing store:
`BB_SUBTITLE_ENGINE_SIGNING_PLAN.md` §3.

L1 (device key) stays documented as the fallback only if L2's determinism fails on owner hardware.

## 1. Scope

Two artefacts need production trust for the real product:

| Artefact | Today (engineering) | Production successor |
|---|---|---|
| Runtime `runtime.semantic-ort` | 1.32.0-bb.2, manifest `83129ba3…630d`, TEST key `test-j-semantic-runtime`, draft 479658993 | **new immutable version** of the same two DLLs, production-signed (§2) |
| Model `bb.semantic.shenavasanj-fp32` | built locally (`build_local_model_package.py`), TEST key `test-j-semantic-model`, accepted by content pins | **local model trust path** (§3); weights never distributed by Blueberry (#105 C1) |

## 2. Immutable production successor of the runtime

- Identity: `runtime.semantic-ort` **1.32.0-bb.3** (never reuse 1.32.0-bb.1 / bb.2; both stay recorded: bb.1 superseded,
  bb.2 the engineering identity).
- Bytes: `bin/bbss_ort.dll` `2b90e559…1b00` (32 302 B) and `bin/bb_onnxruntime_mt.dll` `67beeb1e…1b11e` (24 392 192 B)
  **byte-identical**, licences unchanged; no rebuild.
- Inner `runtime.manifest.json`: `runtime_id` `runtime.semantic-ort`, `version` `1.32.0-bb.3`; engineering path-route id
  kept in `provenance.engineering_runtime_id`; every other field equal to bb.2.
- Built by the existing deterministic tool `engines/semantic/packaging/make_corrected_runtime_package.py` (built twice,
  byte-identical) from bb.2's members; the job emits the UNSIGNED manifest + archive digests only.
- Signature: produced OFFLINE (§4) over `blueberry.package-manifest.v1\n` + manifest bytes; detached `.sig` added to a new
  restricted Draft Release `pkg/runtime.semantic-ort/v1.32.0-bb.3`; release inventory, acquisition pins and
  restricted-digest inventory updated as in INT07.
- Re-pin: `BBSEM_PIN_ORT_STATIC_PACKAGE_VERSION` / `_MANIFEST_SHA256` (product variant) and the Studio install pins
  (`src/ui/bb_semantic_opt.c`, checked by CI against `bbsem_pins.h`).

## 3. Local model trust path (weights never leave the user's machine)

| | L2 (recommended): production-signed content manifest | L1: device-local key |
|---|---|---|
| Trust anchor | production model key (offline) signs ONE manifest that lists every file digest of the package (ONNX `189cd1a5…`, vocab `8d960672…`, descriptor, licence, provenance) and the archive digest | a per-device Ed25519 key generated at install, admitted by the trust store for class `model`, id `bb.semantic.shenavasanj-fp32` only |
| Local build | `build_local_model_package.py` reproduces the archive byte-for-byte: ZIP **stored** (no deflate; FP32 weights do not compress, so no size cost and no zlib-version dependence), fixed member order and timestamps | any bytes that pass the content pins are signed locally |
| What ships | the signed manifest + `.sig` (no weights) inside the app or the runtime package | nothing; a key is created on the device |
| Package manager | unchanged import path (signature, archive, every file) | trust store must accept a device key (new policy) |
| Secrets on device | none | a private key on the device (must be protected) |
| Verdict | deterministic, verifiable, no device secret | weaker; only if L2's determinism fails on the owner's hardware |

L2 needs one engineering change before signing (out of scope here): the local builder's archive mode `stored`, and the
owner-run proof that two machines produce the same archive digest.

## 4. Ceremony (E1)

1. Keys: `prod-bb-semantic-runtime-1` (allow `native`; "runtime.semantic-ort only" is policy, not enforced — §0) and
   `prod-bb-semantic-model-1` (allow `model`; enforced by class). The `bb.subtitle` engine key:
   `BB_SUBTITLE_ENGINE_SIGNING_PLAN.md`. Ed25519, generated by the
   owner OFFLINE (air-gapped machine or hardware token); never in GitHub, CI secrets, caches or artifacts.
2. Inputs to sign: manifests produced by a pinned CI run (deterministic, reviewed digests); the owner verifies the digest
   list locally before signing.
3. Signing: offline tool over the manifest bytes only; output `.sig` envelopes (`alg ed25519`, `key_id`).
4. Publication of trust: public keys added to the production trust store in ONE reviewed change (E2), scoped by allow
   class + package id; production builds keep refusing every `test-*` key.
5. Records: key ids, public key hex, fingerprints, ceremony date, signed manifest digests, operator; stored in
   `docs/development/phase09/package-distribution/OWNER_DECISIONS.md` and the release inventory.
6. Rotation / revocation: a successor key signs a NEW package version; revocation = trust-store removal + new versions;
   never re-sign different bytes under an existing version (D5).

## 5. Gates that stay closed until decided

E1 keys + ceremony; E2 trust policy; E3 admission (`SEMANTIC_ADMISSION_PROPOSAL.md`); E4 activation in product builds;
E5 release; C1–C3 licensing (deferred under the Personal V1 decision); D4 production model identity (realised by L2).
