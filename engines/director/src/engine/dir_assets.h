/* PH05-M-ADOPT01 — verified asset selection through the native contract 1.5.0 host services (CR-002, ASSET_RESOLUTION.md).
 * Replaces the PH05-M02 F3 interim store scan (removed) for product hosts:
 *   - every pin of a scene (asset_packages[] {package_id, version, sha256}) is leased with BBF_ASSET_PIN_EXACT and the
 *     content pin {content_path "pack.json", content_sha256 = pin.sha256} (IR-06: the pin is the SHA-256 of pack.json as
 *     listed in the signed inventory). The host and package manager choose and verify the version; the engine decides
 *     nothing about trust and never sees a store path;
 *   - exact-version dependencies named by a leased pack.json are leased the same way (exact version, no content pin:
 *     the signed manifest identity of that version is what the package manager verifies);
 *   - every byte the renderer reads (pack.json, materials, bindings, textures, GLB) is an asset_file_open view of a
 *     host-held, inventory-verified file, served through a bb3d mount ("bbf-lease:<n>"), never a path;
 *   - leases are owned by the request (run()) or by the interactive session that acquired them and are released, and
 *     their mounts removed, before the owner returns / closes; destroy() releases anything left (defensive).
 * Truthful failure (OD-9, Amendment B): a pinned pack that is not installed (or whose dependency is not) ->
 * BBF_E_NOT_FOUND; identity/content/digest mismatch -> BBF_E_VERIFY; any other service status is returned as is
 * (BBF_E_STATE, BBF_E_BUSY, BBF_E_FORBIDDEN, BBF_E_UNAVAILABLE). Placeholders are drawn only for unpinned content. */
#ifndef DIR_ASSETS_H
#define DIR_ASSETS_H
#include "dir_catalog.h"
#include "bbf/bbf_interop.h"

typedef struct dir_asset_src {          /* the module generation's services (host-owned; NULL svc = none offered) */
    const bbf_host_services_v1 *svc;
    void *module_ctx;
} dir_asset_src;

typedef struct dir_leases dir_leases;

/* 1 when the services table can be used (abi 1, size covers every member this engine calls) */
int dir_asset_src_usable(const dir_asset_src *src);

/* Leases every pin of `s` (and their exact dependencies), indexes the leased packs into a request-scoped catalogue and
 * resolves the scene against it into *r. Returns BBF_OK (r filled; pin states say which pins are usable) or a fatal
 * service status (nothing held). *out receives the lease set (release with dir_leases_release). */
int dir_leases_resolve(const dir_asset_src *src, const dir_scene *s, dir_leases **out, dir_resolution *r, char *msg, size_t mc);
/* the request/session catalogue built from the leased packs */
const dir_catalog *dir_leases_catalog(const dir_leases *ls);
/* OD-9: the status a render must fail with for an unusable pin (BBF_OK when every pin is usable) */
int dir_leases_pin_status(const dir_leases *ls, const dir_resolution *r, char *msg, size_t mc);
int dir_leases_count(const dir_leases *ls);
/* BBF_OK, or the status of the first verified read that failed for a reason other than "not in the inventory" (a file
 * whose bytes no longer match the signed inventory: BBF_E_VERIFY). Checked after building and after rendering. */
int dir_leases_read_status(const dir_leases *ls, char *msg, size_t mc);
/* releases every lease and removes every mount (any thread; idempotent for NULL) */
void dir_leases_release(dir_leases *ls);

/* asset_list(kind "asset-pack") JSON for a pack browser (host-owned string copied into a malloc'd buffer, free()) */
int dir_assets_list_json(const dir_asset_src *src, char **out_json, char *msg, size_t mc);

/* engine-wide live lease count (lifecycle checks; 0 after every request / session is finished) */
int dir_assets_live(void);
#endif
