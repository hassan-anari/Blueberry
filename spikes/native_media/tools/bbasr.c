/* bbasr — local Persian ASR spike over whisper.cpp's C API (G09, SUB-001..007).
 *
 *   bbasr transcribe MODEL WAV OUT.tsv [--lang fa] [--threads N] [--beam N] [--dtw tiny|base|small|medium|turbo|large-v3]
 *   bbasr bench MODEL MANIFEST.tsv OUT.tsv [--threads N] [--beam N] [--label NAME] [--dtw PRESET]
 *       MANIFEST: id<TAB>wav_path<TAB>reference text<TAB>category
 *       prints per-utterance and aggregate WER/CER (bb_text_norm), RTF, peak RSS.
 *   bbasr norm "text"          (prints the normalised form; documents the scoring)
 *
 * WAV input must be 16 kHz mono PCM16 (bbmedia extract-audio produces it).
 * Only C is used here; whisper.cpp's C++ stays behind its C header (BB-CORE-002).
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "whisper.h"
#include "../src/asr/bb_text_norm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

static double now_s(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
static double peak_rss_mb(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc; if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return pmc.PeakWorkingSetSize / 1048576.0; return -1;
#else
    struct rusage u; getrusage(RUSAGE_SELF, &u); return u.ru_maxrss / 1024.0;
#endif
}

static float *read_wav16k(const char *path, int *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char h[12]; if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return NULL; }
    int rate = 0, ch = 0, bits = 0; float *out = NULL; *n = 0;
    for (;;) {
        unsigned char c[8]; if (fread(c, 1, 8, f) != 8) break;
        unsigned sz = c[4] | c[5] << 8 | c[6] << 16 | (unsigned)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            unsigned char fm[40]; size_t k = sz < 40 ? sz : 40; if (fread(fm, 1, k, f) != k) break; if (sz > k) fseek(f, (long)(sz - k), SEEK_CUR);
            ch = fm[2] | fm[3] << 8; rate = fm[4] | fm[5] << 8 | fm[6] << 16 | fm[7] << 24; bits = fm[14] | fm[15] << 8;
        } else if (!memcmp(c, "data", 4)) {
            if (rate != 16000 || bits != 16 || ch < 1) break;
            int frames = (int)(sz / (2u * (unsigned)ch));
            int16_t *raw = malloc(sz); out = malloc(sizeof(float) * (size_t)frames);
            if (!raw || !out || fread(raw, 1, sz, f) != sz) { free(raw); free(out); out = NULL; break; }
            for (int i = 0; i < frames; i++) { int acc = 0; for (int k = 0; k < ch; k++) acc += raw[i * ch + k]; out[i] = (float)acc / (32768.0f * ch); }
            free(raw); *n = frames; break;
        } else fseek(f, (long)(sz + (sz & 1)), SEEK_CUR);
    }
    fclose(f);
    return out;
}

typedef struct opts { const char *lang; int threads, beam; enum whisper_alignment_heads_preset dtw; const char *label; } opts;

static enum whisper_alignment_heads_preset dtw_preset(const char *s) {
    if (!s) return WHISPER_AHEADS_NONE;
    if (!strcmp(s, "tiny")) return WHISPER_AHEADS_TINY;
    if (!strcmp(s, "base")) return WHISPER_AHEADS_BASE;
    if (!strcmp(s, "small")) return WHISPER_AHEADS_SMALL;
    if (!strcmp(s, "medium")) return WHISPER_AHEADS_MEDIUM;
    if (!strcmp(s, "large-v3")) return WHISPER_AHEADS_LARGE_V3;
    if (!strcmp(s, "turbo")) return WHISPER_AHEADS_LARGE_V3_TURBO;
    return WHISPER_AHEADS_NONE;
}

static struct whisper_context *load(const char *model, const opts *o) {
    struct whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = true;   /* only effective when built with a GPU backend; CPU builds ignore it */
    if (o->dtw != WHISPER_AHEADS_NONE) { cp.dtw_token_timestamps = true; cp.dtw_aheads_preset = o->dtw; }
    return whisper_init_from_file_with_params(model, cp);
}

typedef struct word { char text[128]; int64_t t0, t1; float p; } word;

/* Runs one file; collects words: a token beginning with a space (or a segment start) opens a word.
 * Token bytes are concatenated, so multi-token UTF-8 Persian letters reassemble correctly. */
