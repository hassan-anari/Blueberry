/* REQ-9 (bbf_ui.h): additive, size-gated UI service binding. Owner: A-CORE (interface).
 * v1-sized callers keep working and nothing beyond their declared size is read; a live context is borrowed, not
 * copied; bbf_ui_quiesce is safe with and without a shell. Public API only (no window is opened). */
#include "bbf/bbf_ui.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#ifndef BB_REAL_UI
#define BB_REAL_UI 0
#endif

int main(void) {
    bbf_error e;
    bbf_ui *ui;
    bbf_ui_services s;
    bbf_ui_context c;
    bbf_platform_init(NULL);
    CHECK(BBF_UI_SERVICES_V1_SIZE == (uint32_t)(sizeof(uint32_t) * 2 + sizeof(void *) * 3));
    CHECK(sizeof(bbf_ui_services) > BBF_UI_SERVICES_V1_SIZE);
    CHECK_EQ_INT(bbf_ui_quiesce(NULL, 0), BBF_OK);
    /* v1 caller: the context field lies beyond its size and holds garbage: it must never be read */
    memset(&s, 0, sizeof s);
    s.abi = 1;
    s.size = BBF_UI_SERVICES_V1_SIZE;
    s.context = (const bbf_ui_context *)(uintptr_t)1;
    ui = bbf_ui_new(&s, &e);
#if BB_REAL_UI
    CHECK(ui != NULL);
    CHECK_EQ_INT(bbf_ui_quiesce(ui, 100), BBF_OK);
    CHECK(bbf_ui_route_count(ui) > 0);
#else
    CHECK(ui == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
#endif
    bbf_ui_free(ui);
    /* smaller than v1: refused */
    s.size = BBF_UI_SERVICES_V1_SIZE - 1;
    CHECK(bbf_ui_new(&s, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    /* current caller with a quarantined live context (no pm, no update, no workspace) */
    BBF_STRUCT_INIT_HEADER(s, bbf_ui_services, 1);
    BBF_STRUCT_INIT_HEADER(c, bbf_ui_context, 1);
    c.registry_quarantined = 1;
    c.registry_status = BBF_E_FORMAT;
    c.pkgmgr_status = BBF_E_FORMAT;
    c.update_status = BBF_E_UNAVAILABLE;
    s.context = &c;
    ui = bbf_ui_new(&s, &e);
#if BB_REAL_UI
    CHECK(ui != NULL);
    c.generation++;                       /* the root changes it in place; the UI re-reads, never copies */
    CHECK_EQ_INT(bbf_ui_quiesce(ui, 100), BBF_OK);
#else
    CHECK(ui == NULL);
#endif
    bbf_ui_free(ui);
    printf("ui_context=checked\n");
    return CHECK_DONE("test_ui_context");
}
