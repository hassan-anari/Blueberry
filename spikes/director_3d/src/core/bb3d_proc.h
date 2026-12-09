/* Narrow process boundary for optional external engines (Forma / Jolteon / BoneDry CLIs).
 * argv-based (no shell, no command strings built from scene text), bounded by a timeout,
 * stdin/stdout/stderr redirected to files inside the job directory. */
#ifndef BB3D_PROC_H
#define BB3D_PROC_H
typedef struct { int started, exit_code, timed_out; double elapsed_ms; } bb3d_proc_result;
/* argv[0] is the executable path; argv is NULL-terminated. stdin_file/out_file/err_file may be NULL. */
int bb3d_proc_run(const char *const *argv, const char *cwd, const char *stdin_file, const char *out_file, const char *err_file,
                  int timeout_ms, bb3d_proc_result *r);
#endif
