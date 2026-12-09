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
#endif
