/* PH03-CR-001: scope-stream recovery driver (SPEC §5.3-5.5; model: tools/contracts/refmodel.py RecoveringScopeClient,
 * scenarios after contracts/v1/fixtures/sse/recovery.json). A tiny in-test hub produces gap-free frames; the driver is
 * pure, so every race is deterministic. Owner: A-CORE. */
#include "bbf/bbf_api.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <string.h>

#define ST "scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
static char g_data[512], g_id[24];

static const char *frame(int64_t seq, const char *type, int mu) {
    snprintf(g_id, sizeof g_id, "%lld", (long long)seq);
    snprintf(g_data, sizeof g_data, "{\"schema_version\":1,\"stream\":\"" ST "\",\"seq\":%lld,\"type\":\"%s\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{}%s}",
             (long long)seq, type, mu ? ",\"must_understand\":true" : "");
    return g_data;
}
static int feed(bbf_api_recovery *r, int64_t seq, const char *type, int mu, uint32_t *bo) {
    const char *d = frame(seq, type, mu);
    return bbf_api_recovery_frame(r, g_id, type, d, strlen(d), bo);
}

static bbf_api_recovery *mk(int buf, int attempts) {
    bbf_api_recovery_config c;
    bbf_api_recovery *r = NULL;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = sizeof c; c.stream = ST; c.buffer_max_events = buf; c.attempts_max = attempts;
    c.reconnect_initial_ms = 100; c.reconnect_max_ms = 1000;
    CHECK_EQ_INT(bbf_api_recovery_new(&c, &r), BBF_OK);
    return r;
}