static int run(struct whisper_context *ctx, const opts *o, const float *pcm, int n, char *text, size_t cap, word *words, int maxw, int *nw) {
    struct whisper_full_params p = whisper_full_default_params(o->beam > 1 ? WHISPER_SAMPLING_BEAM_SEARCH : WHISPER_SAMPLING_GREEDY);
    p.language = o->lang; p.translate = false; p.n_threads = o->threads; p.print_progress = false; p.print_realtime = false;
    p.print_timestamps = false; p.print_special = false; p.token_timestamps = true; p.no_context = true;
    if (o->beam > 1) p.beam_search.beam_size = o->beam;
    if (whisper_full(ctx, p, pcm, n) != 0) return -1;
    size_t to = 0; text[0] = 0; *nw = 0;
    int ns = whisper_full_n_segments(ctx);
    int eot = whisper_token_eot(ctx);
    for (int s = 0; s < ns; s++) {
        const char *seg = whisper_full_get_segment_text(ctx, s);
        int k = snprintf(text + to, cap - to, "%s", seg); if (k > 0 && (size_t)k < cap - to) to += (size_t)k;
        int nt = whisper_full_n_tokens(ctx, s);
        word *cur = NULL;
        for (int t = 0; t < nt; t++) {
            whisper_token_data d = whisper_full_get_token_data(ctx, s, t);
            if (d.id >= eot) continue;   /* special and timestamp tokens */
            const char *tt = whisper_full_get_token_text(ctx, s, t);
            if (!tt || !*tt) continue;
            int starts = (tt[0] == ' ') || !cur;
            if (starts && *nw < maxw) {
                cur = &words[(*nw)++]; memset(cur, 0, sizeof *cur);
                cur->t0 = (o->dtw != WHISPER_AHEADS_NONE && d.t_dtw >= 0) ? d.t_dtw * 10 : d.t0 * 10; cur->p = 1;
                tt += tt[0] == ' ';
            }
            if (!cur) continue;
            size_t l = strlen(cur->text); snprintf(cur->text + l, sizeof cur->text - l, "%s", tt);
            cur->t1 = d.t1 * 10; if (d.p < cur->p) cur->p = d.p;
        }
    }
    return 0;
}

static int cmd_transcribe(int argc, char **argv, opts *o) {
    int n; float *pcm = read_wav16k(argv[3], &n);
    if (!pcm) { fprintf(stderr, "need 16 kHz PCM16 WAV: %s\n", argv[3]); return 1; }
    double t0 = now_s();
    struct whisper_context *ctx = load(argv[2], o);
    if (!ctx) { fprintf(stderr, "model load failed\n"); return 1; }
    double tl = now_s() - t0;
    static char text[65536]; static word w[8192]; int nw;
    double t1 = now_s();
    if (run(ctx, o, pcm, n, text, sizeof text, w, 8192, &nw)) { fprintf(stderr, "whisper_full failed\n"); return 1; }
    double tr = now_s() - t1;
    FILE *f = fopen(argv[4], "wb");
    for (int i = 0; f && i < nw; i++) fprintf(f, "%lld\t%lld\t%.3f\t%s\n", (long long)w[i].t0, (long long)w[i].t1, w[i].p, w[i].text);
    if (f) fclose(f);
    double audio = n / 16000.0;
    printf("{\"audio_s\":%.2f,\"load_s\":%.2f,\"infer_s\":%.2f,\"rtf\":%.3f,\"words\":%d,\"peak_rss_mb\":%.1f,\"lang\":\"%s\",\"system\":\"%s\"}\n",
           audio, tl, tr, tr / audio, nw, peak_rss_mb(), whisper_lang_str(whisper_full_lang_id(ctx)), whisper_print_system_info());
    printf("%s\n", text);
    whisper_free(ctx); free(pcm);
    (void)argc;
    return 0;
}

