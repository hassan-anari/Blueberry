/* bb.director engine module — internal header (harnesses link the static library; the DLL exports bbf_module_entry only). */
#ifndef DIR_ENGINE_H
#define DIR_ENGINE_H
#include "bbf_interop_v1.h"      /* contracts/v1/native (frozen, read-only) */
#include "dir_catalog.h"

#define DIR_MODULE_ID "bb.director"

const bbf_module_desc *dir_engine_desc(void);
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
int dir_engine_add_pack_root(bbf_module_inst *m, const char *root);   /* harness: extra pack root (IR-05) */
const dir_catalog *dir_engine_catalog(bbf_module_inst *m);
const char *dir_engine_build_info(void);
const char *dir_status_name(int st);
#endif
