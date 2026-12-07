/* Internal assertions (not public ABI). Owner: A-CORE.
 * Enabled when the build defines BBF_ASSERTS=1 (CMake option BB_ASSERTS; ON for Debug, and in the CI assert job — F-03).
 * A failed assertion logs file/line/expression and calls the installed handler (tests install one to observe it),
 * otherwise aborts. BBF_ASSERT_MAIN_THREAD() enforces the "main" thread rule of bbf_contract.h (R3 / TB-004). */
#ifndef BBF_ASSERT_H
#define BBF_ASSERT_H
#include "bbf/bbf_core.h"

typedef void (*bbf_assert_handler)(const char *file, int line, const char *expr);
/* returns the previous handler; NULL restores abort() */
bbf_assert_handler bbf__assert_set_handler(bbf_assert_handler h);
void bbf__assert_fail(const char *file, int line, const char *expr);
int bbf__asserts_enabled(void);      /* 1 when this core was compiled with BBF_ASSERTS */
int bbf__thread_is_main_checked(void);

#if defined(BBF_ASSERTS) && BBF_ASSERTS
#define BBF_ASSERT(e) ((e) ? (void)0 : bbf__assert_fail(__FILE__, __LINE__, #e))
#define BBF_ASSERT_MAIN_THREAD() BBF_ASSERT(bbf__thread_is_main_checked())
#else
#define BBF_ASSERT(e) ((void)0)
#define BBF_ASSERT_MAIN_THREAD() ((void)0)
#endif
#endif
