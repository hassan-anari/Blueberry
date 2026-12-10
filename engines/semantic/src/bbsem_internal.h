/* engines/semantic internal declarations (not part of the component interface). */
#ifndef BBSEM_INTERNAL_H
#define BBSEM_INTERNAL_H
#include "bbsem.h"
#include "bbsem_plat.h"
#include <stdarg.h>

void bbsem_seterr(bbsem_err *e, int code, const char *fmt, ...);
char *bbsem_strdup(const char *s);

struct bbsem_input {
    volatile int refs;
    char *transcript_id, *language, *direction, *transcript_sha256, *host_revision;
    char projection_sha256[65];
    int n;
    bbsem_word *w;
};

/* rules provider: importance scores + flags for n words (context aware: prices, repeats) */
void bbsem_rules_flags(const bbsem_input *in, uint32_t *flags);
void bbsem_rules_scores(const bbsem_input *in, const uint32_t *flags, double *score, double *conf);
/* phrase/sentence boundaries (rules; uses read-only timing, punctuation, segments) */
void bbsem_rules_breaks(const bbsem_input *in, const uint32_t *flags, const bbsem_options *o, bbsem_break *brk);

bbsem_wordpiece *bbsem_wp_load_buf(char *s, size_t len, bbsem_err *e);

/* model provider */
typedef struct bbsem_model bbsem_model;
int bbsem_model_open(const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e);
/* Foundation 1.5.0 services route (bbsem_model_svc.c); product builds refuse with BBSEM_E_UNAVAILABLE */
int bbsem_model_open_services(const bbsem_model_services_spec *spec, bbsem_cancel *cancel, bbsem_model **out, bbsem_err *e);
void bbsem_model_close(bbsem_model *m);
/* scores per word (first sub-word), -1 for words the model could not score; truncated[i]=1 if the word was cut */
int bbsem_model_score(bbsem_model *m, const char *const *words, int n, double *out, int *truncated,
                      bbsem_cancel *cancel, bbsem_err *e);
const bbsem_provenance *bbsem_model_provenance(const bbsem_model *m);
double bbsem_model_load_ms(const bbsem_model *m);

/* cancellation internals */
struct bbsem_cancel {
    volatile int flag;
    bbsem_mutex *mu;
    void (*hook)(void *);
    void *hook_user;
};
/* register a hook invoked (once) on cancel request; returns 1 if cancel was already requested */
int bbsem_cancel_set_hook(bbsem_cancel *c, void (*fn)(void *), void *user);
void bbsem_cancel_clear_hook(bbsem_cancel *c);

/* window planning, exposed for tests: plans windows of whole words with <= max_sub sub-words and >= ctx overlap */
typedef struct { int start, end, first_new; } bbsem_window;
int bbsem_plan_windows(const int *subword_counts, int n, int max_sub, int ctx, bbsem_window *w, int cap);
#endif
