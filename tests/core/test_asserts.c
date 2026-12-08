/* Core test (F-03): reports whether assertions are compiled in and, when they are, proves the main-thread affinity
 * assertion fires. The CI assert job greps "asserts=on". Owner: A-CORE. */
#include "bbf/bbf_platform.h"
#include "../../src/core/bbf_assert.h"
#include "../contract/bbf_check.h"

static int g_fired;
static void on_assert(const char *file, int line, const char *expr) { (void)file; (void)line; (void)expr; g_fired++; }

static void worker(void *arg) {
    (void)arg;
    BBF_ASSERT_MAIN_THREAD();   /* must fire: this is not the main thread */
}

int main(void) {
    bbf_error e;
    printf("asserts=%s\n", bbf__asserts_enabled() ? "on" : "off");
    CHECK(bbf_platform_init(&e) == BBF_OK);
    bbf__assert_set_handler(on_assert);
    BBF_ASSERT_MAIN_THREAD();   /* main thread: must not fire */
    CHECK(g_fired == 0);
    if (bbf__asserts_enabled()) {
        BBF_ASSERT(1 == 2);
        CHECK(g_fired == 1);
        {
            bbf_thread *t = bbf_thread_start(worker, NULL);
            if (t) { CHECK(bbf_thread_join(t) == BBF_OK); CHECK(g_fired == 2); }
            else printf("NOT RUN: off-thread affinity case (threads not available in this build)\n");
        }
    } else {
        BBF_ASSERT(1 == 2);
        CHECK(g_fired == 0);    /* release without asserts: compiled out */
    }
    bbf__assert_set_handler(NULL);
    return CHECK_DONE("test_asserts");
}
