# Core update manifest — schema 1 (GitHub Releases)

Owner: D-PACKAGES. Code: `src/update/bbf_update.c` (public contract `include/bbf/bbf_update.h`, v1.2.0). Controlled fixtures only in Phase 02 — no publication.

Release layout (proposal per DISTRIBUTION_AND_UPDATES D03; asset names are a D proposal, not existing assets):
- tag `vX.Y.Z` (strict SemVer after `v`; drafts, pre-releases and pre-release tags ignored on the stable channel)
- `blueberry-update-<platform>.json` + `.sig` — this manifest, signed with an `update`-permission key, domain
  `blueberry.core-update-manifest.v1`
- the payload ZIP named in `payload.name`

```json
{ "schema": 1, "product": "blueberry-core", "version": "1.2.0", "platform": "windows-x64", "channel": "stable",
  "core_api": 1, "entry": "blueberry.exe", "data_migration": false, "registry_format": 3,
  "payload": { "name": "Blueberry-core-windows-x64-1.2.0.zip", "sha256": "<64 hex>", "bytes": 1, "unpacked_bytes": 2 },
  "files": [ { "path": "blueberry.exe", "sha256": "<64 hex>", "bytes": 2 } ] }
```

Rules: signed `version` must equal the tag (tag alone is never trusted); asset URLs come from release metadata and
must be on GitHub release hosts over HTTPS (loopback HTTP only for fixtures, via A's URL policy); the payload is
accepted only by hash + size and its extracted inventory must match exactly; versions at or below the running core
or the highest healthy version, and versions that failed a trial, are never offered.

v1.2.0 additions (schema stays 1; both fields are covered by the signature):
- `entry` must equal the platform's launcher entry `BBF_ACTIVATION_ENTRY` (`blueberry.exe` on Windows), because Core's
  launcher starts exactly `versions/<version>/<entry>` (`bbf_activation.h`).
- `registry_format` (optional, integer 1, 2 or 3; absent = 1): 1 = the build persists packages in `registry.json`,
  2 = the build uses `packages.db` through `bbf_pkgreg` (PH02-DEC-011, v1.2.0 storage), 3 = `packages.db` with the
  v1.3.0 installed-version membership schema increment (PH02-CR-003). Rules (D11-8, CR3-01):
  - recovery to a format-1 build from a packages.db installation is refused (`BBF_E_INCOMPATIBLE`): it would write
    `registry.json`, which is never imported again;
  - recovery / rollback to a build with format 2 from a format-3 installation REQUIRES the compatible pre-update
    `packages.db` backup taken when that build was left (every apply in a packages.db build takes one); the restore
    runs first, pm-less, through `bbf_update_resume_restore`; without that backup recovery is refused, and a rollback
    the newer build could not take part in leaves the registry quarantined until the restore completes;
  - an update whose format is lower than the installation's is never applied (`BBF_E_INCOMPATIBLE`).
  The update state records per transition `packages_db`, `packages_root`, `packages_db_schema`, `from_registry_format`,
  `registry_format` and `data_migration`.

PH09-REL-I01 (release engineering, schema stays 1): the core installer bundle carries this same document as
`release-manifest.json` and `blueberry-setup` verifies it with the rules above (no signature: unsigned engineering
bundles; authenticity remains a release gate). Additional fields, informational only and never used for policy by the
updater or the installer: `build_id` (deterministic build-recipe id), `source_sha`, `core_version`,
`contract_version`, `module_abi`, `signing` (`"unsigned-engineering"`), `release` (`false`). See
`docs/development/phase09/release-foundation/RELEASE_ENGINEERING.md`.

PH09-REL-I02 (schema stays 1): `channel` is `"stable"` or `"engineering"`, and which one a verifier accepts is trust
policy, never assumed. Production builds of the update manager accept only `"stable"` (signed by a production root;
none exist, PH02-DEC-009). The test-trust library additionally accepts `"engineering"` (signed by fixed-seed `test-*`
keys only). An engineering `blueberry-setup` accepts only `"engineering"`. Every Phase 09 bundle is `"engineering"`
and also carries `trust` (`"engineering-unsigned"` or `"engineering-test-trust"`), `production: false` and a `label`;
none is ever presented as stable or production. bbf_update persists the exact verified manifest and signature bytes
in `versions/<v>/update-manifest.json(.sig)` (read back and compared); setup persists the exact verified bundle
manifest bytes in `<prefix>/manifests/<v>.json`. Both are re-verified by one verifier (`src/setup/setup_verify.c`).
