/* Seed test (B-UI owns after G0 GO): the UI contract links and reports NOT_IMPLEMENTED until B implements it. */
#include "bbf/bbf_ui.h"
#include "bbf_check.h"
int main(void) {
    bbf_error e;
    bbf_ui_services s;
    bbf_route_info r;
    BBF_STRUCT_INIT_HEADER(s, bbf_ui_services, 1);
    BBF_STRUCT_INIT_HEADER(r, bbf_route_info, 1);
    CHECK(bbf_ui_new(&s, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_ui_route_count(NULL) == BBF_E_ARG);
    CHECK(bbf_ui_route_get(NULL, 0, &r) == BBF_E_ARG);
    CHECK(BBF_ROUTE_NOT_IMPLEMENTED == 0);   /* zero-initialised route state is the honest default */
    return CHECK_DONE("test_ui_seed");
}
