/* API client internals shared by the src/net sources (not public ABI). Owner: A-CORE. PH03-CR-001. */
#ifndef BBF_API_INTERNAL_H
#define BBF_API_INTERNAL_H
#include "bbf/bbf_api.h"

/* credential store (bbf_api_cred.c) */
int bbf__cred_save(const char *origin, const char *account_id, const char *refresh);
int bbf__cred_load(const char *origin, char account_id[37], char *refresh, size_t cap);
int bbf__cred_delete(const char *origin, const char *account_id);
const char *bbf__cred_backend(void);       /* "credential-manager" | "memory" */
void bbf__wipe(void *p, size_t n);
/* 1 when t is "<prefix>" + [A-Za-z0-9_-]{43,128} (auth.v1.json TokenPair patterns) */
int bbf__api_token_ok(const char *t, const char *prefix);
/* common.v1 UtcTimestamp */
int bbf__api_utc_timestamp_ok(const char *s);
/* policy/errors.v1.json: native status for a Problem code; unknown code classified by HTTP status */
int bbf__api_problem_status(const char *code, int http_status);
#endif
