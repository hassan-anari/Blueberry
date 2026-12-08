# Package catalogue — schema 1

Owner: D-PACKAGES. Parser: `src/packages/pkg_catalog.c`. `catalog.json` + `catalog.json.sig`, fetched only on an
explicit user request (`bbf_pkg_catalog_fetch`), cached verified for offline views (`bbf_pkg_catalog_load_cached`).

```json
{ "schema": 1, "serial": 42, "expires_ms": 1767225600000, "revoked_keys": ["key-id"],
  "packages": [ { "id": "bb.font.vazir", "version": "1.2.0", "kind": "font", "platforms": ["any"],
                  "manifest": "bb.font.vazir-1.2.0.manifest.json", "manifest_sha256": "<64 hex>",
                  "archive_sha256": "<64 hex>", "archive_bytes": 123, "unpacked_bytes": 456,
                  "dependencies": [ { "id": "bb.base", "version": "^1.0.0" } ],
                  "core_api_min": 1, "core_api_max": 1 } ] }
```

- Signed by a key with the `catalog` permission, domain `blueberry.package-catalog.v1`.
- `serial` strictly increases; an equal serial is accepted only for byte-identical content (replay/rollback refused).
- `expires_ms` mandatory: an expired catalogue can be loaded from cache for display but never installed from.
- `revoked_keys` accumulate in the registry and can never be withdrawn by a later catalogue.
- The fetched manifest must hash to `manifest_sha256` and describe exactly the announced id/version/kind/dependencies.
- Optional `archive_sha256` lets the planner report cached archives as zero download (they are re-verified on use).
