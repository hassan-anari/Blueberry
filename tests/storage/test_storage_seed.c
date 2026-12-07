/* Seed test (C-STORAGE owns after G0 GO): storage/settings contracts link and report NOT_IMPLEMENTED. */
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf_check.h"
int main(void) {
    bbf_error e;
    bbf_store_config c;
    int64_t rev = -1;
    BBF_STRUCT_INIT_HEADER(c, bbf_store_config, 1);
    CHECK(bbf_store_open(&c, "w", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_content_update(NULL, NULL, "id", 1, "{}", &rev, &e) == BBF_E_ARG);
    CHECK(bbf_settings_open("u", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(sizeof(((bbf_scope *)0)->workspace_id) == 37 && sizeof(((bbf_scope *)0)->brand_id) == 37);
    CHECK(BBF_THEME_SYSTEM == 0);            /* default mode System (fallback Dark is the resolver's job) */
    return CHECK_DONE("test_storage_seed");
}