int main(void) {
    uint32_t bo = 0;
    /* 1. race: events committed between subscribe (W=3) and snapshot are buffered, applied in order after it */
    {
        bbf_api_recovery *r = mk(16, 5);
        const char *d;
        size_t n;
        int applied = 0;
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bo, 0);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 3), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(feed(r, 4, "sync.changed", 0, &bo), BBF_API_RECOVER_BUFFERED);
        CHECK_EQ_INT(feed(r, 5, "job.updated", 0, &bo), BBF_API_RECOVER_BUFFERED);
        CHECK_EQ_INT(bbf_api_recovery_mode(r), BBF_API_RMODE_RECOVERING);
        CHECK_EQ_INT(bbf_api_recovery_snapshot_done(r), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_last(r), 3);
        while (bbf_api_recovery_next_buffered(r, &d, &n, &bo) == BBF_API_RECOVER_APPLY) { CHECK(d && n > 0); applied++; }
        CHECK_EQ_INT(applied, 2);
        CHECK_EQ_INT(bbf_api_recovery_last(r), 5);
        CHECK_EQ_INT(bbf_api_recovery_mode(r), BBF_API_RMODE_LIVE);
        CHECK_EQ_INT(feed(r, 6, "job.updated", 0, &bo), BBF_API_RECOVER_APPLY);
        CHECK_EQ_INT(feed(r, 6, "job.updated", 0, &bo), BBF_API_RECOVER_NONE);         /* duplicate dropped */
        CHECK_EQ_INT(feed(r, 7, "plan.teleported", 0, &bo), BBF_API_RECOVER_NONE);     /* unknown: ignored, last advanced */
        CHECK_EQ_INT(bbf_api_recovery_last(r), 7);
        /* 2. disconnect -> replay with Last-Event-ID = last (no snapshot) */
        CHECK_EQ_INT(bbf_api_recovery_closed(r, 0, &bo), BBF_API_RECOVER_SUBSCRIBE_REPLAY);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 7), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_mode(r), BBF_API_RMODE_LIVE);
        /* 3. gap -> fresh recovery; the old position is never re-requested */
        CHECK_EQ_INT(feed(r, 9, "job.updated", 0, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 12), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(bbf_api_recovery_snapshot_done(r), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_next_buffered(r, &d, &n, &bo), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_last(r), 12);
        /* 4. stream.reset is applied (last advances past it) then a fresh recovery: no reset loop */
        CHECK_EQ_INT(feed(r, 13, "stream.reset", 0, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bbf_api_recovery_last(r), 13);
        /* 5. 409 snapshot_required on replay -> fresh */
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 13), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(bbf_api_recovery_snapshot_done(r), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_next_buffered(r, &d, &n, &bo), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_closed(r, 1, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        bbf_api_recovery_free(r);
    }
    /* 6. buffer overflow restarts with a new watermark; attempts are bounded, then degraded (no auto reconnect) */
    {
        bbf_api_recovery *r = mk(2, 3);
        uint32_t b1 = 0, b2 = 0, b3 = 0;
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &b1), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 0), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(feed(r, 1, "job.updated", 0, &bo), BBF_API_RECOVER_BUFFERED);
        CHECK_EQ_INT(feed(r, 2, "job.updated", 0, &bo), BBF_API_RECOVER_BUFFERED);
        CHECK_EQ_INT(feed(r, 3, "job.updated", 0, &b2), BBF_API_RECOVER_SUBSCRIBE_FRESH);   /* overflow, attempt 2 */
        CHECK(b2 == 100);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 3), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(bbf_api_recovery_closed(r, 0, &b3), BBF_API_RECOVER_SUBSCRIBE_FRESH); /* lost before snapshot: attempt 3 */
        CHECK(b3 == 200);
        CHECK_EQ_INT(bbf_api_recovery_closed(r, 0, &bo), BBF_API_RECOVER_DEGRADED);         /* attempt 4 > 3 */
        CHECK_EQ_INT(bbf_api_recovery_mode(r), BBF_API_RMODE_DEGRADED);
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_DEGRADED);
        CHECK_EQ_INT(bbf_api_recovery_restart(r), BBF_OK);                                   /* explicit user action */
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        bbf_api_recovery_free(r);
    }
    /* 7. must_understand unknown -> degraded, last advanced, never re-requested */
    {
        bbf_api_recovery *r = mk(8, 5);
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 0), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(bbf_api_recovery_snapshot_done(r), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_next_buffered(r, NULL, NULL, &bo), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(feed(r, 1, "job.updated", 0, &bo), BBF_API_RECOVER_APPLY);
        CHECK_EQ_INT(feed(r, 2, "brand.merged", 1, &bo), BBF_API_RECOVER_DEGRADED);
        CHECK_EQ_INT(bbf_api_recovery_last(r), 2);
        CHECK_EQ_INT(bbf_api_recovery_restart(r), BBF_OK);
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_SUBSCRIBE_REPLAY);   /* resumes AFTER seq 2 */
        bbf_api_recovery_free(r);
    }
    /* 8. a buffered frame that is malformed restarts recovery; brand streams are separate identities */
    {
        bbf_api_recovery *r = mk(8, 5);
        const char *bad = "{\"schema_version\":1}";
        CHECK_EQ_INT(bbf_api_recovery_connect(r, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        CHECK_EQ_INT(bbf_api_recovery_opened(r, 0), BBF_API_RECOVER_SNAPSHOT);
        CHECK_EQ_INT(bbf_api_recovery_frame(r, "1", "job.updated", bad, strlen(bad), &bo), BBF_API_RECOVER_BUFFERED);
        CHECK_EQ_INT(bbf_api_recovery_snapshot_done(r), BBF_API_RECOVER_NONE);
        CHECK_EQ_INT(bbf_api_recovery_next_buffered(r, NULL, NULL, &bo), BBF_API_RECOVER_SUBSCRIBE_FRESH);
        bbf_api_recovery_free(r);
    }
    {
        bbf_api_recovery_config c;
        bbf_api_recovery *r = NULL;
        memset(&c, 0, sizeof c);
        c.abi = 1; c.size = sizeof c; c.stream = "run:7e8f9a0b-1c2d-4e7f-9a8b-9c0d1e2f3a4b";
        CHECK_EQ_INT(bbf_api_recovery_new(&c, &r), BBF_E_ARG);          /* run streams recover via GET run */
        CHECK(r == NULL);
    }
    printf("recovery_driver=checked\n");
    return CHECK_DONE("test_api_recovery");
}
