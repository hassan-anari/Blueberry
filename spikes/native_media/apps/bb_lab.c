/* Blueberry Lab — Phase 01A feasibility prototype (NOT the product shell).
 *
 * One window, four pages that exercise what G07/G08 need to see in a real CUI app:
 *   Text       Persian/English static text, single-line and multi-line editing (BB-CUI-001 patch)
 *   Workspace  kanban, month calendar, charts (CUI components with Persian content)
 *   Agent      docking panels with an AI-chat transcript and composer
 *   Subtitles  video surface (FFmpeg preview pipeline -> CUI texture), waveform, interactive
 *              timeline (cues + words), transcript editing, style controls, safe area, export
 * Global: EN/FA (LTR/RTL) switch, light/dark theme. DPI follows Windows per-monitor scale.
 *
 *   bb_lab                       interactive
 *   bb_lab --shots OUT_DIR       headless software-rendered PNGs: page x lang x theme x {100,150,200}%
 *   bb_lab --bench SECONDS OUT   interactive window: startup, idle CPU/RAM, frame times -> JSON
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>
#include <cui/cui_icons.h>
#include "../src/ui/bb_design.h"
#include "../src/media/bb_media.h"
#include "../src/subs/bb_subs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------ platform bits */

static double now_s(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
static double cpu_s(void) {
#ifdef _WIN32
    FILETIME c, e, k, u; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    ULARGE_INTEGER a, b; a.LowPart = k.dwLowDateTime; a.HighPart = k.dwHighDateTime; b.LowPart = u.dwLowDateTime; b.HighPart = u.dwHighDateTime;
    return (double)(a.QuadPart + b.QuadPart) / 1e7;
#else
    struct rusage r; getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
#endif
}
static double rss_mb(bool peak) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS p; if (!GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p)) return -1;
    return (peak ? p.PeakWorkingSetSize : p.WorkingSetSize) / 1048576.0;
#else
    (void)peak; struct rusage r; getrusage(RUSAGE_SELF, &r); return r.ru_maxrss / 1024.0;
#endif
}
static double process_age_s(void) {   /* time since the OS created the process (startup measurement) */
#ifdef _WIN32
    FILETIME c, e, k, u, n; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u); GetSystemTimeAsFileTime(&n);
    ULARGE_INTEGER a, b; a.LowPart = c.dwLowDateTime; a.HighPart = c.dwHighDateTime; b.LowPart = n.dwLowDateTime; b.HighPart = n.dwHighDateTime;
    return (double)(b.QuadPart - a.QuadPart) / 1e7;
#else
    return -1;
#endif
}
static void exe_dir(char *out, size_t cap, const char *argv0) {
#ifdef _WIN32
    wchar_t w[MAX_PATH]; GetModuleFileNameW(NULL, w, MAX_PATH);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
#else
    snprintf(out, cap, "%s", argv0);
#endif
    char *s = strrchr(out, '/'), *b = strrchr(out, '\\');
    if (b > s) s = b;
    if (s) *s = 0; else snprintf(out, cap, ".");
}

typedef void (*job_fn)(void *);
typedef struct { job_fn fn; void *arg; } job_start;
#ifdef _WIN32
static DWORD WINAPI job_tramp(LPVOID p) { job_start j = *(job_start *)p; free(p); j.fn(j.arg); return 0; }
static void run_async(job_fn fn, void *arg) { job_start *j = malloc(sizeof *j); j->fn = fn; j->arg = arg; HANDLE h = CreateThread(NULL, 0, job_tramp, j, 0, NULL); if (h) CloseHandle(h); }
#else
static void *job_tramp(void *p) { job_start j = *(job_start *)p; free(p); j.fn(j.arg); return NULL; }
static void run_async(job_fn fn, void *arg) { job_start *j = malloc(sizeof *j); j->fn = fn; j->arg = arg; pthread_t t; if (!pthread_create(&t, NULL, job_tramp, j)) pthread_detach(t); }
#endif

/* ------------------------------------------------------------ strings (EN/FA) */

typedef enum { S_TITLE, S_TEXT, S_WORKSPACE, S_AGENT, S_SUBS, S_LANG, S_THEME, S_SINGLE, S_MULTI, S_IDEA, S_SCRIPT, S_FILM,
               S_PUBLISHED, S_OPEN, S_PLAY, S_EXPORT, S_SRT, S_ASS, S_CANCEL, S_TRANSCRIBE, S_STYLE, S_FONT, S_SIZE, S_OUTLINE,
               S_SHADOW, S_BOX, S_ANIM, S_POSITION, S_SAFE, S_CUE_TEXT, S_IMPORT_FONT, S_NOVIDEO, S_ASK, S_COUNT } sid;
static const char *const EN[S_COUNT] = { "Blueberry Lab (feasibility)", "Text", "Workspace", "Agent", "Subtitles", "فارسی", "Theme",
    "Single line", "Multi-line (BB-CUI-001)", "Idea", "Script", "Filming", "Published", "Open video", "Play", "Export MP4", "Export SRT",
    "Export ASS", "Cancel", "Transcribe (local)", "Style", "Font", "Size", "Outline", "Shadow", "Box", "Animation", "Vertical position",
    "Instagram safe area", "Selected cue text", "Import font…", "Open a video to start", "Ask the agent…" };
