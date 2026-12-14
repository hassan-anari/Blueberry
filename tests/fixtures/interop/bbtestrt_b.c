/* CR-002 I01 test-only runtime library B: imports A (closure), exports the declared interface symbol. Never shipped. */
#if defined(_WIN32)
#define RT_EXPORT __declspec(dllexport)
#define RT_IMPORT __declspec(dllimport)
#else
#define RT_EXPORT __attribute__((visibility("default")))
#define RT_IMPORT
#endif
RT_IMPORT int bbtestrt_a_value(void);
RT_EXPORT int bbtestrt_get(void);
RT_EXPORT int bbtestrt_get(void) { return bbtestrt_a_value() + 1; }
