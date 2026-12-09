/* TEST-ONLY bbf_pkgreg / storage-extension fixture controls (see pkgreg_fixture.c). Owner: D-PACKAGES. Never production. */
#ifndef BB_PKGREG_FIXTURE_H
#define BB_PKGREG_FIXTURE_H
#include "bbf/bbf_storage.h"
extern int g_fx_reg_fail_commit;
extern int g_fx_reg_fence_unknown;
extern int g_fx_reg_open_handles;
extern int g_fx_reg_commits;
extern int g_fx_reg_migrated;
extern int g_fx_refs_fail;
extern char g_fx_bound_root[1024];
extern void (*g_fx_pin_between)(void *user);
extern void *g_fx_pin_between_user;
int fx_storage_pin_add(const char *packages_root, const char *id, const char *ver, int *pins);
void fx_reg_unbind(void);
bbf_store *fx_store_open(const char *user_root);
void fx_store_close(bbf_store *s);
int fx_store_mark_restored(bbf_store *s);
#endif