static int cmd_bench(char **argv, opts *o) {
    FILE *m = fopen(argv[3], "rb");
    if (!m) { fprintf(stderr, "manifest?\n"); return 1; }
    FILE *out = fopen(argv[4], "ab");
    double t0 = now_s();
    struct whisper_context *ctx = load(argv[2], o);
    if (!ctx) { fprintf(stderr, "model load failed\n"); return 1; }
    double load_s = now_s() - t0;
    static char line[16384], text[65536], rn[32768], hn[32768]; static word w[8192];
    long we = 0, wr = 0, ce = 0, cr = 0; double audio = 0, infer = 0; int files = 0;
    /* per category aggregates */
    char cats[16][32]; long cwe[16] = { 0 }, cwr[16] = { 0 }, cce[16] = { 0 }, ccr[16] = { 0 }; int ncat = 0;
    while (fgets(line, sizeof line, m)) {
        line[strcspn(line, "\r\n")] = 0;
        char *id = line, *wav = strchr(id, '\t'); if (!wav) continue; *wav++ = 0;
        char *ref = strchr(wav, '\t'); if (!ref) continue; *ref++ = 0;
        char *cat = strchr(ref, '\t'); if (cat) *cat++ = 0; else cat = "all";
        int n; float *pcm = read_wav16k(wav, &n);
        if (!pcm) { fprintf(stderr, "skip %s (wav)\n", id); continue; }
        int nw; double a = now_s();
        int r = run(ctx, o, pcm, n, text, sizeof text, w, 8192, &nw);
        double dt = now_s() - a; free(pcm);
        if (r) continue;
        bb_norm_fa(ref, rn, sizeof rn); bb_norm_fa(text, hn, sizeof hn);
        int e1, n1, e2, n2; bb_wer(rn, hn, &e1, &n1); bb_cer(rn, hn, &e2, &n2);
        we += e1; wr += n1; ce += e2; cr += n2; audio += n / 16000.0; infer += dt; files++;
        int ci = -1; for (int k = 0; k < ncat; k++) if (!strcmp(cats[k], cat)) ci = k;
        if (ci < 0 && ncat < 16) { ci = ncat++; snprintf(cats[ci], 32, "%s", cat); }
        if (ci >= 0) { cwe[ci] += e1; cwr[ci] += n1; cce[ci] += e2; ccr[ci] += n2; }
        if (out) fprintf(out, "%s\t%s\t%s\t%.4f\t%.4f\t%.3f\t%.3f\t%s\t%s\n", o->label, id, cat, n1 ? (double)e1 / n1 : 0, n2 ? (double)e2 / n2 : 0, n / 16000.0, dt, rn, hn);
        printf("UTT %s %s %s wer=%.3f cer=%.3f rtf=%.3f\n", o->label, id, cat, n1 ? (double)e1 / n1 : 0, n2 ? (double)e2 / n2 : 0, dt / (n / 16000.0));
        fflush(stdout);
    }
    fclose(m); if (out) fclose(out);
    printf("BENCH {\"label\":\"%s\",\"files\":%d,\"audio_s\":%.1f,\"infer_s\":%.1f,\"rtf\":%.3f,\"load_s\":%.2f,\"wer\":%.4f,\"cer\":%.4f,\"ref_words\":%ld,\"peak_rss_mb\":%.1f,\"threads\":%d,\"beam\":%d,\"categories\":{",
           o->label, files, audio, infer, audio > 0 ? infer / audio : 0, load_s, wr ? (double)we / wr : 0, cr ? (double)ce / cr : 0, wr, peak_rss_mb(), o->threads, o->beam);
    for (int k = 0; k < ncat; k++) printf("%s\"%s\":{\"wer\":%.4f,\"cer\":%.4f,\"ref_words\":%ld}", k ? "," : "", cats[k], cwr[k] ? (double)cwe[k] / cwr[k] : 0, ccr[k] ? (double)cce[k] / ccr[k] : 0, cwr[k]);
    printf("},\"system\":\"%s\"}\n", whisper_print_system_info());
    whisper_free(ctx);
    return 0;
}

static void quiet_log(enum ggml_log_level level, const char *text, void *user) { (void)level; (void)text; (void)user; }

int main(int argc, char **argv) {
    if (argc >= 3 && !strcmp(argv[1], "norm")) { static char o[65536]; bb_norm_fa(argv[2], o, sizeof o); puts(o); return 0; }
    if (argc < 5) {
        fprintf(stderr, "usage: bbasr transcribe MODEL WAV OUT.tsv [opts] | bbasr bench MODEL MANIFEST OUT.tsv [opts] | bbasr norm TEXT\n"
                        "opts: --lang fa --threads N --beam N --dtw tiny|base|small|medium|turbo|large-v3 --label NAME\n");
        return 2;
    }
    opts o = { "fa", 4, 1, WHISPER_AHEADS_NONE, "model" };
    for (int i = 5; i < argc; i++) {
        if (!strcmp(argv[i], "--lang") && i + 1 < argc) o.lang = argv[++i];
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) o.threads = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--beam") && i + 1 < argc) o.beam = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dtw") && i + 1 < argc) o.dtw = dtw_preset(argv[++i]);
        else if (!strcmp(argv[i], "--label") && i + 1 < argc) o.label = argv[++i];
    }
    if (!getenv("BB_VERBOSE")) whisper_log_set(quiet_log, NULL);
    if (!strcmp(argv[1], "transcribe")) return cmd_transcribe(argc, argv, &o);
    if (!strcmp(argv[1], "bench")) return cmd_bench(argv, &o);
    return 2;
}
