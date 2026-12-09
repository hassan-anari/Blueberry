/* PH03-INT-QA02 (E-QA) independent check of the OD-10 PROPOSAL (commit 1e19d69, not adopted): size gate of the six
 * appended bbf_ui_account_ops members at the UI service boundary (bb_services_account), older-root behaviour, ABI
 * prefix stability and the abi refusal. E-QA owned; not part of the product build. No network, no composition root:
 * a hand-built bbf_ui_context with stub operations. Markers: QA-OD10 <id> PASS|FAIL, QA-SUMMARY. */
#include "bbf/bbf_ui.h"
#include "bbf/bbf_contract.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int g_pass, g_fail;
#define QA(id, cond) do { int ok_ = (cond) ? 1 : 0; printf("QA-OD10 %s %s\n", id, ok_ ? "PASS" : "FAIL"); if (ok_) g_pass++; else g_fail++; } while (0)

static int calls;
static int st(void *u) { (void)u; return BBF_ACCT_SIGNED_OUT; }
static char *cj(void *u, bbf_error *e) { (void)u; (void)e; return NULL; }
static int si(void *u, const char *a, const char *b, bbf_error *e) { (void)u; (void)a; (void)b; (void)e; return BBF_OK; }
static int rg(void *u, const char *a, const char *b, const char *c, bbf_error *e) { (void)u; (void)a; (void)b; (void)c; (void)e; return BBF_OK; }
static int so(void *u, int k, bbf_error *e) { (void)u; (void)k; (void)e; return BBF_OK; }
static int rc(void *u, const char *a, bbf_error *e) { (void)u; (void)a; (void)e; return BBF_OK; }
static int ve(void *u, const char *c, bbf_error *e) { (void)u; (void)c; (void)e; calls++; return BBF_OK; }
static int a0(void *u, bbf_error *e) { (void)u; (void)e; calls++; return BBF_OK; }
static int sl(void *u, int on, bbf_error *e) { (void)u; (void)on; (void)e; calls++; return BBF_OK; }

static void fill(bbf_ui_account_ops *o) {
    BBF_STRUCT_INIT_HEADER(*o, bbf_ui_account_ops, 1);
    o->state = st; o->current_json = cj; o->sign_in = si; o->register_account = rg; o->sign_out = so; o->recover = rc;
    o->sync_json = cj;
    o->verify_email = ve; o->link_workspace = a0; o->sync_now = a0; o->set_live = sl; o->export_start = a0;
    o->status_json = cj;
}
static int od10_none(const bb_account_service *a) {
    return !a->verify_email && !a->link_workspace && !a->sync_now && !a->set_live && !a->export_start && !a->status_json;
}
static int od10_all(const bb_account_service *a) {
    return a->verify_email && a->link_workspace && a->sync_now && a->set_live && a->export_start && a->status_json;
}
static int od8_bound(const bb_account_service *a) {
    return a->state && a->sign_in && a->sign_out && a->recover && a->sync_json && a->register_account && !a->why_key;
}

