#define _POSIX_C_SOURCE 200809L
/* SYNTHETIC test plugin (never shipped as an engine): deterministic output to test the host contract.
 * One segment per started second of audio, two words each, no confidence, no streaming, 20 ms per segment. */
#include "bb_asr_plugin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#define EXPORT __declspec(dllexport)
static void nap(void) { Sleep(20); }
#else
#include <time.h>
#define EXPORT __attribute__((visibility("default")))
static void nap(void) { struct timespec t = {0, 20000000}; nanosleep(&t, NULL); }
#endif
EXPORT uint32_t bbp_abi(void) { return BB_ASR_PLUGIN_ABI; }
EXPORT const char *bbp_engine_info(void) {
    return "{\"engine\":\"fake\",\"engine_version\":\"test 1\",\"runtime\":\"c\",\"abi\":1,\"license\":\"test\","
           "\"caps\":{\"full_file\":true,\"streaming\":false,\"segment_ts\":true,\"word_ts\":\"native\",\"confidence\":false,"
           "\"punctuation\":false,\"cancel\":true,\"progress\":true,\"beam\":false,\"threads\":false}}";
}
EXPORT void *bbp_model_load(const char *dir, const char *cfg, char *err, size_t el) {
    if (cfg && strstr(cfg, "\"fail\":true")) { snprintf(err, el, "fake refuses this model"); return NULL; }
    (void)dir; return malloc(16);
}
EXPORT const char *bbp_model_info(void *m) { (void)m; return "{\"model\":\"fake\"}"; }
EXPORT void bbp_model_free(void *m) { free(m); }
EXPORT int bbp_transcribe(void *m, const float *pcm, size_t n, const char *opts, const bbp_callbacks *cb, char *err, size_t el) {
    (void)m; (void)pcm; (void)opts; (void)err; (void)el;
    size_t secs = (n + 15999) / 16000;
    for (size_t i = 0; i < secs; i++) {
        if (cb->should_abort && cb->should_abort(cb->user)) return 1;
        nap();
        char js[512];
        snprintf(js, sizeof js, "{\"start\":%zu.0,\"end\":%zu.9,\"text\":\"سلام دنیا\",\"words\":[{\"w\":\"سلام\",\"s\":%zu.1,\"e\":%zu.4},{\"w\":\"دنیا\",\"s\":%zu.5,\"e\":%zu.9}]}", i, i, i, i, i, i);
        cb->on_segment(cb->user, js);
        if (cb->on_progress) cb->on_progress(cb->user, (double)(i + 1), (double)secs);
    }
    return 0;
}
