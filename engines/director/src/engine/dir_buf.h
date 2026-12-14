/* Growable UTF-8 text buffer + deterministic JSON emission helpers (PH05 Director engine, internal). */
#ifndef DIR_BUF_H
#define DIR_BUF_H
#include <stddef.h>

typedef struct { char *p; size_t n, cap; int failed; } dir_buf;

void dir_buf_init(dir_buf *b);
void dir_buf_free(dir_buf *b);
char *dir_buf_take(dir_buf *b);                 /* NUL-terminated, caller frees; NULL if any append failed */
void dir_buf_put(dir_buf *b, const char *s);
void dir_buf_putn(dir_buf *b, const char *s, size_t n);
void dir_buf_printf(dir_buf *b, const char *fmt, ...);
void dir_buf_jstr(dir_buf *b, const char *s);   /* JSON string literal with RFC 8259 escaping */
/* Shortest decimal that round-trips the double exactly (integral values without exponent/fraction when exact). */
void dir_buf_jnum(dir_buf *b, double v);
#endif
