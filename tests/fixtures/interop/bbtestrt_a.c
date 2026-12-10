/* CR-002 I01 test-only runtime library A (never staged, never shipped). Owner: A-CORE. BBTESTRT_VALUE distinguishes the
 * "conflict" build: same file name, other bytes. */
#if defined(_WIN32)
#define RT_EXPORT __declspec(dllexport)
#else
#define RT_EXPORT __attribute__((visibility("default")))
#endif
#ifndef BBTESTRT_VALUE
#define BBTESTRT_VALUE 41
#endif
RT_EXPORT int bbtestrt_a_value(void);
RT_EXPORT int bbtestrt_a_value(void) { return BBTESTRT_VALUE; }
