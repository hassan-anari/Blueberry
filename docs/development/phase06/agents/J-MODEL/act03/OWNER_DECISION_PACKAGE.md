# PH06-SEM-ACT03 — Final owner decision package (E1–E4) for optional Semantic FP32

Status: **for owner decision. Nothing here has been done.** No key was generated, nothing was signed, no trust root or
verifier was changed, no engine was issued, nothing was activated or published. The engineering path that these
decisions would turn into a product path is implemented and tested under TEST trust (`ACT03_RESULTS.md`).
Historical **QA4 stays FAIL**. **M4 1 752.0 MiB stays calculated.** **#105 A1–A10 (physical) and B1 (Persian
review) stay open.**

## 1. The decisions, exactly

| # | Decision | Recommended | What it unblocks | What it does not |
|---|---|---|---|---|
| **E3** | Admission route | **Option A**: existing `subtitle@1` capability and existing `semantic_model` feature, delivered as a new immutable `bb.subtitle` version (production `1.2.0`). No new ABI, no contract wave, no `semantic@1` (OD-6 unchanged). | Issuing a production engine that declares `semantic_model` | Activation (E4) |
| **E2a** | Production trust roots | Add three Ed25519 roots to `k_production_roots` (`src/packages/pkg_trust.c`) in **one reviewed source change**: `prod-bb-native-engines-1` (allow `native`), `prod-bb-data-1` (allow `data`), `prod-bb-model-1` (allow `model`); `prod-bb-semantic-runtime-1` (allow `native`) optional, see §3 | Any production-signed package verifying in a product build | Changing any TEST key or engineering build |
| **E2b** | Package-scoped trust | **Option P1** (§2): optional per-key package-id scope in the verifier, recommended because every Semantic key is otherwise valid for its whole class | Keys that cannot sign outside their packages | — |
| **E1** | Keys + ceremony | Offline ceremony §5, owner-run, keys never on GitHub, cloud CI or any networked machine | Signatures for §4 | — |
| **E4** | Product activation | Only after A1–A10, B1 and C1–C3 (licences, FriBidi RS-5 for any `bb.subtitle` distribution) are closed | Product builds offering FP32 | — |

## 2. What the verifier enforces today, and the minimal package-scoped option

**Today (verified in source, not changed):** a trust key is `{id, pub, allow, test, revoked, not_before, not_after}`
(`pkg_key`, `src/packages/pkg_internal.h`). The verifier enforces the **allow class** (`data`, `model`, `asset`,
`native`, `placeholder`, `catalog`, `update`) and the **validity window**; test keys (`test-*`) are refused by every
production build; production roots are compiled in and currently **empty** (`k_production_root_count = 0`,
PH02-DEC-009). There is **no package-id scope**: any `native` key can sign any native package, any `model` key any model
package. "Key K signs only package P" is today a ceremony rule, not a verifier guarantee.

**Option P1 — minimal package-scoped trust policy (proposed, not implemented):**

```c
typedef struct pkg_key {
    char id[64], pub[65];
    unsigned allow;
    int test, revoked;
    int64_t not_before_ms, not_after_ms;
    const char *const *scope;   /* NEW: NULL = every package of the allowed classes (today's behaviour); else a
                                 * NULL-terminated list of exact package ids (or "prefix.*") this key may sign */
} pkg_key;
```

Verifier change: after the class check, `if (k->scope && !scope_match(k->scope, manifest.id)) -> BBF_E_UNTRUSTED
("key %s is not scoped for package %s")`. A refused scope is a trust refusal like a wrong class (no install, no load).

Compatibility: keys without `scope` behave exactly as today (all TEST keys, every existing engineering test);
signature envelope, domain string, manifests, catalog and `revoked_keys` unchanged; `bbf_pkg_trust_add` (test builds)
unchanged (adds unscoped test keys); internal only (`src/packages`), no public ABI, no Native contract change.
About 20 lines plus negative tests (wrong package, wrong class, prefix). Without P1 the recommended mitigation is one
key per class and package family with short validity windows and the ceremony record naming the packages per key.

## 3. How production trust affects the other TEST-signed modules (nothing breaks silently)

- **Product builds today accept no package at all** (empty roots). Every module in `packaging/distribution/
  package-inventory.v1.json` — Director 0.8.x, the materials/assets packs, `runtime.ffmpeg-min`, `module.media`,
  `module.asr` and its models, `bb.subtitle` 1.1.0, `font.base`, `bb.tpl.core`, `runtime.semantic-ort`, the Semantic
  model — is TEST-signed and is **already unavailable** in a product build. Adding roots makes only packages signed by
  those roots available; it removes nothing that a product build has today.
- **Engineering builds (`BBF_PKG_TEST_TRUST`)** keep accepting the TEST keys and would accept the new roots as well:
  every engineering workflow keeps working unchanged. TEST keys are never accepted by a product build (F-04) — this
  is not changed and must not be.
