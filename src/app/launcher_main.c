/* Blueberry launcher (PH02-CR-002 D-08). Owner: A-CORE. Links only bbf_core/bbf_platform (no UI, storage, package or
 * update code), so it stays tiny and is never replaced by an update.
 *
 *   blueberry-launcher [--app-root DIR] [--wait-pid PID] [--wait-child] [-- ARGS...]
 *
 * 1. --wait-pid: waits (bounded, 60 s) for the restarting process to exit, so the new version never runs beside it.
 * 2. bbf_activation_select: picks pending (trial, attempt counted durably first) or current (rolling back exhausted or
 *    broken trials, recovering previous when current is unusable).
 * 3. starts app_root/versions/<v>/BBF_ACTIVATION_ENTRY with "--bb-version <v>" (+ "--bb-trial") and ARGS, detached;
 *    --wait-child (tests, diagnostics) waits for it and returns its exit code.
 * Exit codes: 0 started, 2 usage, 3 no usable version / malformed record, 4 start failed, otherwise the child's code
 * with --wait-child. Default app root: the launcher's own directory. No network, no downloads, no verification
 * (versions were verified by D before they were made pending). */
#include "bbf/bbf_activation.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *root = NULL, *cargs[64];
    char ver[64], entry[1024];
    int i, n = 0, wait_child = 0, trial = 0, rc, code = 0;
    unsigned long wait_pid = 0;
    bbf_error e;
    memset(&e, 0, sizeof e);
    bbf_platform_init(NULL);
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--app-root") && i + 1 < argc) root = argv[++i];
        else if (!strcmp(argv[i], "--wait-pid") && i + 1 < argc) wait_pid = strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--wait-child")) wait_child = 1;
        else if (!strcmp(argv[i], "--")) { i++; break; }
        else { fprintf(stderr, "launcher: unknown argument %s\n", argv[i]); return 2; }
    }
    if (!root) root = bbf_exe_dir();
    if (wait_pid) {                                   /* F-29: proceed only on confirmed exit */
        int w = bbf_process_wait_exit((uint32_t)wait_pid, 60000);
        if (w != BBF_OK) {
            fprintf(stderr, "launcher: previous process %lu: %s (exit not confirmed; nothing started)\n", wait_pid,
                    w == BBF_E_TIMEOUT ? "still running after 60 s" : bbf_status_name(w));
            return 4;
        }
    }
    rc = bbf_activation_select(root, ver, sizeof ver, &trial, &e);
    if (rc != BBF_OK) { fprintf(stderr, "launcher: %s: %s\n", bbf_status_name(rc), e.message); return 3; }
    rc = bbf_activation_entry_path(root, ver, entry, sizeof entry, &e);
    if (rc != BBF_OK) { fprintf(stderr, "launcher: %s: %s\n", bbf_status_name(rc), e.message); return 3; }
    cargs[n++] = "--bb-version";
    cargs[n++] = ver;
    if (trial) cargs[n++] = "--bb-trial";
    for (; i < argc && n < 60; i++) cargs[n++] = argv[i];
    rc = bbf_process_spawn(entry, cargs, n, wait_child ? -1 : 0, &code, &e);
    if (rc != BBF_OK) {
        fprintf(stderr, "launcher: cannot start %s: %s\n", entry, e.message);
        if (trial) bbf_activation_fail(root, ver, "launcher could not start the trial", NULL);
        return 4;
    }
    return wait_child ? code : 0;
}