static const char *const FA[S_COUNT] = { "آزمایشگاه بلوبری (امکان‌سنجی)", "متن", "میز کار", "دستیار", "زیرنویس", "English", "پوسته",
    "یک‌خطی", "چندخطی (BB-CUI-001)", "ایده", "متن", "فیلم‌برداری", "منتشرشده", "باز کردن ویدیو", "پخش", "خروجی MP4", "خروجی SRT",
    "خروجی ASS", "لغو", "رونویسی (محلی)", "سبک", "قلم", "اندازه", "دورخط", "سایه", "کادر", "پویانمایی", "جایگاه عمودی",
    "محدوده امن اینستاگرام", "متن زیرنویس انتخاب‌شده", "افزودن قلم…", "برای شروع یک ویدیو باز کنید", "از دستیار بپرسید…" };

/* ------------------------------------------------------------ state */

typedef struct lab {
    cui_ctx *ui; cui_app *app; bb_design d;
    bool fa, dark; int page;
    char dir[1024], fonts_dir[1100], subfonts_dir[1100], tmp_dir[1100];
    char single[512], multi[4096], composer[1024];
    /* workspace */
    int kanban_col[12]; int kanban_order[12];
    cui_date month;
    /* subtitles */
    char src[1024];
    bb_subs *subs; bb_sub_style style; int anim; int font_idx; char fonts[16][64]; int nfonts;
    char ass_path[1200]; bool style_dirty;
    bb_preview *pv; cui_texture tex; int tex_w, tex_h; float time, duration; bool playing; double play_t0; float play_from;
    float peaks[600]; bool have_peaks;
    cui_timeline_track tracks[2]; cui_timeline_clip cue_clips[BB_SUB_MAX_CUES], word_clips[BB_SUB_MAX_WORDS];
    int sel_cue; char cue_text[1024]; int cue_text_for;
    bool safe_guides; float vpos;
    cui_color c_primary, c_high, c_outline;
    float size, outline, shadow; bool box;
    /* jobs */
    volatile int busy; bb_job job; char status[512];
} lab;

#define T(L, s) ((L)->fa ? FA[s] : EN[s])

/* ------------------------------------------------------------ subtitles model glue */

static uint32_t to_argb(cui_color c) { return ((uint32_t)(255 - c.a) << 24) | ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b; }

static void rebuild_style(lab *L) {
    bb_sub_preset((bb_anim)L->anim, &L->style, L->subs->canvas_w, L->subs->canvas_h);
    snprintf(L->style.font, sizeof L->style.font, "%s", L->fonts[L->font_idx]);
    L->style.size = L->size; L->style.outline = L->outline; L->style.shadow = L->shadow; L->style.box = L->box;
    L->style.primary = to_argb(L->c_primary); L->style.highlight = to_argb(L->c_high); L->style.outline_color = to_argb(L->c_outline);
    if (L->anim != BB_ANIM_RISE) { L->style.alignment = 2; L->style.margin_v = (int)(L->subs->canvas_h * L->vpos); }
    bb_subs_write_ass(L->subs, &L->style, L->ass_path);
    bb_preview_close(L->pv); L->pv = NULL;
    if (L->src[0]) {
        bb_render_desc d = { .src = L->src, .ass_path = L->ass_path, .fonts_dir = L->subfonts_dir, .out_w = 540, .out_h = 960 };
        char e[256]; L->pv = bb_preview_open(&d, e, sizeof e);
        if (!L->pv) snprintf(L->status, sizeof L->status, "preview: %s", e);
        else L->duration = (float)(bb_preview_duration_us(L->pv) / 1e6);
    }
    L->style_dirty = false;
}

static void sync_clips(lab *L) {
    bb_subs *s = L->subs;
    for (int i = 0; i < s->cue_count; i++) { L->cue_clips[i].start = (float)(s->cues[i].start_us / 1e6); L->cue_clips[i].end = (float)(s->cues[i].end_us / 1e6); L->cue_clips[i].name = NULL; }
    for (int i = 0; i < s->word_count; i++) { L->word_clips[i].start = (float)(s->words[i].start_us / 1e6); L->word_clips[i].end = (float)(s->words[i].end_us / 1e6); L->word_clips[i].name = s->words[i].text; }
    L->tracks[0] = (cui_timeline_track){ .name = L->fa ? "جمله‌ها" : "Cues", .clips = L->cue_clips, .clip_count = s->cue_count, .color = 1 };
    L->tracks[1] = (cui_timeline_track){ .name = L->fa ? "واژه‌ها" : "Words", .clips = L->word_clips, .clip_count = s->word_count, .color = 3 };
}

/* timeline edits -> model: a moved cue moves its words; a trimmed word changes its own times */
static void apply_clips(lab *L, int track, int clip) {
    bb_subs *s = L->subs;
    if (track == 0 && clip >= 0 && clip < s->cue_count) {
        bb_cue *c = &s->cues[clip];
        int64_t ns = (int64_t)(L->cue_clips[clip].start * 1e6), ne = (int64_t)(L->cue_clips[clip].end * 1e6);
        double k = (double)(ne - ns) / (double)(c->end_us - c->start_us > 0 ? c->end_us - c->start_us : 1);
        for (int w = c->first_word; w < c->first_word + c->word_count; w++) {
            s->words[w].start_us = ns + (int64_t)((s->words[w].start_us - c->start_us) * k);
            s->words[w].end_us = ns + (int64_t)((s->words[w].end_us - c->start_us) * k);
        }
        c->start_us = ns; c->end_us = ne;
    } else if (track == 1 && clip >= 0 && clip < s->word_count) {
        s->words[clip].start_us = (int64_t)(L->word_clips[clip].start * 1e6); s->words[clip].end_us = (int64_t)(L->word_clips[clip].end * 1e6);
        for (int i = 0; i < s->cue_count; i++) if (clip >= s->cues[i].first_word && clip < s->cues[i].first_word + s->cues[i].word_count) {
            s->cues[i].start_us = s->words[s->cues[i].first_word].start_us;
            s->cues[i].end_us = s->words[s->cues[i].first_word + s->cues[i].word_count - 1].end_us;
        }
    }
    bb_subs_sanitize(s);
    L->style_dirty = true;
}

