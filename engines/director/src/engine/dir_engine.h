/* bb.director engine module — internal header (harnesses link the static library; the DLL exports bbf_module_entry only). */
#ifndef DIR_ENGINE_H
#define DIR_ENGINE_H
#include "bbf/bbf_interop.h"     /* native contract 1.5.0 public header (frozen v1 prefix + interop minor 1) */
#include "dir_catalog.h"

#define DIR_MODULE_ID "bb.director"

const bbf_module_desc *dir_engine_desc(void);
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
int dir_engine_add_pack_root(bbf_module_inst *m, const char *root);   /* harness: extra pack root (IR-05) */
const dir_catalog *dir_engine_catalog(bbf_module_inst *m);
const char *dir_engine_build_info(void);
const char *dir_status_name(int st);

/* PH05-M-ADOPT01: how the module instance finds asset packs, fixed at create() from the host table it was given
 *   DIR_HOST_SERVICES     native contract 1.5.0 host (size >= BBF_HOST_API_V1_1_SIZE) with usable services: pins are
 *                         resolved ONLY through asset leases (dir_assets.h); nothing is scanned; OD-9 truthful failure
 *   DIR_HOST_NO_SERVICES  1.5.0 host that offers no services (old trust gate): pinned packs -> BBF_E_UNAVAILABLE
 *   DIR_HOST_LEGACY       NULL host or a pre-1.5 table (engineering harnesses of the accepted PH05-M01/M02 suites only):
 *                         explicit development pack roots, pre-adoption behaviour; never reachable through the 1.5
 *                         package manager (an engine manifest with "consumes" is refused by older package managers) */
enum { DIR_HOST_LEGACY = 0, DIR_HOST_NO_SERVICES = 1, DIR_HOST_SERVICES = 2 };
int dir_engine_host_mode(bbf_module_inst *m);
struct dir_asset_src;
const struct dir_asset_src *dir_engine_asset_src(bbf_module_inst *m);   /* services + module_ctx of this generation */
const bbf_host_api *dir_engine_host(bbf_module_inst *m);
const char *dir_engine_manifest_json(void);   /* describe() output (tests) */
#endif
