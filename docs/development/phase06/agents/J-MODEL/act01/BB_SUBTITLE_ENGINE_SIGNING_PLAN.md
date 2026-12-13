# PH06-SEM-ACT02 — Signing plan for the new `bb.subtitle` engine package (Option A)

Status: **PLAN ONLY.** The owner has **not** authorised production signing, key generation, trust-root changes, new
engine issuance or product activation. None of them was performed. No key exists, no package was built, no trust store
was changed. This plan completes the piece missing from `SEMANTIC_TRUST_CEREMONY_PROPOSAL.md`.

## 1. Subject

| | Today | Planned successor |
|---|---|---|
| Package | `bb.subtitle` **1.1.0**, class `native`, zip `ac5dd636…10c9`, manifest `d30b4706…317b`, sig `709c0cc8…2f00`, `bb_subtitle.dll` `05a79857…afc3` (inventory `packaging/distribution/package-inventory.v1.json`) | `bb.subtitle` **1.2.0**: a new immutable version; 1.1.0 bytes, manifest and signature are never changed or re-signed (#105 D5) |
| Signature | engineering TEST key `test-bb-subtitle-ci` (`engines/subtitle/packaging/make_packages.py`, public seed) | production key §3; optional engineering twin under the same TEST key for CI only |
| Manifest | engine manifest without `semantic_model` | delta in `SEMANTIC_ADMISSION_PROPOSAL.md` §0 |

## 2. Build inputs (pinned, reviewed before any signature)

1. One source SHA on a reviewed branch; `engines/subtitle/CMakeLists.txt` `project(... VERSION 1.2.0)`,
   `engine_manifest.json` per Option A, `make_packages.py` `VERSIONS["bb.subtitle"] = "1.2.0"`.
2. One CI run (locked MinGW-w64 UCRT toolchain, as 1.1.0) emits **unsigned** manifest bytes + archive + per-file digests
   as a restricted artifact; the export gate (only `bbf_module_entry`, system-DLL imports only) must pass.
3. The owner verifies, offline, the digest list (archive, every file, `bb_subtitle.dll`) against the run before signing.
   RS-2: 1.1.0 is not reproducible (source SHA embedded); for 1.2.0 the build must be reproduced twice byte-identically
   or the plan records that it is not, before signing.

## 3. Compatibility with the existing trust store (verified in source, not changed)

- Production roots are compiled into `src/packages/pkg_trust.c` (`k_production_roots`, count **0**); adding one is a
  reviewed source change, never a runtime action; `bbf_pkg_trust_add` returns `BBF_E_FORBIDDEN` in production.
- A key is `{id, pub, allow, validity window}` (`pkg_key`); allow classes are enforced (a `model` or `data` key can never
  sign `native`); there is **no per-package scope**.
- Signature: Ed25519 envelope `{"alg":"ed25519","key_id":…,"sig":…}` or `{"signatures":[1..4]}` over
  `blueberry.package-manifest.v1` + `"\n"` + exact manifest bytes (domain-separated); test-* key ids are refused by the
  production verifier; test builds keep accepting `test-bb-subtitle-ci` for 1.1.0 and for an engineering 1.2.0 twin.

Proposed key: **`prod-bb-native-engines-1`**, Ed25519, allow `native` only, validity window set at the ceremony
(`not_before` = ceremony date, `not_after` per owner rotation cadence). Separate from `prod-bb-semantic-runtime-1` and
`prod-bb-semantic-model-1` so a compromise of one does not require re-issuing the others; because scope is by class
only, both native keys could technically sign any native package — the ceremony record states which packages each key
may sign, and a verifier-side package scope is a separate E2 option, not assumed here.

Effect on existing installations: 1.1.0 stays installed and selectable (rules/off); a document asking `model` is refused
by the host gate on 1.1.0. Production builds still refuse every TEST-signed package, including 1.1.0 — production
users get **only** production-signed engines once a root exists. The per-package version floor blocks downgrade from
1.2.0 to 1.1.0 except through rollback to a retained, re-verified version.

## 4. Ceremony steps (E1, owner-run, offline)

1. Generate `prod-bb-native-engines-1` on an air-gapped machine or hardware token; never in GitHub, CI secrets,
   caches or artifacts. Record key id, public key hex, fingerprint, date, operator.
2. Sign the verified `bb.subtitle-1.2.0.manifest.json` bytes (domain above); produce `.sig`; verify locally with the
   repository's verifier in a production-configured build against a candidate root list.
3. Rotation readiness: the envelope allows up to 4 signatures; a successor key signs **new** versions; revocation =
   catalogue `revoked_keys` (permanent) + new versions.

## 5. Trust publication (E2) and issuance

One reviewed change adds the public key to `k_production_roots` (allow `native`, window), plus the release inventory
entry for 1.2.0 (files, digests, producing run, signature key id). Issuance to users (E5) additionally needs C1–C3 and
FriBidi LGPL RS-5 (#80 R-1) resolved. Product activation (E4) needs #105 A1–A10 and B1.

## 6. What this branch does and does not contain

Contains: the Studio consumer side, the activation controller, the installer and this plan. Does not contain: a 1.2.0
build, any key, any signature, any trust-root change, any release.