/* edited cue text -> words: tokens re-split on spaces, timing redistributed over the cue by length */
static void apply_cue_text(lab *L) {
    bb_subs *s = L->subs; int ci = L->sel_cue;
    if (ci < 0 || ci >= s->cue_count) return;
    bb_cue *c = &s->cues[ci];
    char toks[64][96]; int nt = 0; size_t total = 0;
    for (char *p = L->cue_text; *p && nt < 64;) {
        while (*p == ' ') p++;
        if (!*p) break;
        char *e = p; while (*e && *e != ' ' && *e != '\n') e++;
        snprintf(toks[nt], sizeof toks[nt], "%.*s", (int)(e - p), p); total += strlen(toks[nt]); nt++;
        p = *e ? e + 1 : e;
    }
    if (!nt || s->word_count - c->word_count + nt > BB_SUB_MAX_WORDS) return;
    int delta = nt - c->word_count;
    memmove(&s->words[c->first_word + nt], &s->words[c->first_word + c->word_count], sizeof(bb_word) * (size_t)(s->word_count - c->first_word - c->word_count));
    int64_t t = c->start_us, span = c->end_us - c->start_us;
    for (int i = 0; i < nt; i++) {
        bb_word *w = &s->words[c->first_word + i]; memset(w, 0, sizeof *w);
        snprintf(w->text, sizeof w->text, "%s", toks[i]);
        int64_t d = (int64_t)((double)span * strlen(toks[i]) / (double)total);
        w->start_us = t; w->end_us = t + d; w->confidence = -1; t += d;
    }
    s->word_count += delta; c->word_count = nt;
    for (int i = ci + 1; i < s->cue_count; i++) s->cues[i].first_word += delta;
    sync_clips(L); L->style_dirty = true;
}

static void demo_subs(lab *L) {
    bb_subs *s = L->subs; memset(s, 0, sizeof *s); s->canvas_w = 1080; s->canvas_h = 1920;
    const char *w[] = { "سلام", "به", "Blueberry", "خوش", "آمدید.", "امروز", "می‌خواهیم", "زیرنویس", "فارسی", "را", "با", "Reels", "تست", "کنیم.",
                        "ساعت", "۱۸:۳۰", "و", "50٪", "تخفیف!" };
    int64_t t = 300000;
    for (size_t i = 0; i < sizeof w / sizeof w[0]; i++) {
        bb_word *x = &s->words[s->word_count++]; snprintf(x->text, sizeof x->text, "%s", w[i]);
        int64_t d = 220000 + (int64_t)strlen(w[i]) * 12000; x->start_us = t; x->end_us = t + d; x->confidence = 0.9f; t += d + 40000;
    }
    bb_subs_reflow(s, 5, 2500, 600);
}

static void load_video(lab *L, const char *path) {
    snprintf(L->src, sizeof L->src, "%s", path);
    bb_job j; memset(&j, 0, sizeof j);
    L->have_peaks = bb_audio_waveform(path, L->peaks, 600, &j) == BB_OK;
    L->time = 0; L->playing = false; L->style_dirty = true;
}

/* background jobs */
static void export_job(void *p) {
    lab *L = p; char dst[1300]; snprintf(dst, sizeof dst, "%s/blueberry_export.mp4", L->tmp_dir);
    bb_render_desc d = { .src = L->src, .dst = dst, .ass_path = L->ass_path, .fonts_dir = L->subfonts_dir, .out_w = 1080, .out_h = 1920 };
    bb_render_result r; int rc = bb_render_export(&d, &L->job, &r);
    if (rc == BB_OK) snprintf(L->status, sizeof L->status, "Exported %s (%s, %lld frames)", dst, r.encoder, (long long)r.frames);
    else snprintf(L->status, sizeof L->status, "Export %s: %s", bb_err_name(rc), L->job.error);
    L->busy = 0;
}
static void transcribe_job(void *p) {
    lab *L = p; char wav[1300], tsv[1300], model[1300], cmd[5000];
    snprintf(wav, sizeof wav, "%s/asr_input.wav", L->tmp_dir); snprintf(tsv, sizeof tsv, "%s/asr_words.tsv", L->tmp_dir);
    int rc = bb_audio_extract_wav(L->src, wav, 16000, &L->job);
    const char *cands[] = { "ggml-large-v3-turbo-q5_0.bin", "ggml-small-q8_0.bin", "ggml-small.bin", "ggml-base-q8_0.bin", "ggml-base.bin", NULL };
    model[0] = 0;
    for (int i = 0; cands[i]; i++) { snprintf(cmd, sizeof cmd, "%s/models/%s", L->dir, cands[i]); FILE *f = fopen(cmd, "rb"); if (f) { fclose(f); snprintf(model, sizeof model, "%s", cmd); break; } }
    if (rc || !model[0]) { snprintf(L->status, sizeof L->status, rc ? "audio extraction failed" : "No Whisper model in models\\ (see MODELS.md)"); L->busy = 0; return; }
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s/bbasr.exe\" transcribe \"%s\" \"%s\" \"%s\" --threads 4\"", L->dir, model, wav, tsv);
#else
    snprintf(cmd, sizeof cmd, "\"%s/bbasr\" transcribe \"%s\" \"%s\" \"%s\" --threads 4", L->dir, model, wav, tsv);
