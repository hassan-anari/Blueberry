/* PH03-E03 independent acceptance helpers (QA-owned). */
#ifndef QA_E03_COMMON_H
#define QA_E03_COMMON_H
#include "pkg_fixture.h"
#include <stdio.h>

/* own counters (independent of the author's harness). QA_KNOWN(id, correct): a reproduced defect is reported, not
 * counted as a failure; if the behaviour is already correct the run FAILS so the marker must be removed (strict). */
extern int qa_pass, qa_fail, qa_known, qa_unexpected_ok;
#define QA_CHECK(expr) do { if (expr) qa_pass++; else { qa_fail++; printf("QA-FAIL %s:%d %s\n", __FILE__, __LINE__, #expr); fflush(stdout); } } while (0)
/* VALIDATION COPY (PH03-A03): the ONLY change to the independent suites. Every known-defect marker is a strict
 * correct-behaviour assertion here: the expression the QA author wrote as "correct" must hold, else QA-FAIL.
 * Original definition (PR #41 @ f1b69b9) kept for reference:
 *   correct -> qa_unexpected_ok++ ("NOT reproduced"); !correct -> qa_known++ ("reproduced") */
#define QA_KNOWN(id, correct) do { if (correct) { qa_pass++; printf("QA-FIXED %s correct behaviour holds %s:%d\n", id, __FILE__, __LINE__); } \
    else { qa_fail++; printf("QA-FAIL %s still reproduced %s:%d\n", id, __FILE__, __LINE__); } fflush(stdout); } while (0)
int qa_done(const char *suite);

/* recursive snapshot of a tree: "<rel>|<size>|<mtime>|<sha256>\n" per file and "<rel>/|dir\n" per directory, sorted.
 * Owned string (free). Used to prove read-only behaviour (names, sizes, contents and modification times unchanged). */
char *qa_snapshot(const char *root);
int qa_sha(const char *path, char out[65]);
int qa_copy(const char *src, const char *dst);         /* atomic replace of dst with the bytes of src */
void qa_jfield(const char *json, const char *key, char *out, size_t cap);

/* child processes of the same test executable */
typedef struct qa_child { int ok; void *h; long pid; } qa_child;
extern const char *qa_self;
qa_child qa_spawn(const char *a1, const char *a2, const char *a3, const char *a4);
int qa_wait(qa_child *c, int timeout_ms);
/* child side: hold a file open with read/write sharing only (no delete/rename sharing) for ms, signalling ready */
int qa_hold_noshare(const char *path, const char *ready, int ms);
#endif
