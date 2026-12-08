/* E-QA two-process storage exclusion (contract v1.1.0 r3, F-18.3, bbf_storage_ext.h): bbf_store_restore and
 * bbf_store_downgrade return BBF_E_BUSY and change nothing while ANOTHER PROCESS holds a bbf_store handle on the
 * workspace; the OS releases a crashed holder's lock; in-process handles also exclude; after release restore succeeds
 * and restores the backup's content.
 * Built against the implementation only when the storage sources define bbf_store_restore (QA_HAVE_STORAGE_EXT, set by
 * CMake). Until then every check is BLOCKED "pending implementation acceptance" — never PASS. Not strict: C's
 * milestone, not a Core gate. */
#include "qa.h"
#include "bbf/bbf_platform.h"
#if !(BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1)
#include "bbf/bbf_storage_ext.h"
#endif

#if !defined(QA_HAVE_STORAGE_EXT) || (BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1)
int main(void) {
    qa_begin("storage_mp");
    qa_blocked("MP-01..MP-07", "pending implementation acceptance: no bbf_store_restore/bbf_store_downgrade implementation in this tree "
               "(bbf_storage_ext.h, C-STORAGE); two-process exclusion not executed");
    return qa_end();
}
#else
#include "bbf/bbf_storage.h"
#if defined(_WIN32)
#include <process.h>
typedef intptr_t qa_proc;
static qa_proc qa_start(const char *self, const char *a1, const char *a2, const char *a3, const char *a4) {
    return _spawnl(_P_NOWAIT, self, self, a1, a2, a3, a4, (const char *)NULL);
}
static void qa_kill(qa_proc p) { TerminateProcess((HANDLE)p, 9); WaitForSingleObject((HANDLE)p, 10000); CloseHandle((HANDLE)p); }
static int qa_wait(qa_proc p) { DWORD c = 1; WaitForSingleObject((HANDLE)p, 30000); GetExitCodeProcess((HANDLE)p, &c); CloseHandle((HANDLE)p); return (int)c; }
#else
#include <signal.h>
#include <sys/wait.h>
typedef pid_t qa_proc;
static qa_proc qa_start(const char *self, const char *a1, const char *a2, const char *a3, const char *a4) {
    pid_t p = fork();
    if (p == 0) { execl(self, self, a1, a2, a3, a4, (char *)NULL); _exit(127); }
    return p;
}
static void qa_kill(qa_proc p) { kill(p, SIGKILL); waitpid(p, NULL, 0); }
static int qa_wait(qa_proc p) { int st = 0; waitpid(p, &st, 0); return WIFEXITED(st) ? WEXITSTATUS(st) : 128; }
#endif

static bbf_store_config mkcfg(const char *root, char *b, char *t) {
    bbf_store_config c; memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c;
    c.user_root = root; c.backups_root = b; c.temp_root = t; return c;
}
static int wait_file(const char *p, int ms) { while (ms > 0) { if (qa_file_exists(p)) return 1; qa_sleep_ms(20); ms -= 20; } return 0; }

/* child: hold <root> <ws> <ready-file> ; holds an open handle until it is killed or <ready-file>.release appears */
static int child_hold(const char *root, const char *ws, const char *ready) {
    bbf_error e; char bk[600], tmp[600], rel[720]; bbf_store_config cfg; bbf_store *s;
    bbf_platform_init(&e);
    snprintf(bk, sizeof bk, "%s/backups", root); snprintf(tmp, sizeof tmp, "%s/temp", root);
    cfg = mkcfg(root, bk, tmp);
    s = bbf_store_open(&cfg, ws, &e);
    if (!s) return 2;
    qa_write(ready, "1", 1);
    snprintf(rel, sizeof rel, "%s.release", ready);
    wait_file(rel, 60000);
    bbf_store_close(s);
    return 0;
}

