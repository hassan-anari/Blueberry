/* C-STORAGE test utilities (tests/storage only). Roots are real directories under the test's working directory whose
 * names contain Persian text and spaces, so every test exercises Unicode + space paths on the host it runs on. */
#ifndef STG_TEST_UTIL_H
#define STG_TEST_UTIL_H
#include "bb_stg_internal.h"


typedef struct stg_env {
    char root[BB_STG_PATH_MAX], user[BB_STG_PATH_MAX], backups[BB_STG_PATH_MAX], temp[BB_STG_PATH_MAX];
    bbf_store_config cfg;
} stg_env;

void stg_env_init(stg_env *e, const char *name);          /* fresh root (removed first) */
void stg_env_reuse(stg_env *e, const char *root);          /* child processes: same root */
void stg_rmtree(const char *path);
/* creates <root>/packages/packages.db (bbf_pkgreg_open) and binds storage to it (bbf_pkgreg_bind_storage), replacing any
 * earlier binding of this process (test hook); returns BBF_OK. out (may be NULL) receives the packages root. */
int stg_bind_registry(const stg_env *e, char *out, size_t cap);
/* runs "<self> <mode> <root>" with BBF_CRASH_AT=<crash> (NULL = unset); returns the child's exit code */
int stg_child(const char *self, const char *mode, const char *root, const char *crash);
int stg_write_text(const char *path, const char *text);
long long stg_sql_int(bbf_store *s, const char *sql);       /* first column of first row, -1 on error */
char *stg_sql_text(bbf_store *s, const char *sql);          /* owned (bbf_free) */
int stg_sql_exec(bbf_store *s, const char *sql);            /* raw SQLite rc */
void stg_scope(bbf_store *s, const char *brand, bbf_scope *out);
int stg_contains(const char *hay, const char *needle);
double stg_now(void);
/* argv[i] as UTF-8. On Windows a narrow main() receives argv in the ANSI code page, which cannot represent the Persian
 * test roots (F-20: children read a mangled root and exited 2); this re-reads the command line as UTF-16
 * (GetCommandLineW + CommandLineToArgvW) and converts to UTF-8. Elsewhere argv is already UTF-8. Static storage. */
const char *stg_arg(int argc, char **argv, int i);
/* asynchronous child "<self> <mode> <root>" (UTF-16 command line on Windows); handle, or -1 */
intptr_t stg_spawn(const char *self, const char *mode, const char *root);
unsigned long stg_child_pid(intptr_t child);   /* OS process id of a stg_spawn child */
void stg_kill(intptr_t child);                 /* hard termination (TerminateProcess / SIGKILL), waits for exit */
int stg_wait(intptr_t child);                  /* exit code */
int stg_wait_file(const char *path, int ms);   /* 1 when path exists within ms */
void stg_sleep_ms(int ms);
/* SQLite VFS "bbfault_util" (select with bb_stg_test_set_vfs): writes report SQLITE_FULL while armed */
void stg_fault_vfs_register(void);
void stg_fault_vfs_full(int on);
#endif
