/* Internal assertion support. Owner: A-CORE. */
#include "bbf_assert.h"
#include "bbf/bbf_platform.h"
#include "../platform/bbf_platform_internal.h"
#include <stdio.h>
#include <stdlib.h>

static bbf_assert_handler g_handler;

bbf_assert_handler bbf__assert_set_handler(bbf_assert_handler h) {
    bbf_assert_handler old = g_handler;
    g_handler = h;
    return old;
}

void bbf__assert_fail(const char *file, int line, const char *expr) {
    fprintf(stderr, "ASSERT %s:%d: %s\n", file, line, expr);
    fflush(stderr);
    if (g_handler) { g_handler(file, line, expr); return; }
    abort();
}

int bbf__asserts_enabled(void) {
#if defined(BBF_ASSERTS) && BBF_ASSERTS
    return 1;
#else
    return 0;
#endif
}

/* before bbf_platform_init nobody owns "main": treat as main so early single-threaded startup is allowed */
int bbf__thread_is_main_checked(void) { return bbf_platform_main_recorded() ? bbf_thread_is_main() : 1; }