#endif
    double t0 = now_s(); rc = system(cmd);
    bb_subs *n = calloc(1, sizeof *n); n->canvas_w = 1080; n->canvas_h = 1920;
    if (rc == 0 && bb_subs_load_tsv(n, tsv) > 0) {
        bb_subs_sanitize(n); bb_subs_reflow(n, 5, 2500, 600);
        memcpy(L->subs, n, sizeof *n); sync_clips(L); L->style_dirty = true;
        snprintf(L->status, sizeof L->status, "Transcribed %d words in %.1fs with %s", n->word_count, now_s() - t0, strrchr(model, '/') + 1);
    } else snprintf(L->status, sizeof L->status, "Transcription failed (rc=%d)", rc);
    free(n); L->busy = 0;
}

/* ------------------------------------------------------------ pages */

static void page_text(lab *L) {
    cui_ctx *ui = L->ui;
    cui_column(ui, .gap = 12, .width = CUI_FILL) {
        cui_heading(ui, L->fa ? "متن فارسی و انگلیسی" : "Persian and English text", 3);
        cui_text(ui, "سلام دنیا — متن فارسی با وزیرمتن و English with Inter.", .size = 16);
        cui_text(ui, "می‌خوام (با نیم‌فاصله) / میخوام (بدون آن) — ۱۲٬۵۰۰ تومان، 50٪ «تخفیف»؟", .size = 16);
        cui_text(ui, "نسخهٔ 2.1 از Blueberry روی Windows 11 اجرا می‌شود.", .size = 16);
        cui_input(ui, "single", L->single, sizeof L->single, .label = T(L, S_SINGLE), .width = CUI_FILL);
        cui_textarea(ui, "multi", L->multi, sizeof L->multi, .label = T(L, S_MULTI), .width = CUI_FILL, .height = 180);
        cui_row(ui, .gap = 8) {
            cui_button(ui, L->fa ? "ذخیره" : "Save", .icon = bb_icon("action.save"), .variant = CUI_BUTTON_PRIMARY);
            cui_button(ui, L->fa ? "کپی" : "Copy", .icon = bb_icon("action.copy"));
        }
    }
}

static void page_workspace(lab *L) {
    cui_ctx *ui = L->ui;
    const char *cols[4] = { T(L, S_IDEA), T(L, S_SCRIPT), T(L, S_FILM), T(L, S_PUBLISHED) };
    static const char *cards_fa[12] = { "ریلز معرفی محصول", "پشت صحنه کارگاه", "۵ نکته سریع", "پرسش و پاسخ", "آموزش قدم‌به‌قدم", "Reels: Blueberry demo",
                                        "روایت مشتری", "تخفیف آخر هفته", "مقایسه قبل و بعد", "Live recap", "سؤالات متداول", "معرفی تیم" };
    cui_row(ui, .gap = 16, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(ui, .gap = 8, .width = CUI_GROW(3)) {
            cui_kanban_begin(ui, "board");
            for (int c = 0; c < 4; c++) {
                int count = 0; for (int k = 0; k < 12; k++) if (L->kanban_col[k] == c) count++;
                cui_kanban_column_begin(ui, cols[c], count, .dot = CUI_COLOR_SERIES(c + 1), .width = 170);
                for (int ord = 0; ord < 12; ord++) for (int k = 0; k < 12; k++) if (L->kanban_col[k] == c && L->kanban_order[k] == ord) {
                    cui_kanban_card_begin(ui, k); cui_text(ui, cards_fa[k]); cui_kanban_card_end(ui);
                }
                cui_kanban_column_end(ui);
            }
            cui_kanban_move m;
            if (cui_kanban_end(ui, &m)) { L->kanban_col[m.card] = m.to_column; L->kanban_order[m.card] = m.to_index; }
        }
        cui_column(ui, .gap = 12, .width = CUI_GROW(2)) {
            static cui_month_event ev[3];
            ev[0] = (cui_month_event){ .title = "انتشار ریلز", .start = { 2026, 12, 7 }, .time = 18.5f, .tone = CUI_TONE_ACCENT };
            ev[1] = (cui_month_event){ .title = "Filming day", .start = { 2026, 12, 9 }, .end = { 2026, 12, 10 }, .all_day = true, .tone = CUI_TONE_SUCCESS };
            ev[2] = (cui_month_event){ .title = "بازبینی متن", .start = { 2026, 12, 14 }, .time = 10, .tone = CUI_TONE_WARNING };
            cui_month_calendar(ui, "cal", &L->month, ev, 3, .cell_height = 64, .first_weekday = L->fa ? 5 : 0, .today = (cui_date){ 2026, 12, 4 });
            static const float views[7] = { 1200, 1850, 1400, 2600, 3100, 2900, 4200 }, saves[7] = { 80, 95, 70, 160, 210, 190, 260 };
            cui_series s[2] = { { L->fa ? "بازدید" : "Views", views, 7, {0} }, { L->fa ? "ذخیره" : "Saves", saves, 7, {0} } };
            static const char *days_fa[7] = { "ش", "ی", "د", "س", "چ", "پ", "ج" }, *days_en[7] = { "Sat", "Sun", "Mon", "Tue", "Wed", "Thu", "Fri" };
            cui_line_chart(ui, "views", s, 1, .height = 150, .labels = L->fa ? days_fa : days_en, .smooth = true, .area = true);
            cui_bar_chart(ui, "saves", s + 1, 1, .height = 120, .labels = L->fa ? days_fa : days_en);
        }
    }
}

