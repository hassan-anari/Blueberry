/* E-QA PH03-E01-DELTA: independent delta checks for R-1 (QA-PH03-01) on PR #36. Owner: E-QA.
 * Reuses the qa_ph03_core.c loopback server and helpers verbatim (the file is included unchanged; its main is renamed and
 * never called), so the accepted 63-check suite stays byte-identical. Cases:
 *   D-01  a cancelled WAITER is never replayed: the owner's keyed POST is sent twice (401 + replay), the cancelled one once
 *   D-02  cancelling the refresh OWNER does not abort or duplicate the refresh: one refresh, no reuse, a later waiter
 *         succeeds on the rotated token, the cancelled owner is not replayed
 *   D-03  four waiters cancelled together while the owner refreshes: one refresh, no reuse, owner succeeds, session kept
 *   D-04  after the waiters' cancellation the refresh ownership is released: a later 401 refreshes again exactly once
 * Markers: qa_ph03_delta=checked backend=<winhttp|fixture>; QA-SUMMARY suite=ph03_delta ... */
#define main qa_ph03_core_main_unused
#include "qa_ph03_core.c"
#undef main

/* Collects DONE for every id in ids[] from one poll loop (wait_for in the core suite discards other requests' events). */
static void wait_all(bbf_api *a, const uint64_t *ids, int *st, int n, int timeout_ms) {
    double until = bbf_now() + timeout_ms / 1000.0;
    int i, j, left = n;
    for (i = 0; i < n; i++) st[i] = -9999;
    while (left > 0 && bbf_now() < until) {
        bbf_api_event ev[64];
        int k = bbf_api_poll(a, ev, 64);
        for (j = 0; j < k; j++)
            if (ev[j].kind == BBF_API_EV_DONE)
                for (i = 0; i < n; i++)
                    if (ids[i] == ev[j].request_id && st[i] == -9999) { st[i] = ev[j].response.status; left--; }
        if (left) ssleep(5);
    }
}
static bbf_api_request keyed(const char *key) {
    bbf_api_request q = RQ(BBF_API_POST, BBF_API_MODE_JSON, BBF_API_AUTH_BEARER, "/keyed-post");
    q.body = "{\"d\":1}"; q.body_len = 7; q.idempotency_key = key;
    return q;
}

