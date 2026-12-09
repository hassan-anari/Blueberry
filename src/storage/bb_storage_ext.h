/* C-STORAGE private test hooks. NOT part of the shared contract and NOT compiled into the production library:
 * the public extension API is include/bbf/bbf_storage_ext.h (contract v1.1.0, CR-001); its bbf_ names are implemented
 * directly by src/storage. These hooks exist only in the `bb_storage_testhooks` variant (BB_STG_TEST_HOOKS) that
 * tests/storage links; the `bb_storage` library shipped and used by every other target has none of them (CR-001 §3:
 * test hooks, raw sqlite3* access and the latest-schema probe stay storage-private). */
#ifndef BB_STORAGE_EXT_H
#define BB_STORAGE_EXT_H
#include "bbf/bbf_storage_ext.h"
BBF_EXTERN_C_BEGIN

#if defined(BB_STG_TEST_HOOKS)
void bb_stg_test_set_target_schema(int version);   /* 0 = latest */
void bb_stg_test_set_vfs(const char *vfs_name);     /* NULL = default VFS */
void *bb_stg_test_sqlite(bbf_store *s);             /* raw sqlite3* for negative tests */
void bb_stg_test_fail_writes(int n);               /* next n storage file writes report disk full */
void bb_stg_test_unbind_pkgreg(void);
/* called inside bbf_pin_add (P1..P2) and bbf_pin_add_verified (V1..V2) between the pin commit and the fresh registry read */
void bb_stg_test_set_pin_hook(void (*fn)(void *user), void *user);              /* forget bbf_pkgreg_bind_storage (each test binds its own root) */
/* v1.3.0: the next packages.db pre-migration backups fail while on (the migration must not start) */
void bb_stg_test_pkgreg_fail_premigration_backup(int on);
/* Phase 03: the next storage-generated ids (FIFO, up to 16; NULL clears) */
void bb_stg_test_force_uuid(const char *id);
#endif
int bb_stg_latest_schema(void);

BBF_EXTERN_C_END
#endif