static void page_agent(lab *L) {
    cui_ctx *ui = L->ui;
    static bool show_chat = true, show_ctx = true, show_log = true;
    cui_dockspace_begin(ui, "agentdock", .layout = "dock1 h0.62([*Chat],v0.55([*Context],[*Log]))", .height = CUI_FILL);
    if (cui_dock_panel_begin(ui, L->fa ? "گفتگو###Chat" : "Chat###Chat", &show_chat, .icon = bb_icon("chat"))) {
        cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "chatscroll", .height = CUI_FILL, .pad = 12, .gap = 6 });
        cui_chat_message(ui, "سلام! برای هفتهٔ آینده سه ایدهٔ ریلز درباره محصول جدید پیشنهاد بده.", .mine = true, .time = "18:02");
        cui_chat_message(ui, "حتماً. ۱) پشت صحنهٔ ساخت Blueberry ۲) مقایسهٔ قبل و بعد ۳) پاسخ به سه سؤال پرتکرار. کدام را برای فیلم‌برداری آماده کنم؟", .author = "Blueberry", .time = "18:02", .last_in_group = true);
        cui_chat_message(ui, "Mixed reply: the Reels script uses «Blueberry» and ۳ صحنه.", .author = "Blueberry", .time = "18:03", .last_in_group = true);
        cui_scroll_end(ui);
        cui_input(ui, "composer", L->composer, sizeof L->composer, .placeholder = T(L, S_ASK), .width = CUI_FILL);
        cui_dock_panel_end(ui);
    }
    if (cui_dock_panel_begin(ui, L->fa ? "زمینه###Context" : "Context###Context", &show_ctx)) {
        cui_column(ui, .pad = 12, .gap = 6) {
            cui_label(ui, L->fa ? "برند: کافه بلوبری" : "Brand: Blueberry Café");
            cui_secondary(ui, L->fa ? "لحن: صمیمی، کوتاه" : "Tone: friendly, short");
            cui_secondary(ui, L->fa ? "مخاطب: ۱۸ تا ۳۴ ساله، تهران" : "Audience: 18–34, Tehran");
        }
        cui_dock_panel_end(ui);
    }
    if (cui_dock_panel_begin(ui, L->fa ? "گزارش###Log" : "Log###Log", &show_log)) {
        cui_column(ui, .pad = 12, .gap = 4) { cui_muted(ui, "tool: propose_plan → approved"); cui_muted(ui, "tool: draft_script → pending review"); }
        cui_dock_panel_end(ui);
    }
    cui_dockspace_end(ui);
}

