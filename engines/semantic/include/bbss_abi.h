/* Component-private provider plugin ABI "bbss" (engines/semantic). NOT a public native-engine contract.
 *   ABI 1 (PR #8): bbss_abi_version, bbss_info, bbss_open(path, threads, err, errlen), bbss_run, bbss_close
 *   ABI 2 (PH06-J01): + bbss_interrupt / bbss_clear_interrupt (any thread)
 *   ABI 3 (PH06-J02): + bbss_open3(const bbss_open_args *, err, errlen). The host passes the model as the exact bytes
 *          whose SHA-256 it verified (no verify-then-reopen window, QA F10) and, for runtimes with a declared
 *          dependency closure, the handle of the runtime library it loaded and verified from the runtime bundle (no
 *          plugin-side discovery: no environment variables, PATH or search-order lookups). A plugin exporting
 *          bbss_open3 reports ABI 3; the host then never calls bbss_open.
 * bbss_run returns 0 ok, 1 bad arguments, 2 runtime error, 3 interrupted. */
#ifndef BBSS_ABI_H
#define BBSS_ABI_H
#include <stddef.h>
#include <stdint.h>
#define BBSS_ABI_CURRENT 3
typedef struct {
    int struct_size;            /* sizeof(bbss_open_args) */
    const void *model_bytes;    /* verified model bytes; host-owned, valid only during bbss_open3 */
    size_t model_len;
    const char *model_name;     /* informational (file name inside the verified model package) */
    int threads;                /* intra-op threads */
    void *runtime_module;       /* host-loaded, hash-verified runtime library (HMODULE / dlopen handle) or NULL */
    /* PH06-J-MODEL01 (additive; present when struct_size covers it): the runtime's entry point resolved by the
     * Foundation host from the verified, leased runtime package (bbf runtime_symbol). When set, the plugin uses it
     * instead of runtime_module (the module handle is not exposed by the Foundation services). */
    void *runtime_entry;        /* ONNX Runtime: OrtGetApiBase */
} bbss_open_args;
#define BBSS_OPEN_ARGS_V3_SIZE ((int)offsetof(bbss_open_args, runtime_entry))
typedef void *(*bbss_open3_fn)(const bbss_open_args *args, char *err, int errlen);
#endif
