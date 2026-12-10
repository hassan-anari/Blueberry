/* tiny test harness helpers (Director engine tests) */
#ifndef DIR_TESTLIB_H
#define DIR_TESTLIB_H
#include <stddef.h>
#include <stdio.h>
extern int t_pass, t_fail;
extern FILE *t_log;
void t_open_log(const char *path);
int t_case(const char *name, int ok, const char *fmt, ...);
char *t_read(const char *path, size_t *len);
int t_write(const char *path, const char *text);
double t_now_ms(void);
double t_cpu_ms(void);
double t_rss_mb(void);
int t_exists(const char *path);
double t_private_mb(void);   /* committed private bytes (Windows PrivateUsage; Linux VmData) */
void t_sleep_ms(int ms);
int t_png_dims(const char *path, int *w, int *h);
int t_summary(const char *suite);
/* PH05-M02 F1: on Windows replaces argv with the UTF-8 form of the wide command line (the narrow argv main() receives is
 * in the ANSI code page and loses Persian characters); no-op elsewhere. */
void t_utf8_args(int *argc, char ***argv);
/* recursive copy of a directory tree (UTF-8 paths; wide API on Windows). 0 = ok. */
int t_copy_tree(const char *src, const char *dst);
/* PH05-M02 R1: full path of the opengl32.dll mapped in this process right now (UTF-8), "" when none (or not Windows).
 * Returns 1 when mapped. Evidence of which OpenGL implementation a GPU run actually used. */
int t_gl_module(char *out, size_t cap);
#define DIR_TEST_PACK_VER "1.0.1"   /* source asset-pack revision (PH05-M02 F2: 1.0.0 -> 1.0.1, new identity) */
#endif