int main(void) {
    bbf_api *api;
    uint64_t g = 0, id1 = 0, id2 = 0, ids[4];
    int s1, s2, i, ok;
    char acct[37];
    const char *backend;
    qa_begin("ph03_delta");
    bbf_platform_init(NULL);
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_IGN);
#endif
    backend = bbf_net_backend_available() ? "winhttp" : "fixture";
    if (!server_start()) { qa_fail("SRV", "loopback server"); return qa_end(); }
    snprintf(g_origin, sizeof g_origin, "http://127.0.0.1:%u", g_port);
    snprintf(g_storage, sizeof g_storage, "http://localhost:%u", g_port);
    api = mk(16);
    if (!api) { qa_fail("API", "bbf_api_new"); return qa_end(); }
    bbf_net_grant_acquire("qa delta: explicit action", &g);
    bbf_api_set_grant(api, g);

    /* D-01: cancelled waiter is not replayed */
    {
        bbf_api_request a = keyed("qa-delta-owner-1"), b = keyed("qa-delta-waiter-1");
        login(api);
        expire_access();
        g_refresh_calls = 0; g_refresh_reuse = 0; g_refresh_mode = 0; g_refresh_delay_ms = 1200; g_hits_post = 0;
        bbf_api_submit(api, &a, &id1, NULL);
        ssleep(150);
        bbf_api_submit(api, &b, &id2, NULL);
        ssleep(350);
        bbf_api_cancel(api, id2);
        { uint64_t w[2] = {id1, id2}; int st[2]; wait_all(api, w, st, 2, 15000); s1 = st[0]; s2 = st[1]; }
        ssleep(300);
        printf("qa_delta_d01 owner=%s waiter=%s refresh=%d reuse=%d post_hits=%d signed_in=%d\n", bbf_status_name(s1), bbf_status_name(s2),
               (int)g_refresh_calls, (int)g_refresh_reuse, (int)g_hits_post, bbf_api_account(api, acct));
        qa_expect("D-01", s1 == BBF_OK && s2 == BBF_CANCELLED && g_refresh_calls == 1 && g_refresh_reuse == 0 && g_hits_post == 3 &&
                  bbf_api_account(api, acct) == 1,
                  "cancelled waiter: BBF_CANCELLED, sent once and never replayed (POST hits %d = owner 2 + waiter 1), one refresh, session kept",
                  (int)g_hits_post);
    }
    /* D-02: cancelling the refresh owner */
    {
        bbf_api_request a = keyed("qa-delta-owner-2"), b = keyed("qa-delta-waiter-2");
        expire_access();
        g_refresh_calls = 0; g_refresh_reuse = 0; g_refresh_delay_ms = 1200; g_hits_post = 0;
        bbf_api_submit(api, &a, &id1, NULL);
        ssleep(400);                                                    /* owner is inside its refresh */
        bbf_api_cancel(api, id1);
        ssleep(200);
        bbf_api_submit(api, &b, &id2, NULL);                                 /* waits on the same refresh */
        { uint64_t w[2] = {id1, id2}; int st[2]; wait_all(api, w, st, 2, 15000); s1 = st[0]; s2 = st[1]; }
        ssleep(300);
        printf("qa_delta_d02 owner=%s waiter=%s refresh=%d reuse=%d post_hits=%d signed_in=%d\n", bbf_status_name(s1), bbf_status_name(s2),
               (int)g_refresh_calls, (int)g_refresh_reuse, (int)g_hits_post, bbf_api_account(api, acct));
        qa_expect("D-02", s1 != BBF_OK && s2 == BBF_OK && g_refresh_calls == 1 && g_refresh_reuse == 0 && g_hits_post == 3 &&
                  bbf_api_account(api, acct) == 1,
                  "cancelled owner: the refresh completes once (no reuse), the cancelled owner is not replayed, a waiter succeeds on the rotated token (owner %s, hits %d)",
                  bbf_status_name(s1), (int)g_hits_post);
    }
    /* D-03: four waiters cancelled together */
    {
        bbf_api_request a = keyed("qa-delta-owner-3"), w = keyed("qa-delta-waiter-3");
        expire_access();
        g_refresh_calls = 0; g_refresh_reuse = 0; g_refresh_delay_ms = 1200; g_hits_post = 0;
        bbf_api_submit(api, &a, &id1, NULL);
        ssleep(150);
        for (i = 0; i < 4; i++) bbf_api_submit(api, &w, &ids[i], NULL);
        ssleep(350);
        for (i = 0; i < 4; i++) bbf_api_cancel(api, ids[i]);
        { uint64_t w[5]; int st[5]; for (i = 0; i < 4; i++) w[i] = ids[i]; w[4] = id1; wait_all(api, w, st, 5, 15000);
          ok = 1; for (i = 0; i < 4; i++) if (st[i] != BBF_CANCELLED) ok = 0; s1 = st[4]; }
        ssleep(300);
        qa_expect("D-03", ok && s1 == BBF_OK && g_refresh_calls == 1 && g_refresh_reuse == 0 && g_hits_post == 6 && bbf_api_account(api, acct) == 1,
                  "4 cancelled waiters: all BBF_CANCELLED, one refresh, no reuse, owner OK, POST hits %d (owner 2 + 4), session kept", (int)g_hits_post);
    }
    /* D-04: ownership released: the next expiry refreshes exactly once more */
    {
        bbf_api_request a = keyed("qa-delta-after");
        expire_access();
        g_refresh_calls = 0; g_refresh_reuse = 0; g_refresh_delay_ms = 0;
        bbf_api_submit(api, &a, &id1, NULL);
        { int st[1]; wait_all(api, &id1, st, 1, 15000); s1 = st[0]; }
        qa_expect("D-04", s1 == BBF_OK && g_refresh_calls == 1 && g_refresh_reuse == 0, "after cancellations the refresh slot is free: next 401 -> one refresh, OK");
    }
    bbf_api_forget_session(api);
    bbf_api_free(api);
    bbf_net_revoke_all("qa delta end");
    printf("qa_ph03_delta=checked backend=%s\n", backend);
    return qa_end();
}