int main(int argc, char **argv) {
    bbf_error e; char root[512], bk[600], tmp[600], ws[37], br[37], cid[37], backup[700], ready[700], rel[720];
    bbf_store_config cfg; bbf_store *s; bbf_scope sc; int64_t rev = 0, rev2 = 0; int st; char *j; qa_proc p;
    if (argc == 5 && strcmp(argv[1], "hold") == 0) return child_hold(argv[2], argv[3], argv[4]);
    qa_begin("storage_mp");
    bbf_platform_init(&e);
    if (qa_tmpdir(root, sizeof root, "storemp") != 0) { qa_fail("MP-00", "temp dir"); return qa_end(); }
    snprintf(bk, sizeof bk, "%s/backups", root); snprintf(tmp, sizeof tmp, "%s/temp", root); qa_mkdir(bk); qa_mkdir(tmp);
    cfg = mkcfg(root, bk, tmp);
    st = bbf_store_create_workspace(&cfg, "mp", ws, &e);
    s = st == BBF_OK ? bbf_store_open(&cfg, ws, &e) : NULL;
    if (!s) { qa_gate("MP-00", st == BBF_OK ? e.code : st, "workspace create/open", "MP-01..MP-07"); return qa_end(); }
    bbf_brand_create(s, "B", "en", br, &e); bbf_scope_for(s, br, &sc, &e);
    bbf_content_create(s, &sc, "before-backup", cid, &rev, &e);
    snprintf(backup, sizeof backup, "%s/mp-backup.db", bk);
    st = bbf_store_backup(s, backup, &e);
    if (st != BBF_OK) { qa_gate("MP-00", st, "bbf_store_backup", "MP-01..MP-07"); bbf_store_close(s); return qa_end(); }
    bbf_content_update(s, &sc, cid, rev, "{\"title\":\"after-backup\"}", &rev2, &e);
    /* MP-05 first: an in-process handle excludes restore */
    st = bbf_store_restore(&cfg, ws, backup, &e);
    if (st == BBF_E_NOT_IMPLEMENTED) { qa_blocked("MP-01..MP-07", "pending implementation acceptance: bbf_store_restore returns NOT_IMPLEMENTED"); bbf_store_close(s); return qa_end(); }
    qa_expect("MP-05", st == BBF_E_BUSY, "restore while this process holds a handle -> BBF_E_BUSY (%s)", bbf_status_name(st));
    bbf_store_close(s);

    /* MP-01/02: another process holds the workspace */
    snprintf(ready, sizeof ready, "%s/hold.ready", tmp); snprintf(rel, sizeof rel, "%s.release", ready);
    p = qa_start(argv[0], "hold", root, ws, ready);
    if (!wait_file(ready, 20000)) { qa_fail("MP-01", "holder process did not open the workspace"); qa_kill(p); return qa_end(); }
    st = bbf_store_restore(&cfg, ws, backup, &e);
    qa_expect("MP-01", st == BBF_E_BUSY, "restore while ANOTHER process holds a handle -> BBF_E_BUSY, no wait (%s)", bbf_status_name(st));
    {
        char *plan = bbf_store_rollback_plan_json(&cfg, ws, 0, &e);
        st = bbf_store_downgrade(&cfg, ws, 0, &e);
        if (st == BBF_E_BUSY) qa_pass("MP-02", "downgrade while another process holds a handle -> BBF_E_BUSY");
        else if (st == BBF_E_UNSUPPORTED) qa_blocked("MP-02", "downgrade answered UNSUPPORTED before the lock (plan %s); exclusion not exercised", plan ? plan : "null");
        else qa_fail("MP-02", "downgrade while another process holds a handle -> %s (expected BBF_E_BUSY)", bbf_status_name(st));
        bbf_free(plan);
    }
    qa_write(rel, "1", 1);
    qa_expect("MP-03", qa_wait(p) == 0, "holder closed normally");
    s = bbf_store_open(&cfg, ws, &e);
    j = s ? bbf_content_get_json(s, &sc, cid, &e) : NULL;
    qa_expect("MP-04", j && strstr(j, "after-backup") != NULL, "refused restore/downgrade changed nothing");
    bbf_free(j); bbf_store_close(s);

    /* MP-06: a crashed holder's lock is released by the OS */
    remove(ready); remove(rel);
    p = qa_start(argv[0], "hold", root, ws, ready);
    if (!wait_file(ready, 20000)) { qa_fail("MP-06", "holder process did not open the workspace"); qa_kill(p); return qa_end(); }
    qa_kill(p);
    st = bbf_store_restore(&cfg, ws, backup, &e);
    qa_expect("MP-06", st == BBF_OK, "restore after the holder was killed (OS released its lock) -> %s", bbf_status_name(st));
    s = bbf_store_open(&cfg, ws, &e);
    j = s ? bbf_content_get_json(s, &sc, cid, &e) : NULL;
    qa_expect("MP-07", j && strstr(j, "before-backup") != NULL && strstr(j, "after-backup") == NULL, "restored content is the backup's");
    bbf_free(j); bbf_store_close(s);
    return qa_end();
}
#endif