typedef struct surface_paint { cui_texture tex; int w, h; bool guides; float vpos; } surface_paint;
static void paint_surface(cui_ctx *ui, cui_rect r, void *user) {
    surface_paint *p = user;
    cui_draw_rect(ui, r, CUI_CORNERS(10), (cui_color){ 12, 12, 16, 255 });
    if (!p->tex) return;
    float s = fminf(r.w / p->w, r.h / p->h), w = p->w * s, h = p->h * s;
    cui_rect img = { r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
    cui_draw_image(ui, p->tex, img, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(8), (cui_color){ 255, 255, 255, 255 });
    if (p->guides) {   /* proposed Instagram Reels UI-safe zones: bottom 20 % caption/actions, right 12 % rail, top 8 % */
        cui_color g = { 255, 210, 63, 200 };
        float y_top = img.y + img.h * 0.08f, y_bot = img.y + img.h * 0.80f, x_r = img.x + img.w * 0.88f;
        cui_draw_line(ui, (cui_vec2){ img.x, y_top }, (cui_vec2){ img.x + img.w, y_top }, 1, g);
        cui_draw_line(ui, (cui_vec2){ img.x, y_bot }, (cui_vec2){ img.x + img.w, y_bot }, 1, g);
        cui_draw_line(ui, (cui_vec2){ x_r, img.y }, (cui_vec2){ x_r, img.y + img.h }, 1, g);
        float y_sub = img.y + img.h * (1 - p->vpos);
        cui_draw_line(ui, (cui_vec2){ img.x, y_sub }, (cui_vec2){ img.x + img.w, y_sub }, 2, (cui_color){ 80, 200, 255, 220 });
    }
}

static void page_subtitles(lab *L) {
    cui_ctx *ui = L->ui;
    if (L->style_dirty && !L->busy) rebuild_style(L);
    if (L->playing) {
        L->time = L->play_from + (float)(now_s() - L->play_t0);
        if (L->time >= L->duration) { L->time = L->duration; L->playing = false; }
        cui_request_redraw(ui);
    }
    if (L->pv) {
        const uint8_t *px; int w, h;
        if (bb_preview_frame_at(L->pv, (int64_t)(L->time * 1e6), &px, &w, &h) == BB_OK) {
            if (!L->tex || w != L->tex_w || h != L->tex_h) { if (L->tex) cui_image_destroy(ui, L->tex); L->tex = cui_image_create(ui, w, h, px); L->tex_w = w; L->tex_h = h; }
            else cui_image_update(ui, L->tex, 0, 0, w, h, px, w * 4);
        }
    }
    cui_row(ui, .gap = 16, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(ui, .gap = 8, .width = CUI_PX(300)) {
            surface_paint sp = { L->tex, L->tex_w ? L->tex_w : 9, L->tex_h ? L->tex_h : 16, L->safe_guides, L->vpos };
            cui_canvas(ui, "surface", CUI_FILL, CUI_PX(520), paint_surface, &sp, sizeof sp);
            cui_row(ui, .gap = 6) {
                if (cui_icon_button(ui, L->playing ? bb_icon("media.pause") : bb_icon("media.play"), .tooltip = T(L, S_PLAY)) && L->pv) {
                    L->playing = !L->playing; L->play_t0 = now_s(); L->play_from = L->time >= L->duration ? 0 : L->time;
                }
                if (cui_icon_button(ui, bb_icon("media.back"), .tooltip = "-1 frame")) { L->playing = false; L->time = fmaxf(0, L->time - 1.0f / 30); }
                if (cui_icon_button(ui, bb_icon("media.forward"), .tooltip = "+1 frame")) { L->playing = false; L->time = fminf(L->duration, L->time + 1.0f / 30); }
                cui_textf(ui, "%.2f / %.2f s", L->time, L->duration);
            }
        }
        cui_column(ui, .gap = 8, .width = CUI_FILL) {
            cui_row(ui, .gap = 8, .wrap = true) {
                if (cui_button(ui, T(L, S_OPEN), .icon = bb_icon("action.import")) && L->app) {
                    char path[1024]; if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .filter_name = "Video", .filter = "mp4;mov;mkv;webm;m4v" }, path, sizeof path)) load_video(L, path);
                }
                if (cui_button(ui, T(L, S_TRANSCRIBE), .icon = bb_icon("mic"), .disabled = L->busy || !L->src[0])) { L->busy = 1; memset(&L->job, 0, sizeof L->job); run_async(transcribe_job, L); }
                if (cui_button(ui, T(L, S_EXPORT), .icon = bb_icon("action.export"), .variant = CUI_BUTTON_PRIMARY, .disabled = L->busy || !L->src[0])) {
                    L->busy = 2; memset(&L->job, 0, sizeof L->job); run_async(export_job, L);
                }
                if (cui_button(ui, T(L, S_SRT))) { char p[1300]; snprintf(p, sizeof p, "%s/blueberry.srt", L->tmp_dir); snprintf(L->status, sizeof L->status, "%s %s", bb_subs_write_srt(L->subs, p) ? "FAILED" : "Wrote", p); }
                if (cui_button(ui, T(L, S_ASS))) { char p[1300]; snprintf(p, sizeof p, "%s/blueberry.ass", L->tmp_dir); snprintf(L->status, sizeof L->status, "%s %s", bb_subs_write_ass(L->subs, &L->style, p) ? "FAILED" : "Wrote", p); }
            }
            if (L->busy) cui_row(ui, .gap = 8) { cui_progress(ui, L->job.progress, .width = CUI_PX(260)); if (cui_button(ui, T(L, S_CANCEL), .size = CUI_SIZE_SM)) L->job.cancel = 1; }
            if (L->status[0]) cui_muted(ui, L->status);
            if (L->have_peaks) { float prog = L->duration > 0 ? L->time / L->duration : 0; if (cui_waveform(ui, "wave", L->peaks, 600, &prog, .height = 40, .bar = 1, .gap = 0)) { L->time = prog * L->duration; L->playing = false; } }
            cui_timeline_editor_result tr = cui_timeline_editor(ui, "tl", L->tracks, 2, &L->time, .start = 0, .end = L->duration > 0 ? L->duration : 8, .fps = 30, .height = 120);
            if (tr.changed && tr.clip_track >= 0) apply_clips(L, tr.clip_track, tr.clip);
            if (tr.time_changed || tr.scrubbing) L->playing = false;
            if (tr.play_toggled && L->pv) { L->playing = !L->playing; L->play_t0 = now_s(); L->play_from = L->time; }
            for (int i = 0; i < L->subs->cue_count; i++) if (L->cue_clips[i].selected) L->sel_cue = i;
            if (L->sel_cue >= 0 && L->sel_cue != L->cue_text_for && L->sel_cue < L->subs->cue_count) { bb_subs_cue_text(L->subs, L->sel_cue, L->cue_text, sizeof L->cue_text); L->cue_text_for = L->sel_cue; }
            if (cui_input(ui, "cuetext", L->cue_text, sizeof L->cue_text, .label = T(L, S_CUE_TEXT), .width = CUI_FILL) & CUI_SUBMITTED) apply_cue_text(L);
            cui_heading(ui, T(L, S_STYLE), 4);
            cui_row(ui, .gap = 12, .wrap = true) {
                const char *fonts[16]; for (int i = 0; i < L->nfonts; i++) fonts[i] = L->fonts[i];
                L->style_dirty |= cui_select(ui, "font", fonts, L->nfonts, &L->font_idx, .label = T(L, S_FONT), .width = CUI_PX(150));
                static const char *anims_en[] = { "Static", "Highlight", "Pop", "Rise" }, *anims_fa[] = { "ثابت", "برجسته", "پرشی", "صعودی" };
                L->style_dirty |= cui_select(ui, "anim", L->fa ? anims_fa : anims_en, 4, &L->anim, .label = T(L, S_ANIM), .width = CUI_PX(130));
                L->style_dirty |= cui_slider(ui, T(L, S_SIZE), &L->size, 30, 140, .width = CUI_PX(160), .show_value = true);
                L->style_dirty |= cui_slider(ui, T(L, S_OUTLINE), &L->outline, 0, 16, .width = CUI_PX(140), .show_value = true);
                L->style_dirty |= cui_slider(ui, T(L, S_SHADOW), &L->shadow, 0, 16, .width = CUI_PX(140), .show_value = true);
                L->style_dirty |= cui_slider(ui, T(L, S_POSITION), &L->vpos, 0.05f, 0.6f, .width = CUI_PX(160), .format = "%.2f", .show_value = true);
                L->style_dirty |= cui_switch(ui, T(L, S_BOX), &L->box);
                cui_switch(ui, T(L, S_SAFE), &L->safe_guides);
            }
            cui_row(ui, .gap = 12) {
                L->style_dirty |= cui_color_picker(ui, "c1", &L->c_primary);
                L->style_dirty |= cui_color_picker(ui, "c2", &L->c_high);
                L->style_dirty |= cui_color_picker(ui, "c3", &L->c_outline);
                if (cui_button(ui, T(L, S_IMPORT_FONT)) && L->app) {
                    char path[1024];
                    if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){ .kind = CUI_FILE_OPEN, .filter_name = "Fonts", .filter = "ttf;otf" }, path, sizeof path) && L->nfonts < 16) {
                        /* custom import: copied into the user subtitle-font folder; family = file stem (prototype) */
                        const char *base = strrchr(path, '\\'); if (!base) base = strrchr(path, '/'); base = base ? base + 1 : path;
                        char dst[1300]; snprintf(dst, sizeof dst, "%s/%s", L->subfonts_dir, base);
                        FILE *a = fopen(path, "rb"), *b = fopen(dst, "wb");
                        if (a && b) { char buf[65536]; size_t n; while ((n = fread(buf, 1, sizeof buf, a)) > 0) fwrite(buf, 1, n, b); }
                        if (a) fclose(a);
                        if (b) fclose(b);
                        snprintf(L->fonts[L->nfonts], 64, "%.*s", (int)(strcspn(base, ".-")), base); L->font_idx = L->nfonts++; L->style_dirty = true;
                    }
                }
            }
        }
    }
}