- **The integrated Studio is a dependency set, not one package.** For FP32 in a product build the following must be
  production-signed together, or the Studio degrades exactly as a product build does today: `bb.subtitle` 1.2.0
  (native) **and** `font.base` + `bb.tpl.core` (data; without them the Studio has no fonts/templates), the runtime
  successor `runtime.semantic-ort` 1.32.0-bb.3 (native; same bytes as bb.2, new manifest), and the locally built model
  manifest (model, L2). Media/ASR/Director stay TEST-only and unavailable in product builds until they are signed in
  their own decisions; the Studio's handoffs from them stay unavailable there (as today).
- No silent fallback: a product build that finds `bb.subtitle` 1.1.0 TEST-signed refuses it (untrusted) and shows the
  Studio as unavailable; it never accepts a TEST key and never downgrades to an unsigned path.

## 4. Signing procedures (offline; inputs fixed before the ceremony)

| Package | Version | Class / key | Bytes signed | Inputs verified offline before signing |
|---|---|---|---|---|
| Subtitle engine | `bb.subtitle` **1.2.0** (production; the engineering identity `1.2.0-eng.1` is never re-signed) | `native` / `prod-bb-native-engines-1` | the engine package manifest from `engines/subtitle/packaging/make_packages.py --engine-version 1.2.0 --semantic-runtime-id runtime.semantic-ort` | source SHA; one CI build (locked MinGW, `-DBBS_SEMANTIC_MODEL=eng` with the production version), module surface gate, archive/manifest/DLL digests; a second build byte-identical or the record says it is not (RS-2) |
| Runtime | `runtime.semantic-ort` **1.32.0-bb.3** | `native` / `prod-bb-semantic-runtime-1` (or the engines key, see E2a) | a new manifest over the **unchanged** bb.2 payload bytes (`bb_onnxruntime_mt.dll` 67beeb1e…, `bbss_ort.dll` 2b90e559…) | payload digests equal bb.2; the bb.2 TEST manifest is never re-signed |
| Model (L2) | `bb.semantic.shenavasanj-fp32` **1.0.0-bb.2** (proposed; new version for the deterministic archive) | `model` / `prod-bb-model-1` | the manifest produced by `build_local_model_package.py --deterministic --version 1.0.0-bb.2` on two devices (identical) | §6 reproduction record; content pins ONNX 189cd1a5…, vocab 8d960672…, LICENSE pinned in `PIN.txt` first |
| Data | `font.base` 1.0.1, `bb.tpl.core` 1.0.1 (new versions; 1.0.0 bytes stay TEST-only) | `data` / `prod-bb-data-1` | their manifests from `make_packages.py` | byte-identical payload to 1.0.0 |

Each signature: `{"alg":"ed25519","key_id":…,"sig":…}` over `"blueberry.package-manifest.v1" + "\n" + manifest bytes`.
After signing: verify every `.sig` with a production-configured verifier build against the candidate roots **before**
the E2 source change is merged; record (package, version, manifest sha256, archive sha256, key id, date, operator).

## 5. Practical offline ceremony (owner-executed)

1. **Machine:** a laptop with storage wiped, network hardware disabled (Wi-Fi/Bluetooth off in firmware, no cable),
   booted from a verified Linux live image. Two operators if possible (one runs, one reads and records).
2. **Carry in (read-only USB):** the repository at the reviewed commit (for `engines/semantic/packaging/ed25519_ref.py` (pure-Python Ed25519, identical copies under each engine) and
   the verifier), the unsigned manifests of §4 and their digest list from the CI runs. Verify the digests first.
3. **Generate** each key: `seed = os.urandom(32)` in Python on the offline machine; derive the public key with the
   repository's `ed25519_ref.public_key(seed)`. Record key id, public key hex and fingerprint on paper and on the
   carry-out USB. Never print or copy the seed outside step 4.
4. **Custody:** write each seed to two encrypted removable media (e.g. LUKS/VeraCrypt with a passphrase held by the
   owner), stored in two separate physical locations; optionally split with Shamir 2-of-3. No cloud, no password
   manager sync, no GitHub secret, no CI.
5. **Sign** the manifests of §4 with `ed25519_ref.sign(seed, DOMAIN + b"\n" + manifest)`, write the `.sig` files, verify
   each signature with `ed25519_ref.verify`; then wipe RAM (power off).
6. **Carry out (separate USB):** public keys, `.sig` files, the ceremony record. Nothing else.
7. **Publish trust (E2):** one reviewed PR adding the public keys (with allow class, validity window and, with P1, the
   scope) to `k_production_roots`; CI proves the production verifier accepts exactly the signed packages and still
   refuses every TEST key.
8. **Rotation/revocation:** successors sign new versions only (envelope allows up to 4 signatures for overlap);
   revocation is the catalogue's `revoked_keys` plus new versions under a new key.

## 6. Remaining owner-authorised steps (separate from the implemented engineering behaviour)

E1 ceremony; E2a roots (+ E2b P1); production `bb.subtitle` 1.2.0 issuance (E3) and the data/runtime/model
successors; C1–C3 licensing incl. FriBidi RS-5; #105 A1–A10 on RD-A/RD-B; B1 Persian review (#58); E4 activation;
E5 release. None is done by ACT03.
