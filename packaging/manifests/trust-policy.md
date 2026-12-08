# Trust policy — packages, catalogue, core updates

Owner: D-PACKAGES. Code: `src/packages/pkg_trust.c`. Status: **production signing authority undecided
(PH02-DEC-009) → production trust store EMPTY → every signature check fails closed.**

## Roots and test isolation (F-04)
- Production roots are compiled into `pkg_trust.c` (`k_production_roots`, count 0). Adding one is a reviewed source
  change with key-custody evidence, never a runtime action.
- `bbf_pkg_trust_add` returns `BBF_E_FORBIDDEN` in the production library (`bb_packages`). PR #9's
  `dev-trust.json` beside the executable is removed.
- Fixture keys exist only in `bb_packages_testtrust` (`BBF_PKG_TEST_TRUST`), linked solely by `tests/packages`
  executables (never `bbf_app`/`blueberry`). They are generated from fixed seeds at test time (no key material in
  Git), must be named `test-*`, and the production verifier rejects any `test-*` key id or fixture-flagged key.
- `bbf_pkg_list_json` and the update status report `trust_mode` (`production` | `test-fixture`).

## Permissions (separate trust classes)
Each key carries an allow set: `data`, `model`, `asset`, `placeholder` (data-only classes), `native` (executable
code), `catalog`, `update`. A manifest must be signed by a key allowed for the class derived from its `kind`;
`signing_class` must name that class. A data key can never authorise native code, the catalogue or a core update.
Data-only packages never contain executables (names and magic bytes checked) and `bbf_pkg_native_entry` refuses them.

## Signatures
Ed25519 (RFC 8032) via A's `bbf_ed25519_verify` (Monocypher 4.0.2). Envelope
`{"alg":"ed25519","key_id":"…","sig":"<128 hex>"}` or `{"signatures":[…1..4]}` over
`domain + "\n" + exact bytes` with domains `blueberry.package-manifest.v1`, `blueberry.package-catalog.v1`,
`blueberry.core-update-manifest.v1` (no cross-document replay). Integrity never depends on TLS.

## Rotation, revocation, replay
- Rotation: keys have validity windows; documents may carry signatures from the outgoing and incoming key during the
  overlap; a signature by an expired key alone is refused.
- Revocation: signed catalogue `revoked_keys`; persisted; permanent; re-adding a key cannot undo it; installed
  packages are re-verified against the current store on `verify`, rollback and native entry.
- Replay/downgrade: catalogue serial monotonic + expiry; manifests bound to the catalogue by hash; per-package floor
  (highest version installed) blocks downgrade installs and imports; rollback to a retained, re-verified version is
  the only explicit downgrade. Core updates: floor = highest healthy version, failed versions never re-offered,
  last-known-good recovery requires the retained version's signed manifest and intact inventory.

## Open release decisions (not claimed)
Signing authority and custody, HSM/offline root, Authenticode identity, rotation cadence, revocation distribution
outside the catalogue — owner decisions (PH02-DEC-009, G11/G13).
