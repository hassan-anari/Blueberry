/* TEST-ONLY bbf_pkgreg fixture controls (see pkgreg_fixture.c). Owner: D-PACKAGES. Never production. */
#ifndef BB_PKGREG_FIXTURE_H
#define BB_PKGREG_FIXTURE_H
extern int g_fx_reg_fail_commit;
extern int g_fx_reg_fence_unknown;
extern int g_fx_reg_open_handles;
extern int g_fx_reg_commits;
extern char g_fx_bound_root[1024];
int fx_storage_pin_add(const char *packages_root, const char *id, const char *ver, int *pins);
#endif
