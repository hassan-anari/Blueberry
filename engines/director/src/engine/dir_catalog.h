/* Versioned asset catalogue (PH05 M5). Installed optional packs live under one or more pack roots, laid out
 * <root>/<package_id>/<version>/pack.json (schema blueberry.director.asset-pack/1, PR #6 packs). The catalogue is an
 * index built once (create / explicit rescan): package identity + dependencies + the asset ids each pack provides.
 * Nothing is loaded until a scene needs it: a scene pins packages (package_id, version, sha256) and only those packs
 * (plus their exact-version dependencies) are loaded for that request (scene-scoped loading).
 *   Package identity  sha256 = SHA-256 of the pack's pack.json bytes; pack.json pins every file's size + SHA-256, which
 *                     bb3d_matlib re-verifies on load (a file that fails is excluded, never used).
 *   Resolution order  1. asset id provided by a usable pinned asset pack (exact version) -> "pack:<id>@<version>"
 *                     2. built-in procedural asset (engine-versioned, always available, no download)
 *                     3. placeholder (missing asset): drawn as a marked block, reported, never fatal for rendering.
 *   Pinned revisions  an installed different version or a different pack.json hash never substitutes for a pin. */
#ifndef DIR_CATALOG_H
#define DIR_CATALOG_H
#include "dir_scene.h"

#define DIR_CAT_MAX_ROOTS 4

typedef enum { DIR_PIN_OK = 0, DIR_PIN_NOT_INSTALLED, DIR_PIN_VERSION_MISSING, DIR_PIN_HASH_MISMATCH, DIR_PIN_DEPENDENCY, DIR_PIN_INVALID } dir_pin_state;
typedef enum { DIR_ASSET_PACK = 0, DIR_ASSET_BUILTIN, DIR_ASSET_PLACEHOLDER } dir_asset_kind;

typedef struct dir_catalog dir_catalog;

dir_catalog *dir_catalog_create(void);
void dir_catalog_free(dir_catalog *c);
int dir_catalog_add_root(dir_catalog *c, const char *root);    /* scans root now; returns packs indexed */
/* PH05-M-ADOPT01: index one already-selected pack root (host asset lease mount or explicit engineering directory);
 * 0 when its pack.json is a Director asset pack naming exactly id@version. (The PH05-M02 F3 store scan is removed.) */
int dir_catalog_add_pack(dir_catalog *c, const char *dir, const char *id, const char *version);
const char *dir_catalog_pack_dep(const dir_catalog *c, int pack, int k);   /* "id@version" or NULL */
int dir_catalog_pack_count(const dir_catalog *c);
int dir_catalog_asset_count(const dir_catalog *c);             /* distinct (pack, asset) entries indexed */

typedef struct {
    int n_pins; dir_pin_state pin_state[DIR_MAX_PACKAGES];
    int complete;                     /* 1 when every pinned package is usable (unknown asset ids are then real errors) */
    char pack_dirs[DIR_MAX_PACKAGES * 2][520]; int n_pack_dirs;   /* load order (dependencies first) */
    int n_objects; dir_asset_kind *kind; char (*ref)[80];          /* per object: resolution + bb3d asset ref */
    int n_pack, n_builtin, n_placeholder;
} dir_resolution;

/* Resolves every pin and object asset of the scene. Returns 0, or -1 on allocation failure. */
int dir_catalog_resolve(const dir_catalog *c, const dir_scene *s, dir_resolution *r);
void dir_resolution_free(dir_resolution *r);
const char *dir_pin_state_name(dir_pin_state st);
const char *dir_asset_kind_name(dir_asset_kind k);
/* SHA-256 identity of an installed pack dir (pack.json bytes). 0 = ok. */
int dir_pack_identity(const char *pack_dir, char hex[65]);
#endif
