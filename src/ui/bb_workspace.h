/* Workspace, brand, account and sync services as the UI consumes them (owner: B-UI, internal). Phase 03 PH03-B01.
 *
 * Same rule as bb_services.h: a NULL function is "unavailable" and is shown with its reason, never as loading and never
 * as an empty success. The product binding reads the live REQ-9 context (bbf_ui_context): the OPEN workspace and its
 * scope are real today; the operations (list / create / open / brands / account / sync) need the additive context
 * fields requested in docs/development/phase03/agents/B-UI/INTERFACE_REQUIREMENTS.md (REQ-B-A-01..03, REQ-B-C-01) and
 * stay unbound (unavailable) until A lands them. Tests install LABELLED adapters with bb_services_set_ws; the views
 * show a "Test fixture" badge then. Nothing here opens a database or implements storage, accounts or sync.
 * Main (UI) thread only. */
#ifndef BB_WORKSPACE_H
#define BB_WORKSPACE_H
#include "bbf/bbf_core.h"

#define BB_WS_MAX 32
#define BB_BRAND_MAX 32

typedef struct bb_ws_row {
    char id[37], name[96];
    char state[24];        /* "ok" | "missing_database" | "unreadable" | "newer_schema" (bbf_store_list_workspaces_json) */
    char kind[12];         /* "local" | "online" */
    char account_id[64];   /* online: the account it belongs to; "" local */
} bb_ws_row;

typedef struct bb_brand_row { char id[37], name[96], locale[8]; } bb_brand_row;

typedef struct bb_ws_service {
    void *user;
    const char *fixture;            /* non-NULL: labelled test adapter (badge text) */
    const char *why_key;            /* i18n key: why the operations are unavailable (NULL: generic) */
    /* identity of the OPEN workspace (real in the product: the context's store id and scope); "" none open */
    char open_ws[37], open_brand[37];
    /* REQ-B-A-01 / REQ-B-A-02 / REQ-B-C-01 operations; NULL = unavailable */
    char *(*list_json)(void *user, bbf_error *err);
    int (*create)(void *user, const char *name, char out_id[37], bbf_error *err);
    int (*open)(void *user, const char *ws_id, const char *brand_id, bbf_error *err);
    char *(*brands_json)(void *user, bbf_error *err);
    int (*brand_create)(void *user, const char *name, const char *locale, char out_id[37], bbf_error *err);
    /* PH03-INT02 R2 (F-INT-02): OD-6 close and last persisted selection (never opened implicitly); NULL = unavailable */
    int (*close)(void *user, bbf_error *err);
    int (*last_selection)(void *user, char ws[37], char brand[37]);
} bb_ws_service;

enum { BB_ACCT_UNAVAILABLE = 0, BB_ACCT_SIGNED_OUT, BB_ACCT_SIGNING_IN, BB_ACCT_SIGNED_IN, BB_ACCT_EXPIRED, BB_ACCT_ERROR };

typedef struct bb_account_service {
    void *user;
    const char *fixture;
    const char *why_key;
    int (*state)(void *user);                                    /* BB_ACCT_* (bbf_account_state, REQ-B-A-03) */
    char *(*current_json)(void *user, bbf_error *err);           /* {"account_id","email","display_name","server"} */
    int (*sign_in)(void *user, const char *email, const char *password, bbf_error *err);   /* async; see state() */
    int (*sign_out)(void *user, int keep_local_data, bbf_error *err);
    int (*recover)(void *user, const char *email, bbf_error *err);
    char *(*sync_json)(void *user, bbf_error *err);              /* per OPEN workspace; never a synthetic "synced" */
    /* PH03-INT02 R2 (F-INT-02): OD-8 registration (invite-only; async, result through state()/status) */
    int (*register_account)(void *user, const char *email, const char *password, const char *invite, bbf_error *err);
    /* OD-10 (proposal; bound only when the root's account_ops size covers them); NULL = unavailable */
    int (*verify_email)(void *user, const char *code, bbf_error *err);
    int (*link_workspace)(void *user, bbf_error *err);
    int (*sync_now)(void *user, bbf_error *err);
    int (*set_live)(void *user, int on, bbf_error *err);
    int (*export_start)(void *user, bbf_error *err);
    char *(*status_json)(void *user, bbf_error *err);
} bb_account_service;

/* OD-10 status_json as the UI reads it (unknown keys ignored); 0 ok */
typedef struct bb_online_status {
    char origin[160], source[12], acct_state[16], last_error[160], request[12], verify[12];
    int configured, network, ws_open, linked, other_account, linking;
    char live_mode[16];
    int live_on;
    char export_state[16], export_path[260], export_error[160];
} bb_online_status;
int bb_online_status_parse(const char *json, bb_online_status *out);

/* PH03-INT02 R2: the server origin the user may enter (AUTH-01 Server): an exact https origin (scheme, host, optional
 * port, no path/query/userinfo), or http only to a loopback host (local test servers) - the bbf_api rule. 1 = valid. */
int bb_origin_valid(const char *origin);

/* product: the live context (refreshed on every call); tests: the labelled adapters */
const bb_ws_service *bb_services_ws(void);
const bb_account_service *bb_services_account(void);
void bb_services_set_ws(const bb_ws_service *ws, const bb_account_service *acct);   /* tests only; NULL restores */

/* JSON readers (cJSON; unknown keys ignored). Return rows (>= 0) or < 0 when the document is not the expected shape. */
int bb_ws_rows(const char *json, bb_ws_row *out, int cap);
int bb_brand_rows(const char *json, bb_brand_row *out, int cap);
typedef struct bb_account_info { char account_id[64], email[128], display_name[96], server[128]; } bb_account_info;
int bb_account_parse(const char *json, bb_account_info *out);                    /* 0 ok */
typedef struct bb_sync_info { char mode[12], state[16], last_sync[40]; int pending_ops, conflicts; } bb_sync_info;
int bb_sync_parse(const char *json, bb_sync_info *out);                          /* 0 ok */
#endif
