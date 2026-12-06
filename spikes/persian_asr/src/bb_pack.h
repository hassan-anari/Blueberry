/* Phase 01R-A language / model pack proof of concept (not the production package manager).
 *
 * Catalog (shipped with the app, small): packs/catalog.json = {"catalog_version":1,"packages":[manifest,...]}
 * Manifest keys (LANGUAGE_PACK_CONTRACT.md): package_id, version, kind, language[], engine, engine_abi,
 *   model_format, precision, license, redistribution, source{repo,revision,url}, files[{name,url,sha256,bytes,extract?}],
 *   download_bytes, installed_bytes, runtime_dependencies[], compat{os[],min_core_api}, capabilities{}, engine_config{}
 * Installed layout: <packs_dir>/<package_id>/ (model files) + bbpack.json (manifest + state + per-file SHA-256 of the
 *   installed files). Installation is transactional: files are staged in <packs_dir>/.staging/<id>, verified, then the
 *   folder is renamed into place; a failed or cancelled install leaves nothing behind.
 */
#ifndef BB_PACK_H
#define BB_PACK_H
#include <stddef.h>
#include <stdint.h>

typedef struct bb_pack_installed {
    char id[128], version[32], engine[64], language[64], dir[1024], license[96], source[16];
    int engine_abi;
    uint64_t installed_bytes, download_bytes;
    char *engine_config_json; /* malloc'd */
    char *manifest_json;      /* malloc'd, whole bbpack.json */
} bb_pack_installed;

int bb_pack_get_installed(const char *packs_dir, const char *id, bb_pack_installed *out, char *err, size_t el);
void bb_pack_installed_free(bb_pack_installed *p);
/* calls fn for each installed package id */
int bb_pack_list_installed(const char *packs_dir, void (*fn)(const char *id, void *user), void *user);

typedef struct bb_pack_catalog bb_pack_catalog;
bb_pack_catalog *bb_pack_catalog_load(const char *path, char *err, size_t el);
void bb_pack_catalog_free(bb_pack_catalog *c);
int bb_pack_catalog_count(const bb_pack_catalog *c);
const char *bb_pack_catalog_id(const bb_pack_catalog *c, int i);
/* summary line fields for UI */
int bb_pack_catalog_describe(const bb_pack_catalog *c, const char *id, char *engine, size_t el, char *version, size_t vl,
                             uint64_t *download_bytes, uint64_t *installed_bytes, char *license, size_t ll);

typedef struct bb_pack_progress {
    void *user;
    void (*on_progress)(void *user, const char *stage, uint64_t done, uint64_t total); /* stage: download|verify|extract */
    volatile int *cancel;
} bb_pack_progress;

/* Download every file of the package (resumable, OS curl), verify SHA-256, extract, install. */
int bb_pack_install(const bb_pack_catalog *c, const char *id, const char *packs_dir, const bb_pack_progress *pr, char *err, size_t el);
/* Install from local files without network: src is a folder holding the package files (or a single file). Each
 * file is verified against the catalog SHA-256 before it is accepted. */
int bb_pack_import(const bb_pack_catalog *c, const char *id, const char *src, const char *packs_dir, const bb_pack_progress *pr, char *err, size_t el);
/* Re-hash installed files against bbpack.json. Returns 0 if intact, 1 if modified/missing (details in err). */
int bb_pack_verify(const char *packs_dir, const char *id, char *err, size_t el);
int bb_pack_remove(const char *packs_dir, const char *id, char *err, size_t el);

#endif
