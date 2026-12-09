/* Test double for the GPU backend boundary (01R-B final pass): a library that exports bb3d_gpu_get_backend but reports
 * an older API version and has no working entry points. Hosts must refuse it (API mismatch) without calling into it.
 * Built only for CI acceptance; never staged into the Lab folder. */
#include <stddef.h>
#include <stdint.h>
#if defined(_WIN32)
#define TEST_EXPORT __declspec(dllexport)
#else
#define TEST_EXPORT __attribute__((visibility("default")))
#endif
typedef struct { uint32_t api_version; const char *name; void *fn[7]; } fake_backend;
static const fake_backend FAKE = { 1u, "incompatible-test-backend-v1", { NULL, NULL, NULL, NULL, NULL, NULL, NULL } };
TEST_EXPORT const void *bb3d_gpu_get_backend(void) { return &FAKE; }
