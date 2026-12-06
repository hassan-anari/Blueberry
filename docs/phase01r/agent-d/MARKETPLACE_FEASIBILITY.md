# Centrally managed template marketplace — feasibility

Scope (owner decision): a **centrally curated** catalog for the initial product. No third-party sellers, payments or accounts
(explicitly out of scope).

## Prototype (implemented, `src/catalog.c`)

- **Source**: `catalog.json` + `packages/<id>/<version>/…` — a local folder or a static mirror of an HTTP endpoint (no server logic;
  a CDN/static host suffices). `bbsi catalog-build` is the publisher.
- **Client library**: `<lib>/<id>/<version>/` immutable install dirs + `library.json` (active version per id, favourites).
- **Integrity**: the catalog pins each package's manifest SHA-256; the manifest pins every file. Install and activation re-verify
  (tamper detected: `CAT-TAMPER-DETECTED`).
- **Features**: search (id / English / Persian name / category), category filter, compatibility (renderer min/max + capability
  whitelist → `compatible` flag), preview media field, installed / active / favourite status, install, version activation (= update),
  rollback (activate the older installed version), missing pinned version error, offline use of installed packages, offline import
  of a package folder.
- **Evidence**: `bbsi_tests` CAT-* (9 checks), `ci/factory_e2e.py` F-*/V-*/C-*.

## What a production version needs (not built here)

| Need | Why | Owner |
|---|---|---|
| HTTPS fetch + signature on `catalog.json` | the hash chain is only as trustworthy as the index | Unified Foundation package contract |
| Delta updates / download resume | packages with fonts are 0.1–0.4 MB; a 50-template refresh is still small, so low priority | Foundation |
| Server-side validation (same `bbsi validate` in CI) | reject bad packages before publication | Template team CI |
| Moderation / review queue | AI-generated packages need human approval (see sticker-tilt) | Content ops |
| Font licence registry | only OFL/redistributable fonts in packages | Content ops |

## Integration boundary with the shared package manager

The Subtitle Lab must not own a general package manager. The boundary proposed:

- **Template subsystem owns**: the `blueberry.template/1` schema, validation, capability negotiation, rendering, project pinning
  (`id`, `version`, `sha256`, `params`).
- **Shared package manager (Unified Foundation agent) owns**: discovery, download, signature, storage location, garbage collection,
  quotas, update policy. It treats a template package as an opaque content-addressed blob with metadata
  `{type:"caption-template", id, version, sha256, requires_renderer, capabilities[]}`.
- **Contract between them**: `install(id, version) -> local_dir` (immutable), `resolve(id, version) -> local_dir | MISSING`,
  `list_installed()`. libbbsi's `bbsi_cat_installed_path` already has this shape, so swapping the prototype for the shared manager
  is a replacement of `catalog.c`, not of the renderer or document model.

## Verdict

Feasible with a static catalog + hash chain. Curated publication of new looks without an app release is demonstrated
(3 families + a version update with unchanged executables). Payments, sellers and accounts stay out of scope.
