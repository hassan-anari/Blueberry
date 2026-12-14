/* PRV-R09 model preparation service — internal. Owner: PRV-R09. */
#ifndef BB_PREP_INTERNAL_H
#define BB_PREP_INTERNAL_H
#include "bb_prep.h"
#include <stddef.h>
#include <stdint.h>

typedef struct prep_embedded_file {
    const char *path;                   /* repository-relative, '/' separated */
    const unsigned char *data;
    size_t len;
    const char *sha256;
} prep_embedded_file;

extern const prep_embedded_file prep_embedded_sources[];
const char *prep_embedded_recipes(size_t *len);

/* child process with captured output (stdout+stderr merged, read line by line). env_add: NULL-terminated
 * "NAME=value" strings added to (or replacing in) the inherited environment; env_del: names removed.
 * Cancellation (*cancel != 0) terminates the whole process tree (Windows job object / POSIX process group) and returns
 * BBF_CANCELLED. on_line may be NULL. *exit_code is the child's exit status. */
typedef void (*prep_line_fn)(void *user, const char *line);
int prep_proc_run(const char *exe, const char *const *argv, const char *cwd, const char *const *env_add,
                  const char *const *env_del, volatile int *cancel, prep_line_fn on_line, void *user, int *exit_code,
                  bbf_error *err);

/* PRV-R09-D02 B/C (prep_os.c): preflight before any download. BBF_OK, or BBF_E_INCOMPATIBLE (Windows path limits) /
 * BBF_E_DEPENDENCY (Microsoft Visual C++ runtime) with an actionable message. */
struct cJSON;
int prep_os_path_preflight(const char *work_root, const struct cJSON *recipe, const struct cJSON *toolchain,
                           const struct cJSON *sources_obj, bbf_error *err);
int prep_os_system_preflight(const struct cJSON *toolchain, bbf_error *err);

#endif
