#include "dir_buf.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void dir_buf_init(dir_buf *b) { memset(b, 0, sizeof *b); }
void dir_buf_free(dir_buf *b) { free(b->p); memset(b, 0, sizeof *b); }

static int grow(dir_buf *b, size_t add) {
    size_t need, nc; char *np;
    if (b->failed) return -1;
    need = b->n + add + 1;
    if (need <= b->cap) return 0;
    nc = b->cap ? b->cap : 256;
    while (nc < need) nc *= 2;
    np = (char *)realloc(b->p, nc);
    if (!np) { b->failed = 1; return -1; }
    b->p = np; b->cap = nc;
    return 0;
}
void dir_buf_putn(dir_buf *b, const char *s, size_t n) {
    if (grow(b, n)) return;
    memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
void dir_buf_put(dir_buf *b, const char *s) { dir_buf_putn(b, s, strlen(s)); }
void dir_buf_printf(dir_buf *b, const char *fmt, ...) {
    char tmp[512]; int k; va_list ap;
    va_start(ap, fmt); k = vsnprintf(tmp, sizeof tmp, fmt, ap); va_end(ap);
    if (k < 0) { b->failed = 1; return; }
    if ((size_t)k < sizeof tmp) { dir_buf_putn(b, tmp, (size_t)k); return; }
    if (grow(b, (size_t)k)) return;
    va_start(ap, fmt); vsnprintf(b->p + b->n, (size_t)k + 1, fmt, ap); va_end(ap);
    b->n += (size_t)k;
}
char *dir_buf_take(dir_buf *b) {
    char *r;
    if (b->failed) { dir_buf_free(b); return NULL; }
    if (!b->p && grow(b, 0)) return NULL;
    r = b->p; memset(b, 0, sizeof *b);
    return r;
}
void dir_buf_jstr(dir_buf *b, const char *s) {
    const unsigned char *u = (const unsigned char *)(s ? s : "");
    dir_buf_put(b, "\"");
    for (; *u; u++) {
        switch (*u) {
        case '"': dir_buf_put(b, "\\\""); break;
        case '\\': dir_buf_put(b, "\\\\"); break;
        case '\n': dir_buf_put(b, "\\n"); break;
        case '\r': dir_buf_put(b, "\\r"); break;
        case '\t': dir_buf_put(b, "\\t"); break;
        case '\b': dir_buf_put(b, "\\b"); break;
        case '\f': dir_buf_put(b, "\\f"); break;
        default:
            if (*u < 0x20) dir_buf_printf(b, "\\u%04x", (unsigned)*u);
            else dir_buf_putn(b, (const char *)u, 1);
        }
    }
    dir_buf_put(b, "\"");
}
void dir_buf_jnum(dir_buf *b, double v) {
    char tmp[40]; int prec;
    if (!(v == v) || v > 1e308 || v < -1e308) { dir_buf_put(b, "0"); b->failed = 1; return; }  /* never emit NaN/Inf */
    if (v == 0) { dir_buf_put(b, "0"); return; }                       /* -0 normalised */
    if (fabs(v) < 9007199254740992.0 && v == floor(v)) { dir_buf_printf(b, "%.0f", v); return; }
    for (prec = 1; prec <= 17; prec++) {
        snprintf(tmp, sizeof tmp, "%.*g", prec, v);
        if (strtod(tmp, NULL) == v) break;
    }
    dir_buf_put(b, tmp);
}