static void frame(lab *L) {
    cui_ctx *ui = L->ui;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND, .direction = L->fa ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
        cui_row(ui, .pad = 12, .gap = 12, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_heading(ui, T(L, S_TITLE), 4);
            const char *pages[4] = { T(L, S_TEXT), T(L, S_WORKSPACE), T(L, S_AGENT), T(L, S_SUBS) };
            const char *icons[4] = { bb_icon("nav.text"), bb_icon("nav.board"), bb_icon("nav.agent"), bb_icon("nav.subtitles") };
            cui_tabs(ui, "pages", pages, 4, &L->page, .icons = icons, .variant = CUI_TABS_PILL);
            cui_spacer(ui);
            if (cui_button(ui, T(L, S_LANG), .size = CUI_SIZE_SM)) { L->fa = !L->fa; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); sync_clips(L); }
            if (cui_icon_button(ui, L->dark ? bb_icon("theme.light") : bb_icon("theme.dark"), .tooltip = T(L, S_THEME))) { L->dark = !L->dark; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); }
        }
        cui_separator(ui);
        cui_column(ui, .pad = 16, .gap = 12, .width = CUI_FILL, .height = CUI_FILL) {
            switch (L->page) {
            case 0: page_text(L); break;
            case 1: page_workspace(L); break;
            case 2: page_agent(L); break;
            default: page_subtitles(L); break;
            }
        }
    }
}

static void lab_init(lab *L, cui_ctx *ui, const char *dir) {
    memset(L, 0, sizeof *L);
    L->ui = ui; L->sel_cue = -1; L->cue_text_for = -2;
    snprintf(L->dir, sizeof L->dir, "%s", dir);
    snprintf(L->fonts_dir, sizeof L->fonts_dir, "%s/fonts", dir);
    snprintf(L->subfonts_dir, sizeof L->subfonts_dir, "%s/subtitle_fonts", dir);
#ifdef _WIN32
    char t[MAX_PATH]; GetTempPathA(MAX_PATH, t); snprintf(L->tmp_dir, sizeof L->tmp_dir, "%sBlueberryLab", t); CreateDirectoryA(L->tmp_dir, NULL);
#else
    snprintf(L->tmp_dir, sizeof L->tmp_dir, "/tmp");
#endif
    snprintf(L->ass_path, sizeof L->ass_path, "%s/preview.ass", L->tmp_dir);
    if (!bb_design_init(&L->d, ui, L->fonts_dir)) fprintf(stderr, "design: %s\n", L->d.error);
    bb_design_apply(&L->d, ui, BB_LANG_EN, false);
    snprintf(L->single, sizeof L->single, "«سلام دنیا» Reels 2026");
    snprintf(L->multi, sizeof L->multi, "سلام دنیا، این یک متن چندخطی است.\nمی‌خوام Reels رو ساعت ۱۸:۳۰ publish کنم.\nEnglish line with 123.");
    for (int k = 0; k < 12; k++) { L->kanban_col[k] = k % 4; L->kanban_order[k] = k / 4; }
    L->month = (cui_date){ 2026, 12, 1 };
    L->subs = calloc(1, sizeof *L->subs); demo_subs(L); sync_clips(L);
    const char *fonts[] = { "Vazirmatn", "Inter" };
    for (int i = 0; i < 2; i++) snprintf(L->fonts[L->nfonts++], 64, "%s", fonts[i]);
    L->size = 74; L->outline = 6; L->shadow = 4; L->box = false; L->vpos = 0.22f; L->safe_guides = true; L->anim = BB_ANIM_HIGHLIGHT;
    L->c_primary = (cui_color){ 255, 255, 255, 255 }; L->c_high = (cui_color){ 255, 210, 63, 255 }; L->c_outline = (cui_color){ 16, 16, 24, 255 };
    char sample[1300]; snprintf(sample, sizeof sample, "%s/samples/sample_portrait.mp4", dir);
    FILE *f = fopen(sample, "rb"); if (f) { fclose(f); load_video(L, sample); }
    L->style_dirty = true;
}