int main(void) {
    static bbf_ui_context ctx;
    bbf_ui_account_ops o;
    const bb_account_service *a;
    memset(&ctx, 0, sizeof ctx);
    ctx.abi = 1; ctx.size = (uint32_t)sizeof ctx;

    /* layout: the six members are appended after sync_json, in the proposed order, and V1 size = old sizeof */
    QA("L-01 BBF_UI_ACCOUNT_OPS_V1_SIZE == offsetof(verify_email)",
       BBF_UI_ACCOUNT_OPS_V1_SIZE == offsetof(bbf_ui_account_ops, verify_email));
    QA("L-02 verify_email directly after sync_json",
       offsetof(bbf_ui_account_ops, verify_email) >= offsetof(bbf_ui_account_ops, sync_json) + sizeof(void *));
    QA("L-03 appended order verify<link<sync_now<set_live<export<status = last member",
       offsetof(bbf_ui_account_ops, verify_email) < offsetof(bbf_ui_account_ops, link_workspace) &&
       offsetof(bbf_ui_account_ops, link_workspace) < offsetof(bbf_ui_account_ops, sync_now) &&
       offsetof(bbf_ui_account_ops, sync_now) < offsetof(bbf_ui_account_ops, set_live) &&
       offsetof(bbf_ui_account_ops, set_live) < offsetof(bbf_ui_account_ops, export_start) &&
       offsetof(bbf_ui_account_ops, export_start) < offsetof(bbf_ui_account_ops, status_json) &&
       sizeof(bbf_ui_account_ops) == offsetof(bbf_ui_account_ops, status_json) + sizeof(void *));
#ifdef QA_OLD_SIZEOF   /* sizeof(bbf_ui_account_ops) compiled from the d9d12f0 header (1.4.0 OD-8 layout) */
    QA("L-04 V1 size equals the 1.4.0 (d9d12f0) sizeof", BBF_UI_ACCOUNT_OPS_V1_SIZE == (uint32_t)QA_OLD_SIZEOF);
#endif

    /* full size: all six bound */
    fill(&o); ctx.account_ops = &o; bb_services_bind(&ctx);
    a = bb_services_account();
    QA("G-01 full size: OD-8 bound and all six OD-10 members bound", od8_bound(a) && od10_all(a));

    /* 1.4.0 root (size = V1): OD-8 still bound, every OD-10 member unavailable (NULL) */
    fill(&o); o.size = BBF_UI_ACCOUNT_OPS_V1_SIZE; a = bb_services_account();
    QA("G-02 V1 size (1.4.0 root): OD-8 bound, OD-10 all NULL (unavailable)", od8_bound(a) && od10_none(a));

    /* partial: size covers verify..export but not status_json -> all-or-nothing, none bound */
    fill(&o); o.size = (uint32_t)offsetof(bbf_ui_account_ops, status_json); a = bb_services_account();
    QA("G-03 size short of status_json: OD-10 none bound (all-or-nothing)", od8_bound(a) && od10_none(a));

    /* stale pointers from an earlier full binding are not kept after the root shrinks (struct re-zeroed per call) */
    fill(&o); a = bb_services_account();
    o.size = BBF_UI_ACCOUNT_OPS_V1_SIZE; a = bb_services_account();
    QA("G-04 re-read after size shrink: no stale OD-10 pointer", od10_none(a));

    /* size below sync_json (older than OD-8): nothing bound, reason shown */
    fill(&o); o.size = (uint32_t)offsetof(bbf_ui_account_ops, sync_json); a = bb_services_account();
    QA("G-05 size below sync_json: account service unavailable with reason", !a->state && od10_none(a) && a->why_key);

    /* abi != 1 refused */
    fill(&o); o.abi = 2; a = bb_services_account();
    QA("G-06 account_ops abi=2 refused", !a->state && od10_none(a) && a->why_key);

    /* no account ops in the context (root built without online) */
    ctx.account_ops = NULL; a = bb_services_account();
    QA("G-07 no account_ops: unavailable with reason", !a->state && od10_none(a) && a->why_key);

    /* older/shorter CONTEXT: bb_services_bind refuses it (no context at all), so nothing is reachable */
    fill(&o); ctx.account_ops = &o; ctx.size = BBF_UI_CONTEXT_V1_SIZE;   /* a pre-1.4.0 root's context */
    bb_services_bind(&ctx); a = bb_services_account();
    QA("G-08 pre-1.4.0 bbf_ui_context (V1 size): refused at bind (fail-closed), account unavailable",
       bb_services_context() == NULL && !a->state && od10_none(a));
    ctx.size = (uint32_t)offsetof(bbf_ui_context, recovery_ops);           /* covers account_ops, not recovery_ops */
    bb_services_bind(&ctx); a = bb_services_account();
    QA("G-08b context short of recovery_ops: refused at bind (fail-closed)", bb_services_context() == NULL && od10_none(a));

    /* binding never calls an operation (no network authorisation without a user action) */
    QA("G-09 binding made no OD-10 call", calls == 0);
    bb_services_bind(NULL);
    printf("QA-SUMMARY suite=qa_int02_od10_gate pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
