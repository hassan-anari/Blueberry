# Core update manifest — schema 1 (GitHub Releases)

Owner: D-PACKAGES. Code: `src/update/bbf_update.c` (public contract `include/bbf/bbf_update.h`, v1.2.0). Controlled fixtures only in Phase 02 — no publication.

Release layout (proposal per DISTRIBUTION_AND_UPDATES D03; asset names are a D proposal, not existing assets):
- tag `vX.Y.Z` (strict SemVer after `v`; drafts, pre-releases and pre-release tags ignored on the stable channel)
- `blueberry-update-<platform>.json` + `.sig` — this manifest, signed with an `update`-permission key, domain
  `blueberry.core-update-manifest.v1`
- the payload ZIP named in `payload.name`

```json
{ "schema": 1, "product": "blueberry-core", "version": "1.2.0", "platform": "windows-x64", "channel": "stable",
  "core_api": 1, "entry": "blueberry.exe", "data_migration": false, "registry_format": 2,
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
- `registry_format` (optional, integer 1 or 2; absent = 1): 1 = the build persists packages in `registry.json`,
  2 = the build uses `packages.db` through `bbf_pkgreg` (PH02-DEC-011). An explicit last-known-good recovery to a
  version whose format is lower than this installation's is refused with `BBF_E_INCOMPATIBLE` (D11-8): such a build
  would write `registry.json`, which is never imported again.