/* ------------------------------------------------------------ modes */

static int shots(const char *dir, const char *out) {
    const float scales[3] = { 1, 1.5f, 2 };
    const char *names[4] = { "text", "workspace", "agent", "subtitles" };
    int written = 0;
    for (int page = 0; page < 4; page++) for (int fa = 0; fa < 2; fa++) for (int dark = 0; dark < 2; dark++) for (int si = 0; si < 3; si++) {
        if (si > 0 && dark) continue;   /* DPI series in light theme only */
        cui_sw_renderer *sw = cui_sw_create();
        cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
        cui_set_reduced_motion(ui, true);
        float W = 1280, H = 800; cui_set_viewport(ui, W, H, scales[si]);
        lab *L = malloc(sizeof *L); lab_init(L, ui, dir);
        L->fa = fa; L->dark = dark; L->page = page;
        bb_design_apply(&L->d, ui, fa ? BB_LANG_FA : BB_LANG_EN, dark); sync_clips(L);
        for (int i = 0; i < 4; i++) { cui_begin_frame(ui, 1.0f / 60); frame(L); cui_end_frame(ui); }
        if (page == 3) { L->time = 1.6f; cui_begin_frame(ui, 1.0f / 60); frame(L); cui_end_frame(ui); }
        int pw = (int)(W * scales[si]), ph = (int)(H * scales[si]);
        unsigned char *px = malloc((size_t)pw * ph * 4);
        cui_sw_render(sw, cui_get_draw_data(ui), px, pw, ph, pw * 4, CUI_SW_RGBA);
        char p[1300]; snprintf(p, sizeof p, "%s/lab_%s_%s_%s_%d.png", out, names[page], fa ? "fa" : "en", dark ? "dark" : "light", (int)(scales[si] * 100));
        written += cui_write_png(p, px, pw, ph, pw * 4);
        free(px); bb_preview_close(L->pv); free(L->subs); free(L); cui_destroy(ui); cui_sw_destroy(sw);
    }
    printf("{\"screenshots\":%d}\n", written);
    return written > 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    double t_start = now_s();
    char dir[1024]; exe_dir(dir, sizeof dir, argv[0]);
    if (argc > 2 && !strcmp(argv[1], "--shots")) return shots(dir, argv[2]);
    double bench = argc > 3 && !strcmp(argv[1], "--bench") ? atof(argv[2]) : 0;
    cui_app *app = cui_app_create(&(cui_app_desc){ .title = "Blueberry Lab — Phase 01A", .width = 1280, .height = 820, .min_width = 900, .min_height = 600 });
    if (!app) return 1;
    lab *L = malloc(sizeof *L); lab_init(L, cui_app_ui(app), dir); L->app = app;
    double first_frame = -1, idle_cpu0 = 0, idle_t0 = 0; int frames = 0;
    double frame_ms[400]; int nf = 0;
    while (cui_app_frame(app)) {
        frame(L);
        frames++;
        if (first_frame < 0 && frames == 2) {
            first_frame = now_s() - t_start;
            if (bench > 0) { idle_cpu0 = cpu_s(); idle_t0 = now_s(); }
        }
        if (bench > 0 && idle_t0 > 0) {
            double el = now_s() - idle_t0;
            if (el < bench) { cui_request_wakeup(cui_app_ui(app), (float)(bench - el)); continue; }
            /* responsiveness: 300 frames of synthetic pointer motion over the workspace page */
            if (nf == 0) { L->page = 1; }
            if (nf < 300) {
                double t0 = now_s();
                cui_input_mouse_move(cui_app_ui(app), 200.0f + (nf % 100) * 6, 300.0f + (nf % 40) * 5);
                cui_request_redraw(cui_app_ui(app));
                frame_ms[nf % 400] = 0;
                (void)t0;
                nf++;
                continue;
            }
            double idle_cpu = cpu_s() - idle_cpu0;
            FILE *o = fopen(argv[3], "wb");
            if (o) {
                fprintf(o, "{\"startup_to_first_frame_s\":%.3f,\"process_age_at_first_frame_s\":%.3f,\"idle_seconds\":%.1f,\"idle_cpu_seconds\":%.3f,"
                           "\"idle_cpu_percent_of_one_core\":%.2f,\"working_set_mb\":%.1f,\"peak_working_set_mb\":%.1f,\"frames\":%d,\"backend\":\"%s\",\"software\":%s,"
                           "\"interactive_frames\":%d,\"interactive_seconds\":%.3f,\"dpi_scale\":%.2f}\n",
                        first_frame, process_age_s(), bench, idle_cpu, 100.0 * idle_cpu / bench, rss_mb(false), rss_mb(true), frames,
                        cui_app_backend(app), cui_app_is_software(app) ? "true" : "false", nf, now_s() - idle_t0 - bench, cui_dpi_scale(cui_app_ui(app)));
                fclose(o);
            }
            cui_app_quit(app);
        }
    }
    bb_preview_close(L->pv);
    cui_app_destroy(app);
    return 0;
}
