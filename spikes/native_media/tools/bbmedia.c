/* bbmedia — command-line driver and self-test for the Phase 01A media, subtitle and
 * store spikes. Every self-test line is "RESULT <id> PASS|FAIL|NOT_RUN <detail>"
 * and is also appended to <out>/results.tsv. Nothing here fakes a result: a case
 * that cannot run (missing encoder, missing fixture) is reported NOT_RUN.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "../src/media/bb_media.h"
#include "../src/subs/bb_subs.h"
#include "../src/store/bb_store.h"
#include <libavutil/log.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdarg.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------ utilities */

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
static int file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (f) { fclose(f); return 1; } return 0; }
static void sleep_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, NULL);
#endif
}
static void mkdir_p(const char *d) {
#ifdef _WIN32
    CreateDirectoryA(d, NULL);
#else
    mkdir(d, 0755);
#endif
}

static FILE *results;
static int n_pass, n_fail, n_notrun;
static void result(const char *id, const char *status, const char *fmt, ...) {
    char detail[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(detail, sizeof detail, fmt, ap); va_end(ap);
    printf("RESULT %s %s %s\n", id, status, detail);
    fflush(stdout);
    if (results) { fprintf(results, "%s\t%s\t%s\n", id, status, detail); fflush(results); }
    if (!strcmp(status, "PASS")) n_pass++; else if (!strcmp(status, "FAIL")) n_fail++; else n_notrun++;
}
#define PASSFAIL(c) ((c) ? "PASS" : "FAIL")

/* ------------------------------------------------------------ fixtures */

typedef struct fixture { const char *name, *args, *desc; } fixture;
/* All fixtures are synthetic (lavfi test sources + generated tones/noise): no third-party media. */
static const fixture fixtures[] = {
    { "h264_1080x1920_30.mp4", "-f lavfi -i testsrc2=s=1080x1920:r=30:d=8 -f lavfi -i sine=f=440:r=48000:d=8 -c:v libopenh264 -b:v 6M -g 60 -c:a aac -shortest", "H.264 portrait 1080x1920 30fps + AAC" },
    { "h264_1920x1080_30.mp4", "-f lavfi -i testsrc2=s=1920x1080:r=30:d=6 -f lavfi -i sine=f=330:r=48000:d=6 -c:v libopenh264 -b:v 6M -c:a aac -shortest", "H.264 landscape 1920x1080" },
    { "h264_1920x1080_rot90.mp4", "-display_rotation -90 -i \"%DIR%/h264_1920x1080_30.mp4\" -c copy", "H.264 landscape coded + 90 deg display matrix (phone portrait), remuxed" },
    { "hevc_1080x1920_30.mp4", "-f lavfi -i testsrc2=s=1080x1920:r=30:d=6 -f lavfi -i sine=f=550:r=48000:d=6 -c:v libkvazaar -b:v 5M -c:a aac -shortest -tag:v hvc1", "H.265 portrait 1080x1920" },
    { "h264_vfr.mkv", "-f lavfi -i testsrc2=s=720x1280:r=60:d=6 -f lavfi -i sine=f=660:r=48000:d=6 -vf setpts='if(lt(mod(N\\,10)\\,5)\\,N/60\\,N/30)/TB' -fps_mode vfr -c:v libopenh264 -b:v 3M -c:a aac -shortest", "H.264 variable frame rate (MKV)" },
    { "h264_2160x3840_30.mp4", "-f lavfi -i testsrc2=s=2160x3840:r=30:d=4 -f lavfi -i sine=f=770:r=48000:d=4 -c:v libopenh264 -b:v 25M -c:a aac -shortest", "H.264 portrait 4K" },
    { "vp9_720x1280.webm", "-f lavfi -i testsrc2=s=720x1280:r=30:d=4 -f lavfi -i sine=f=880:r=48000:d=4 -c:v libvpx-vp9 -b:v 2M -deadline realtime -c:a libopus -shortest", "VP9/Opus WebM" },
    { "h264_mov_60.mov", "-f lavfi -i testsrc2=s=1080x1920:r=60:d=4 -f lavfi -i sine=f=990:r=48000:d=4 -c:v libopenh264 -b:v 8M -c:a aac -shortest", "H.264 60fps MOV" },
    /* Phase 01R-C: codec coverage of the minimal FFmpeg (AV1, VP8/Vorbis, MP3, PCM-in-MOV, WAV) */
    { "av1_720x1280.mkv", "-f lavfi -i testsrc2=s=720x1280:r=30:d=4 -f lavfi -i sine=f=500:r=48000:d=4 -c:v libsvtav1 -preset 10 -b:v 1500k -c:a libopus -shortest", "AV1 (SVT-AV1) + Opus MKV" },
    { "vp8_640x360.webm", "-f lavfi -i testsrc2=s=640x360:r=30:d=4 -f lavfi -i sine=f=600:r=48000:d=4 -c:v libvpx -b:v 1M -c:a libvorbis -shortest", "VP8 + Vorbis WebM" },
    { "h264_mp3.mkv", "-f lavfi -i testsrc2=s=720x1280:r=30:d=4 -f lavfi -i sine=f=700:r=44100:d=4 -c:v libopenh264 -b:v 2M -c:a libmp3lame -b:a 128k -shortest", "H.264 + MP3 MKV" },
    { "h264_pcm.mov", "-f lavfi -i testsrc2=s=720x1280:r=30:d=4 -f lavfi -i sine=f=800:r=48000:d=4 -c:v libopenh264 -b:v 2M -c:a pcm_s16le -shortest", "H.264 + PCM s16le MOV" },
    { "tone_48k.wav", "-f lavfi -i sine=f=900:r=48000:d=3 -c:a pcm_s16le", "WAV PCM audio only" },
    { "av_sync_flash.mp4", "-f lavfi -i color=c=black:s=720x1280:r=30:d=6 -f lavfi -i aevalsrc='if(lt(mod(t\\,1)\\,0.05)\\,sin(2*PI*1000*t)\\,0)':s=48000:d=6 -vf drawbox=enable='lt(mod(t\\,1)\\,0.0334)':c=white:t=fill -c:v libopenh264 -b:v 2M -c:a aac -shortest", "A/V sync: white flash + 1 kHz beep every second" },
};
#define N_FIXTURES ((int)(sizeof fixtures / sizeof fixtures[0]))

static int make_fixtures(const char *ffmpeg, const char *dir) {
    mkdir_p(dir);
    int ok = 0;
    for (int i = 0; i < N_FIXTURES; i++) {
        char out[1024], cmd[4096];
        snprintf(out, sizeof out, "%s/%s", dir, fixtures[i].name);
        if (file_exists(out)) { ok++; continue; }
        char args[2048]; size_t o = 0;
        for (const char *q = fixtures[i].args; *q && o + 1 < sizeof args;) {
            if (!strncmp(q, "%DIR%", 5)) { o += (size_t)snprintf(args + o, sizeof args - o, "%s", dir); q += 5; }
            else args[o++] = *q++;
        }
        args[o] = 0;
        snprintf(cmd, sizeof cmd, "\"%s\" -hide_banner -loglevel error -y %s \"%s\"", ffmpeg, args, out);
#ifdef _WIN32
        char wrapped[4200]; snprintf(wrapped, sizeof wrapped, "\"%s\"", cmd);   /* cmd.exe quoting */
        int r = system(wrapped);
#else
        int r = system(cmd);
#endif
        if (r != 0 && strstr(fixtures[i].name, "av1")) {   /* SVT-AV1 missing/failing: libaom */
            snprintf(cmd, sizeof cmd, "\"%s\" -hide_banner -loglevel warning -y -f lavfi -i testsrc2=s=720x1280:r=30:d=4 -f lavfi -i sine=f=500:r=48000:d=4 -c:v libaom-av1 -cpu-used 8 -b:v 1500k -c:a libopus -shortest \"%s\"", ffmpeg, out);
#ifdef _WIN32
            snprintf(wrapped, sizeof wrapped, "\"%s\"", cmd); r = system(wrapped);
#else
            r = system(cmd);
#endif
        }
        if (r != 0 && strstr(fixtures[i].name, "hevc")) {
            /* HEVC encoder fallbacks (LGPL build has no x265): single-threaded kvazaar, then Media Foundation */
            static const char *alts[] = {
                "-f lavfi -i testsrc2=s=1080x1920:r=30:d=6 -f lavfi -i sine=f=550:r=48000:d=6 -c:v libkvazaar -kvazaar-params threads=0 -b:v 5M -c:a aac -shortest -tag:v hvc1",
                "-f lavfi -i testsrc2=s=1080x1920:r=30:d=6 -f lavfi -i sine=f=550:r=48000:d=6 -c:v hevc_mf -b:v 5M -c:a aac -shortest -tag:v hvc1" };
            for (int k = 0; r != 0 && k < 2; k++) {
                printf("FIXTURE %s retry encoder %d\n", fixtures[i].name, k + 1);
                fflush(stdout);
                snprintf(cmd, sizeof cmd, "\"%s\" -hide_banner -loglevel warning -y %s \"%s\"", ffmpeg, alts[k], out);
#ifdef _WIN32
                snprintf(wrapped, sizeof wrapped, "\"%s\"", cmd);
                r = system(wrapped);
#else
                r = system(cmd);
#endif
            }
            if (r != 0) remove(out);
        }
        printf("FIXTURE %s %s (%s)\n", fixtures[i].name, r == 0 ? "ok" : "FAILED", fixtures[i].desc);
        if (r == 0) ok++;
    }
    /* corrupt: first 40% of the H.264 file, then garbage */
    char src[1024], bad[1024];
    snprintf(src, sizeof src, "%s/%s", dir, fixtures[0].name); snprintf(bad, sizeof bad, "%s/corrupt_truncated.mp4", dir);
    FILE *a = fopen(src, "rb"), *b = fopen(bad, "wb");
    if (a && b) {
        fseek(a, 0, SEEK_END); long n = ftell(a); fseek(a, 0, SEEK_SET);
        char *buf = malloc((size_t)n);
        if (buf && fread(buf, 1, (size_t)n, a) == (size_t)n) {
            for (long k = n / 3; k < n / 3 + 4096 && k < n; k++) buf[k] = (char)(k * 31);
            fwrite(buf, 1, (size_t)(n * 4 / 10), b);
        }
        free(buf);
    }
    if (a) fclose(a);
    if (b) fclose(b);
    snprintf(bad, sizeof bad, "%s/not_media.mp4", dir);
    b = fopen(bad, "wb"); if (b) { fputs("this is not a media file\n", b); fclose(b); }
    return ok;
}

/* ------------------------------------------------------------ tests */

static void t_probe(const char *dir) {
    for (int i = 0; i < N_FIXTURES; i++) {
        char p[1024], id[128], js[4096], err[256];
        snprintf(p, sizeof p, "%s/%s", dir, fixtures[i].name);
        snprintf(id, sizeof id, "MEDIA-PROBE:%s", fixtures[i].name);
        if (!file_exists(p)) { result(id, "NOT_RUN", "fixture missing"); continue; }
        if (strstr(fixtures[i].name, ".wav")) {   /* audio-only container */
            bb_media_info ai; int ar = bb_media_probe(p, &ai, err, sizeof err);
            result(id, PASSFAIL(ar == 0 && !ai.has_video && ai.has_audio && ai.sample_rate == 48000), "wav: audio=%s %d Hz", ar == 0 ? ai.acodec : "?", ar == 0 ? ai.sample_rate : 0);
            continue;
        }
        bb_media_info mi;
        int r = bb_media_probe(p, &mi, err, sizeof err);
        if (r) { result(id, "FAIL", "%s %s", bb_err_name(r), err); continue; }
        bb_media_info_json(&mi, js, sizeof js);
        int ok = mi.has_video && mi.duration_us > 0;
        if (strstr(fixtures[i].name, "rot90")) ok = ok && mi.rotation == 90 && mi.display_w == 1080 && mi.display_h == 1920;
        if (strstr(fixtures[i].name, "vfr")) ok = ok && mi.vfr;
        if (strstr(fixtures[i].name, "1080x1920_30")) ok = ok && !mi.vfr && mi.display_w == 1080 && mi.display_h == 1920;
        if (strstr(fixtures[i].name, "hevc")) ok = ok && !strcmp(mi.vcodec, "hevc");
        if (strstr(fixtures[i].name, "2160")) ok = ok && mi.display_h == 3840;
        result(id, PASSFAIL(ok), "%s", js);
    }
    const char *bad[] = { "corrupt_truncated.mp4", "not_media.mp4", "does_not_exist.mp4" };
    for (int i = 0; i < 3; i++) {
        char p[1024], id[128], err[256] = ""; bb_media_info mi;
        snprintf(p, sizeof p, "%s/%s", dir, bad[i]); snprintf(id, sizeof id, "MEDIA-REJECT:%s", bad[i]);
        int r = bb_media_probe(p, &mi, err, sizeof err);
        if (r != BB_OK) { result(id, "PASS", "rejected %s: %s", bb_err_name(r), err); continue; }
        /* truncated file may still probe; then decoding must stop cleanly (no crash, explicit end) */
        char e2[256]; bb_decoder *d = bb_decoder_open(p, &(bb_decode_opts){ .max_width = 320 }, e2, sizeof e2);
        int frames = 0, rr = 0; bb_frame f;
        if (d) { while ((rr = bb_decoder_next(d, &f)) == 1) frames++; bb_decoder_close(d); }
        result(id, "PASS", "probed (header intact); decode ended cleanly after %d frames, last=%d", frames, rr);
    }
}

static void t_decode(const char *dir, const char *hwmode) {
    for (int i = 0; i < N_FIXTURES; i++) {
        char p[1024], id[128], err[256];
        snprintf(p, sizeof p, "%s/%s", dir, fixtures[i].name);
        snprintf(id, sizeof id, "MEDIA-DECODE-%s:%s", hwmode, fixtures[i].name);
        if (strstr(fixtures[i].name, ".wav")) continue;
        if (!file_exists(p)) { result(id, "NOT_RUN", "fixture missing"); continue; }
        bb_decode_opts o = { .hw = !strcmp(hwmode, "hw") ? BB_HW_AUTO : BB_HW_NONE, .max_width = 540, .max_height = 960, .apply_rotation = true };
        double t0 = now_s();
        bb_decoder *d = bb_decoder_open(p, &o, err, sizeof err);
        if (!d) { result(id, "FAIL", "open: %s", err); continue; }
        bb_frame f; int n = 0, r; int64_t last = -1; int nonmono = 0; int w = 0, h = 0;
        while ((r = bb_decoder_next(d, &f)) == 1) { if (f.pts_us <= last) nonmono++; last = f.pts_us; n++; w = f.width; h = f.height; }
        double dt = now_s() - t0;
        bb_media_info mi; bb_media_probe(p, &mi, err, sizeof err);
        double fps = n / (dt > 0 ? dt : 1e-9), rt = (mi.duration_us / 1e6) / (dt > 0 ? dt : 1e-9);
        int orient_ok = (mi.display_h > mi.display_w) == (h > w);
        int64_t hwf = 0, swf = 0; bb_decoder_frame_paths(d, &hwf, &swf);
        if (!strcmp(hwmode, "hw") && !strcmp(bb_decoder_hw(d), "none"))
            result(id, "NOT_RUN", "no usable hardware decoder on this machine (software path used): %d frames %.1f fps", n, fps);
        else if (!strcmp(hwmode, "hw") && hwf == 0)
            result(id, "NOT_RUN", "device %s opened but every frame fell back to software (hw_frames=0 sw_frames=%lld): %d frames %.1f fps",
                   bb_decoder_hw(d), (long long)swf, n, fps);
        else
            result(id, PASSFAIL(r == 0 && n > 0 && !nonmono && orient_ok), "hw=%s hw_frames=%lld sw_frames=%lld frames=%d %dx%d decode+scale %.1f fps (%.2fx realtime) nonmonotonic=%d",
                   bb_decoder_hw(d), (long long)hwf, (long long)swf, n, w, h, fps, rt, nonmono);
        bb_decoder_close(d);
    }
}

static void t_seek(const char *dir) {
    const char *names[] = { "h264_1080x1920_30.mp4", "hevc_1080x1920_30.mp4", "h264_vfr.mkv", "h264_mov_60.mov" };
    for (int i = 0; i < 4; i++) {
        char p[1024], id[128], err[256];
        snprintf(p, sizeof p, "%s/%s", dir, names[i]); snprintf(id, sizeof id, "MEDIA-SEEK:%s", names[i]);
        if (!file_exists(p)) { result(id, "NOT_RUN", "fixture missing"); continue; }
        bb_decoder *d = bb_decoder_open(p, &(bb_decode_opts){ .max_width = 270 }, err, sizeof err);
        if (!d) { result(id, "FAIL", "%s", err); continue; }
        /* ground truth: every frame pts by linear decode */
        int64_t pts[2048]; int n = 0; bb_frame f;
        while (n < 2048 && bb_decoder_next(d, &f) == 1) pts[n++] = f.pts_us;
        srand(1234 + i);
        int bad = 0, steps_bad = 0; double worst_ms = 0; double t0 = now_s(); int seeks = 25;
        for (int k = 0; k < seeks; k++) {
            int64_t t = (int64_t)((double)rand() / RAND_MAX * (double)pts[n - 1]);
            int expect = 0; while (expect + 1 < n && pts[expect + 1] <= t) expect++;
            bb_decoder_seek(d, t);
            if (bb_decoder_next(d, &f) != 1 || f.pts_us != pts[expect]) { bad++; double e = fabs((double)(f.pts_us - pts[expect])) / 1000; if (e > worst_ms) worst_ms = e; }
            /* frame stepping: the next 3 frames follow the ground-truth order */
            for (int s = 1; s <= 3 && expect + s < n; s++) if (bb_decoder_next(d, &f) != 1 || f.pts_us != pts[expect + s]) steps_bad++;
        }
        double ms = (now_s() - t0) * 1000 / seeks;
        result(id, PASSFAIL(bad == 0 && steps_bad == 0), "frames=%d seeks=%d exact_miss=%d worst_err=%.1fms step_errors=%d avg_seek+4frames=%.1fms", n, seeks, bad, worst_ms, steps_bad, ms);
        bb_decoder_close(d);
    }
}

static void t_audio(const char *dir, const char *out) {
    char p[1024], w[1024]; bb_job job; memset(&job, 0, sizeof job);
    snprintf(p, sizeof p, "%s/h264_1080x1920_30.mp4", dir); snprintf(w, sizeof w, "%s/extract16k.wav", out);
    if (!file_exists(p)) { result("MEDIA-AUDIO-EXTRACT", "NOT_RUN", "fixture missing"); return; }
    char before[65], after[65]; bb_sha256_file(p, before);
    double t0 = now_s();
    int r = bb_audio_extract_wav(p, w, 16000, &job);
    double dt = now_s() - t0;
    FILE *f = fopen(w, "rb"); long sz = 0; if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); fclose(f); }
    long expect = 44 + 16000L * 2 * 8;
    result("MEDIA-AUDIO-EXTRACT", PASSFAIL(r == 0 && labs(sz - expect) < 16000 * 2 / 10), "wav bytes=%ld expected~%ld in %.2fs", sz, expect, dt);
    float peaks[200];
    r = bb_audio_waveform(p, peaks, 200, &job);
    float mn = 1, mx = 0; for (int i = 5; i < 195; i++) { if (peaks[i] < mn) mn = peaks[i]; if (peaks[i] > mx) mx = peaks[i]; }
    result("MEDIA-WAVEFORM", PASSFAIL(r == 0 && mn > 0.05f && mx <= 1.0f), "200 buckets min=%.3f max=%.3f (steady sine expected flat)", mn, mx);
    /* sync fixture: beep onsets every 1 s must be at 0,1,2.. within 1 bucket (10 ms) */
    snprintf(p, sizeof p, "%s/av_sync_flash.mp4", dir);
    if (file_exists(p)) {
        float pk[600]; bb_audio_waveform(p, pk, 600, &job);
        int onsets = 0; double worst = 0;
        for (int i = 1; i < 600; i++) if (pk[i] > 0.2f && pk[i - 1] <= 0.2f) { double t = i * 0.01; double e = fabs(t - floor(t + 0.5)) * 1000; if (e > worst) worst = e; onsets++; }
        /* video side: flash frames found by decoding luminance */
        char err[256]; bb_decoder *d = bb_decoder_open(p, &(bb_decode_opts){ .max_width = 64 }, err, sizeof err);
        int flashes = 0; double vworst = 0; bb_frame fr; int prev = 0;
        while (d && bb_decoder_next(d, &fr) == 1) {
            int lum = fr.rgba[(fr.height / 2) * fr.stride + (fr.width / 2) * 4];
            int on = lum > 128;
            if (on && !prev) { double t = fr.pts_us / 1e6; double e = fabs(t - floor(t + 0.5)) * 1000; if (e > vworst) vworst = e; flashes++; }
            prev = on;
        }
        if (d) bb_decoder_close(d);
        result("MEDIA-AV-SYNC", PASSFAIL(onsets >= 5 && flashes >= 5 && worst <= 25 && vworst <= 34), "audio onsets=%d worst=%.0fms video flashes=%d worst=%.0fms (tolerance 25/34 ms, waveform 10 ms buckets)", onsets, worst, flashes, vworst);
    } else result("MEDIA-AV-SYNC", "NOT_RUN", "fixture missing");
    /* every fixture's audio track through the decoders of this build (envelope must be non-silent) */
    for (int i = 0; i < N_FIXTURES; i++) {
        char fp[1024], id[128]; snprintf(fp, sizeof fp, "%s/%s", dir, fixtures[i].name); snprintf(id, sizeof id, "MEDIA-AUDIO-DECODE:%s", fixtures[i].name);
        if (!file_exists(fp)) { result(id, "NOT_RUN", "fixture missing"); continue; }
        bb_media_info mi; char e[256]; if (bb_media_probe(fp, &mi, e, sizeof e) || !mi.has_audio) continue;
        float pk[50]; int r2 = bb_audio_waveform(fp, pk, 50, &job);
        float mx = 0; for (int k = 0; k < 50; k++) if (pk[k] > mx) mx = pk[k];
        result(id, PASSFAIL(r2 == 0 && mx > 0.05f), "codec=%s %d Hz ch=%d peak=%.3f", mi.acodec, mi.sample_rate, mi.channels, mx);
    }
    bb_sha256_file(snprintf(p, sizeof p, "%s/h264_1080x1920_30.mp4", dir) ? p : p, after);
    result("MEDIA-ORIGINAL-UNCHANGED:audio", PASSFAIL(!strcmp(before, after)), "sha256 %s", after);
}

typedef struct export_thread { bb_render_desc d; bb_job job; bb_render_result res; int ret; } export_thread;
#ifdef _WIN32
static DWORD WINAPI export_run(LPVOID u) { export_thread *e = u; e->ret = bb_render_export(&e->d, &e->job, &e->res); return 0; }
#else
static void *export_run(void *u) { export_thread *e = u; e->ret = bb_render_export(&e->d, &e->job, &e->res); return NULL; }
#endif

static void sample_words(bb_subs *s, int W, int H) {
    memset(s, 0, sizeof *s);
    s->canvas_w = W; s->canvas_h = H;
    const char *words[] = { "سلام", "به", "Blueberry", "خوش", "آمدید.", "امروز", "می‌خواهیم", "زیرنویس", "فارسی", "را", "با", "Reels", "تست", "کنیم.",
                            "ساعت", "۱۸:۳۰", "و", "50٪", "تخفیف!" };
    int n = (int)(sizeof words / sizeof words[0]);
    int64_t t = 300000;
    for (int i = 0; i < n; i++) {
        bb_word *w = &s->words[s->word_count++];
        snprintf(w->text, sizeof w->text, "%s", words[i]);
        int64_t d = 220000 + (int64_t)strlen(words[i]) * 12000;
        w->start_us = t; w->end_us = t + d; w->confidence = 0.9f; w->emphasis = (i == 2 || i == 11);
        t += d + 40000;
    }
    bb_subs_reflow(s, 5, 2500, 600);
}

static void t_export(const char *dir, const char *out, const char *fonts) {
    bb_hwcaps caps; bb_hwcaps_probe(&caps);
    result("MEDIA-HWCAPS", caps.selected_encoder[0] ? "PASS" : "FAIL", "hw_devices=[%s] encoders_ok=[%s] failed=[%s] selected=%s",
           caps.hw_decoders, caps.encoders_ok, caps.encoders_failed, caps.selected_encoder);
    int hw = strstr(caps.encoders_ok, "nvenc") || strstr(caps.encoders_ok, "amf") || strstr(caps.encoders_ok, "qsv");
    result("MEDIA-HW-ENCODE", hw ? "PASS" : "NOT_RUN", hw ? "hardware H.264 encoder usable: %s" : "no hardware encoder usable on this machine (expected on CI VMs); CPU fallback=%s",
           hw ? caps.encoders_ok : caps.selected_encoder);
    char src[1024], dst[1024], ass[1024], before[65], after[65];
    snprintf(src, sizeof src, "%s/h264_1080x1920_30.mp4", dir);
    if (!file_exists(src)) { result("MEDIA-EXPORT", "NOT_RUN", "fixture missing"); return; }
    bb_sha256_file(src, before);
    /* subtitles for each animated preset -> burned-in export + golden frames */
    for (int a = 0; a < BB_ANIM_COUNT; a++) {
        bb_subs *s = malloc(sizeof *s); sample_words(s, 1080, 1920);
        bb_sub_style st; bb_sub_preset((bb_anim)a, &st, 1080, 1920);
        snprintf(ass, sizeof ass, "%s/style_%s.ass", out, bb_anim_name((bb_anim)a));
        bb_subs_write_ass(s, &st, ass);
        if (a == 0) { char srt[1024]; snprintf(srt, sizeof srt, "%s/sample.srt", out); bb_subs_write_srt(s, srt);
            bb_subs *rt = malloc(sizeof *rt); int nc = bb_subs_load_srt(rt, srt);
            int ok = nc == s->cue_count; for (int c = 0; ok && c < nc; c++) ok = rt->cues[c].start_us / 1000 == s->cues[c].start_us / 1000 && rt->cues[c].end_us / 1000 == s->cues[c].end_us / 1000;
            char t1[512], t2[512]; if (ok) { bb_subs_cue_text(s, 1, t1, sizeof t1); bb_subs_cue_text(rt, 1, t2, sizeof t2); ok = !strcmp(t1, t2); }
            result("SUB-SRT-ROUNDTRIP", PASSFAIL(ok), "%d cues, UTF-8 text + ms timing preserved", nc); free(rt); }
        snprintf(dst, sizeof dst, "%s/burn_%s.mp4", out, bb_anim_name((bb_anim)a));
        bb_render_desc d = { .src = src, .dst = dst, .ass_path = ass, .fonts_dir = fonts, .out_w = 1080, .out_h = 1920 };
        bb_job job; memset(&job, 0, sizeof job); bb_render_result res;
        double t0 = now_s();
        int r = bb_render_export(&d, &job, &res);
        double dt = now_s() - t0;
        char id[64]; snprintf(id, sizeof id, "SUB-BURN-EXPORT:%s", bb_anim_name((bb_anim)a));
        result(id, PASSFAIL(r == 0), "%s enc=%s frames=%lld %.1f fps wall=%.1fs bytes=%lld %s", bb_err_name(r), res.encoder, (long long)res.frames,
               res.frames / (dt > 0 ? dt : 1), dt, (long long)res.out_bytes, job.error);
        if (r == 0) {
            char mf[1024]; snprintf(mf, sizeof mf, "%s/burn_%s.manifest.json", out, bb_anim_name((bb_anim)a));
            FILE *m = fopen(mf, "wb"); if (m) { fputs(res.manifest_json, m); fclose(m); }
            /* golden frames: preview graph vs decoded export at the middle of 3 cues */
            double worst = 99, worst_roi = 99;
            for (int c = 0; c < s->cue_count && c < 3; c++) {
                int64_t t = (s->cues[c].start_us + s->cues[c].end_us) / 2;
                t = t / 33333 * 33333 + 1000;   /* inside a frame interval */
                uint8_t *pv = NULL, *ex = NULL; int pw, ph, ew, eh;
                if (bb_render_preview_frame(&d, t, &pv, &pw, &ph) || bb_decode_frame_at(dst, t, &ex, &ew, &eh) || pw != ew || ph != eh) { worst = -1; bb_free(pv); bb_free(ex); break; }
                double full = bb_psnr_rgba(pv, ex, pw, ph, 0, 0, 0, 0);
                double roi = bb_psnr_rgba(pv, ex, pw, ph, 0, ph / 3, pw, ph);   /* subtitle band */
                if (full < worst) worst = full;
                if (roi < worst_roi) worst_roi = roi;
                char png[1024];
                snprintf(png, sizeof png, "%s/golden_%s_cue%d_preview.png", out, bb_anim_name((bb_anim)a), c); bb_write_png_rgba(png, pv, pw, ph);
                snprintf(png, sizeof png, "%s/golden_%s_cue%d_export.png", out, bb_anim_name((bb_anim)a), c); bb_write_png_rgba(png, ex, ew, eh);
                bb_free(pv); bb_free(ex);
            }
            snprintf(id, sizeof id, "SUB-GOLDEN:%s", bb_anim_name((bb_anim)a));
            /* tolerance: H.264 at 6 Mbps of the same frame; 30 dB full-frame / 28 dB subtitle band */
            result(id, PASSFAIL(worst >= 30 && worst_roi >= 28), "preview-vs-export PSNR worst full=%.2f dB subtitle-band=%.2f dB (tolerance 30/28)", worst, worst_roi);
        }
        free(s);
    }
    /* persistent preview pipeline (what the app uses for playback/scrubbing) == one-shot preview graph */
    {
        bb_render_desc d = { .src = src, .ass_path = ass, .fonts_dir = fonts, .out_w = 1080, .out_h = 1920 };
        char e[256]; bb_preview *pv = bb_preview_open(&d, e, sizeof e);
        if (!pv) result("SUB-PREVIEW-PIPELINE", "FAIL", "%s", e);
        else {
            int64_t ts[] = { 1501000, 1534000, 1567000, 4001000, 700000, 6200000, 2300000 };   /* sequential, then jumps back/forward */
            double worst = 99;
            for (int k = 0; k < 7; k++) {
                const uint8_t *a; int aw, ah; uint8_t *b = NULL; int bw, bh;
                if (bb_preview_frame_at(pv, ts[k], &a, &aw, &ah) || bb_render_preview_frame(&d, ts[k], &b, &bw, &bh) || aw != bw || ah != bh) { worst = -1; bb_free(b); break; }
                double q = bb_psnr_rgba(a, b, aw, ah, 0, 0, 0, 0); if (q < worst) worst = q;
                bb_free(b);
            }
            bb_preview_close(pv);
            /* playback rate at the app's preview size */
            bb_render_desc d2 = d; d2.out_w = 540; d2.out_h = 960;
            pv = bb_preview_open(&d2, e, sizeof e);
            double t0 = now_s(); int n = 0;
            for (int64_t t = 0; pv && t < 6000000; t += 33333, n++) { const uint8_t *a; int aw, ah; if (bb_preview_frame_at(pv, t, &a, &aw, &ah)) break; }
            double fps = n / (now_s() - t0);
            bb_preview_close(pv);
            result("SUB-PREVIEW-PIPELINE", PASSFAIL(worst >= 99), "persistent pipeline vs one-shot graph identical (min PSNR %.1f) across sequential + seek; 540x960 playback with subtitles %.1f fps", worst, fps);
        }
    }
    /* Phase 01R-C: preview frame identity (no re-render / re-upload of an unchanged frame) */
    {
        bb_render_desc d = { .src = src, .ass_path = ass, .fonts_dir = fonts, .out_w = 540, .out_h = 960 };
        char e[256]; bb_preview *pv = bb_preview_open(&d, e, sizeof e);
        if (!pv) result("SUB-PREVIEW-IDENTITY", "FAIL", "%s", e);
        else {
            const uint8_t *a; int aw, ah; bb_preview_stats s0, s1, s2, s3;
            int ok = bb_preview_frame_at(pv, 1501000, &a, &aw, &ah) == 0; bb_preview_get_stats(pv, &s0);
            for (int k = 0; k < 50 && ok; k++) ok = bb_preview_frame_at(pv, 1501000 + k * 100, &a, &aw, &ah) == 0;   /* paused / same frame interval */
            bb_preview_get_stats(pv, &s1);
            ok = ok && bb_preview_frame_at(pv, 1534000, &a, &aw, &ah) == 0; bb_preview_get_stats(pv, &s2);     /* next frame */
            ok = ok && bb_preview_frame_at(pv, 1534500, &a, &aw, &ah) == 0; bb_preview_get_stats(pv, &s3);
            int same = s1.serial == s0.serial && s1.decoded_frames == s0.decoded_frames && s1.rendered_frames == s0.rendered_frames;
            int next = s2.serial != s1.serial && s2.shown_pts_us > s1.shown_pts_us && s2.rendered_frames == s1.rendered_frames + 1;
            int lookahead = s2.next_pts_us > s2.shown_pts_us && s3.serial == s2.serial;
            result("SUB-PREVIEW-IDENTITY", PASSFAIL(ok && same && next && lookahead),
                   "51 requests in one frame interval: serial %llu->%llu decoded %lld->%lld rendered %lld->%lld; next frame: serial changed=%d pts %lld->%lld rendered +%lld; next_pts=%lld",
                   (unsigned long long)s0.serial, (unsigned long long)s1.serial, (long long)s0.decoded_frames, (long long)s1.decoded_frames,
                   (long long)s0.rendered_frames, (long long)s1.rendered_frames, s2.serial != s1.serial, (long long)s1.shown_pts_us, (long long)s2.shown_pts_us,
                   (long long)(s2.rendered_frames - s1.rendered_frames), (long long)s2.next_pts_us);
            bb_preview_close(pv);
            /* a re-opened pipeline (style / source revision) never reuses an image id */
            pv = bb_preview_open(&d, e, sizeof e);
            if (pv && bb_preview_frame_at(pv, 1501000, &a, &aw, &ah) == 0) { bb_preview_stats s4; bb_preview_get_stats(pv, &s4);
                result("SUB-PREVIEW-REOPEN-NEW-ID", PASSFAIL(s4.serial != s0.serial && s4.serial != s3.serial), "serial after reopen %llu (before %llu)", (unsigned long long)s4.serial, (unsigned long long)s3.serial); }
            else result("SUB-PREVIEW-REOPEN-NEW-ID", "FAIL", "reopen failed");
            bb_preview_close(pv);
        }
    }
    /* Phase 01R-C: export encoder selection is probed once per process */
    {
        double t0 = now_s(); char why[512]; const char *e1 = bb_select_encoder(why, sizeof why); double t1 = now_s(); const char *e2 = bb_select_encoder(NULL, 0); double t2 = now_s();
        result("MEDIA-ENCODER-SELECT-CACHED", PASSFAIL(e1[0] && !strcmp(e1, e2) && (t2 - t1) < 0.005), "selected=%s first=%.1fms second=%.3fms skipped=[%s]", e1, (t1 - t0) * 1000, (t2 - t1) * 1000, why);
    }
    /* Phase 01R-C: hardware decode through the real export graph (downloaded frames), vs software */
    {
        char d1[1024], d2[1024]; snprintf(d1, sizeof d1, "%s/hwdec.mp4", out); snprintf(d2, sizeof d2, "%s/swdec.mp4", out);
        bb_render_desc dh = { .src = src, .dst = d1, .ass_path = ass, .fonts_dir = fonts, .out_w = 1080, .out_h = 1920, .out_us = 3000000, .hw_decode = BB_HW_AUTO };
        bb_render_desc ds = dh; ds.dst = d2; ds.hw_decode = BB_HW_NONE;
        bb_job j1, j2; memset(&j1, 0, sizeof j1); memset(&j2, 0, sizeof j2); bb_render_result r1, r2;
        int a1 = bb_render_export(&dh, &j1, &r1), a2 = bb_render_export(&ds, &j2, &r2);
        if (a1 || a2) result("MEDIA-HWDEC-EXPORT", "FAIL", "hw=%s sw=%s %s %s", bb_err_name(a1), bb_err_name(a2), j1.error, j2.error);
        else if (r1.hw_frames == 0) result("MEDIA-HWDEC-EXPORT", "NOT_RUN", "no hardware-decoded frames on this machine (device=%s, sw_frames=%lld): software fallback exported OK", r1.hw_decode, (long long)r1.sw_frames);
        else {
            double worst = 99;
            for (int k = 0; k < 3; k++) { uint8_t *x = NULL, *y = NULL; int xw, xh, yw, yh; int64_t t = 500000 + k * 1000000;
                if (bb_decode_frame_at(d1, t, &x, &xw, &xh) || bb_decode_frame_at(d2, t, &y, &yw, &yh) || xw != yw || xh != yh) worst = -1;
                else { double q = bb_psnr_rgba(x, y, xw, xh, 0, 0, 0, 0); if (q < worst) worst = q; }
                bb_free(x); bb_free(y); }
            result("MEDIA-HWDEC-EXPORT", PASSFAIL(worst >= 35), "hw_frames=%lld sw_frames=%lld device=%s; hw-vs-sw decoded export PSNR worst %.2f dB (tolerance 35)", (long long)r1.hw_frames, (long long)r1.sw_frames, r1.hw_decode, worst);
        }
    }
    /* rotation + 4K + HEVC + VFR sources through the same graph (no subtitles) */
    const char *srcs[] = { "h264_1920x1080_rot90.mp4", "hevc_1080x1920_30.mp4", "h264_vfr.mkv", "h264_2160x3840_30.mp4", "vp9_720x1280.webm",
                           "av1_720x1280.mkv", "vp8_640x360.webm", "h264_mp3.mkv", "h264_pcm.mov" };
    for (int i = 0; i < 9; i++) {
        char p[1024], id[128]; snprintf(p, sizeof p, "%s/%s", dir, srcs[i]); snprintf(id, sizeof id, "MEDIA-EXPORT:%s", srcs[i]);
        if (!file_exists(p)) { result(id, "NOT_RUN", "fixture missing"); continue; }
        snprintf(dst, sizeof dst, "%s/export_%d.mp4", out, i);
        int is4k = strstr(srcs[i], "2160") != NULL;
        bb_render_desc d = { .src = p, .dst = dst, .out_w = is4k ? 2160 : 1080, .out_h = is4k ? 3840 : 1920, .fit_pad = true };
        bb_job job; memset(&job, 0, sizeof job); bb_render_result res;
        double t0 = now_s(); int r = bb_render_export(&d, &job, &res); double dt = now_s() - t0;
        bb_media_info in, o; char e[256]; bb_media_probe(p, &in, e, sizeof e);
        int ok = r == 0 && bb_media_probe(dst, &o, e, sizeof e) == 0 && o.display_w == d.out_w && o.display_h == d.out_h &&
                 llabs(o.duration_us - in.duration_us) < 150000;
        result(id, PASSFAIL(ok), "%s enc=%s %dx%d frames=%lld %.1f fps dur in=%.3fs out=%.3fs %s", bb_err_name(r), res.encoder, d.out_w, d.out_h,
               (long long)res.frames, res.frames / (dt > 0 ? dt : 1), in.duration_us / 1e6, r == 0 ? o.duration_us / 1e6 : 0, job.error);
    }
    /* proxy preview: 540x960 low-bitrate proxy, linked by source hash in manifest */
    snprintf(dst, sizeof dst, "%s/proxy_540.mp4", out);
    { bb_render_desc d = { .src = src, .dst = dst, .out_w = 540, .out_h = 960, .bitrate_kbps = 1200 };
      bb_job job; memset(&job, 0, sizeof job); bb_render_result res; double t0 = now_s(); int r = bb_render_export(&d, &job, &res); double dt = now_s() - t0;
      result("MEDIA-PROXY", PASSFAIL(r == 0 && strstr(res.manifest_json, before)), "540x960 @1.2Mbps %.1f fps, bytes=%lld, manifest links source sha256", res.frames / (dt > 0 ? dt : 1), (long long)res.out_bytes); }
    /* bounded trim */
    snprintf(dst, sizeof dst, "%s/trim.mp4", out);
    { bb_render_desc d = { .src = src, .dst = dst, .out_w = 1080, .out_h = 1920, .in_us = 2000000, .out_us = 5000000 };
      bb_job job; memset(&job, 0, sizeof job); bb_render_result res; int r = bb_render_export(&d, &job, &res);
      bb_media_info o; char e[256]; int ok = r == 0 && bb_media_probe(dst, &o, e, sizeof e) == 0 && llabs(o.duration_us - 3000000) < 100000;
      result("MEDIA-TRIM", PASSFAIL(ok), "in=2.0s out=5.0s -> %.3fs frames=%lld", r == 0 ? o.duration_us / 1e6 : 0, (long long)res.frames); }
    /* cancellation */
    {
        export_thread *e = calloc(1, sizeof *e);
        snprintf(dst, sizeof dst, "%s/cancelled.mp4", out);
        e->d = (bb_render_desc){ .src = src, .dst = dst, .ass_path = ass, .fonts_dir = fonts, .out_w = 1080, .out_h = 1920 };
#ifdef _WIN32
        HANDLE th = CreateThread(NULL, 0, export_run, e, 0, NULL);
        while (e->job.progress < 0.3f && WaitForSingleObject(th, 5) == WAIT_TIMEOUT) {}
        e->job.cancel = 1; WaitForSingleObject(th, INFINITE); CloseHandle(th);
#else
        pthread_t th; pthread_create(&th, NULL, export_run, e);
        for (int k = 0; k < 20000 && e->job.progress < 0.3f; k++) sleep_ms(5);
        e->job.cancel = 1; pthread_join(th, NULL);
#endif
        char part[1100]; snprintf(part, sizeof part, "%s.part.mp4", dst);
        result("MEDIA-CANCEL", PASSFAIL(e->ret == BB_ERR_CANCELLED && !file_exists(dst) && !file_exists(part)),
               "ret=%s at progress=%.2f, no output and no temp left", bb_err_name(e->ret), e->job.progress);
        free(e);
    }
    /* disk full mid-write (byte quota shim) and preflight */
    {
        snprintf(dst, sizeof dst, "%s/diskfull.mp4", out);
        bb_render_desc d = { .src = src, .dst = dst, .out_w = 1080, .out_h = 1920 };
        bb_job job; memset(&job, 0, sizeof job); job.out_bytes_limit = 1500000;
        int r = bb_render_export(&d, &job, NULL);
        char part[1100]; snprintf(part, sizeof part, "%s.part.mp4", dst);
        result("MEDIA-DISK-FULL", PASSFAIL(r == BB_ERR_DISK_FULL && !file_exists(dst) && !file_exists(part)), "ret=%s '%s'; partial output removed", bb_err_name(r), job.error);
        memset(&job, 0, sizeof job); job.out_bytes_limit = 100000;
        char w[1024]; snprintf(w, sizeof w, "%s/diskfull.wav", out);
        r = bb_audio_extract_wav(src, w, 16000, &job);
        result("MEDIA-DISK-FULL-AUDIO", PASSFAIL(r == BB_ERR_DISK_FULL && !file_exists(w)), "ret=%s", bb_err_name(r));
        int64_t free_b = bb_disk_free_bytes(out);
        result("MEDIA-DISK-PREFLIGHT", PASSFAIL(free_b > 0), "free bytes in output dir=%lld (preflight estimate = bitrate x duration x 1.25)", (long long)free_b);
    }
    /* corrupt input export fails cleanly */
    {
        char bad[1024]; snprintf(bad, sizeof bad, "%s/not_media.mp4", dir); snprintf(dst, sizeof dst, "%s/from_bad.mp4", out);
        bb_render_desc d = { .src = bad, .dst = dst };
        bb_job job; memset(&job, 0, sizeof job);
        int r = bb_render_export(&d, &job, NULL);
        result("MEDIA-EXPORT-CORRUPT-INPUT", PASSFAIL(r != 0 && !file_exists(dst)), "ret=%s %s", bb_err_name(r), job.error);
    }
    bb_sha256_file(src, after);
    result("MEDIA-ORIGINAL-UNCHANGED:export", PASSFAIL(!strcmp(before, after)), "source sha256 before=%.16s.. after=%.16s..", before, after);
}

/* Visual word order: each word is highlighted pure green in turn, rendered through the export
 * graph, and its x-centroid measured. RTL sentences must give strictly decreasing x. */
static double green_centroid(const uint8_t *px, int w, int h) {
    double sx = 0; long n = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const uint8_t *p = px + ((size_t)y * w + x) * 4; if (p[1] > 200 && p[0] < 80 && p[2] < 80) { sx += x; n++; } }
    return n > 50 ? sx / n : -1;
}
static void t_bidi(const char *dir, const char *out, const char *fonts) {
    char src[1024]; snprintf(src, sizeof src, "%s/av_sync_flash.mp4", dir);
    if (!file_exists(src)) { result("SUB-BIDI-ORDER", "NOT_RUN", "fixture missing"); return; }
    struct { const char *id; const char *words[8]; int n; int rtl; } cases[] = {
        { "fa", { "امروز", "می‌خواهیم", "زیرنویس", "فارسی", "را" }, 5, 1 },
        { "mixed", { "سلام", "به", "Blueberry", "خوش", "آمدید." }, 5, 1 },
        { "numbers", { "ساعت", "۱۸:۳۰", "و", "50٪", "تخفیف!" }, 5, 1 },
        { "en", { "Hello", "from", "Blueberry", "today" }, 4, 0 },
        { "en-with-fa", { "Reels", "about", "زیرنویس", "fast" }, 4, 0 },
    };
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        double xs[8]; int ok = 1; char det[256] = ""; size_t o = 0;
        for (int i = 0; i < cases[c].n; i++) {
            bb_subs *s = calloc(1, sizeof *s); s->canvas_w = 1080; s->canvas_h = 1920;
            for (int k = 0; k < cases[c].n; k++) { bb_word *w = &s->words[s->word_count++]; snprintf(w->text, sizeof w->text, "%s", cases[c].words[k]); w->start_us = 0; w->end_us = 5000000; w->emphasis = k == i; }
            bb_subs_reflow(s, 16, 10000, 10000);
            bb_sub_style st; bb_sub_preset(BB_ANIM_STATIC, &st, 1080, 1920); st.box = false; st.highlight = 0x0000FF00; st.primary = 0x00FFFFFF; st.shadow = 0;
            char ass[1024]; snprintf(ass, sizeof ass, "%s/bidi_%s_%d.ass", out, cases[c].id, i);
            bb_subs_write_ass(s, &st, ass); free(s);
            bb_render_desc d = { .src = src, .ass_path = ass, .fonts_dir = fonts, .out_w = 1080, .out_h = 1920 };
            uint8_t *px = NULL; int w, h;
            xs[i] = bb_render_preview_frame(&d, 500000, &px, &w, &h) == 0 ? green_centroid(px, w, h) : -1;
            if (i == 0 && px) { char png[1024]; snprintf(png, sizeof png, "%s/bidi_%s.png", out, cases[c].id); bb_write_png_rgba(png, px, w, h); }
            bb_free(px);
            o += (size_t)snprintf(det + o, sizeof det - o, "%s%.0f", i ? "," : "", xs[i]);
            if (xs[i] < 0) ok = 0;
            if (i > 0 && ok) ok = cases[c].rtl ? xs[i] < xs[i - 1] : xs[i] > xs[i - 1];
        }
        char id[64]; snprintf(id, sizeof id, "SUB-BIDI-ORDER:%s", cases[c].id);
        result(id, PASSFAIL(ok), "%s base; word x-centroids in logical order = [%s]", cases[c].rtl ? "RTL" : "LTR", det);
    }
}

/* ------------------------------------------------------------ store crash test */

static int store_writer(const char *db, const char *acks) {
    bb_store *s; char err[256];
    if (bb_store_open(db, &s, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 2; }
    bb_store_add_asset(s, "asset-1", "fixtures/h264_1080x1920_30.mp4", 1, "0", "{}");
    FILE *a = fopen(acks, "ab");
    char body[4096];
    for (long i = 0;; i++) {
        int n = snprintf(body, sizeof body, "{\"transcript\":\"rev %ld\",\"words\":[", i);
        for (int k = 0; k < 40 && n < (int)sizeof body - 64; k++) n += snprintf(body + n, sizeof body - n, "%s{\"w\":\"واژه%d\",\"s\":%ld}", k ? "," : "", k, i * 1000 + k);
        snprintf(body + n, sizeof body - n, "]}");
        int64_t id = bb_store_commit(s, "asset-1", "transcript", body);
        if (id > 0 && a) { fprintf(a, "%lld\n", (long long)id); fflush(a); }
    }
}

static void t_store(const char *self, const char *out) {
    char db[1024], acks[1024]; snprintf(db, sizeof db, "%s/project.bbdb", out); snprintf(acks, sizeof acks, "%s/acks.txt", out);
    remove(db); remove(acks);
    char w[1100]; snprintf(w, sizeof w, "%s-wal", db); remove(w); snprintf(w, sizeof w, "%s-shm", db); remove(w);
    int rounds = 12, bad_rounds = 0; long long max_ack = 0; int64_t revs = 0;
    for (int r = 0; r < rounds; r++) {
#ifdef _WIN32
        char cmd[3000]; snprintf(cmd, sizeof cmd, "\"%s\" store-writer \"%s\" \"%s\"", self, db, acks);
        STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
        if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { result("STORE-CRASH", "FAIL", "spawn failed"); return; }
        sleep_ms(150 + (r * 97) % 400);
        TerminateProcess(pi.hProcess, 9); WaitForSingleObject(pi.hProcess, INFINITE); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
#else
        pid_t pid = fork();
        if (pid == 0) { execl(self, self, "store-writer", db, acks, (char *)NULL); _exit(127); }
        sleep_ms(150 + (r * 97) % 400);
        kill(pid, SIGKILL); waitpid(pid, NULL, 0);
#endif
        FILE *a = fopen(acks, "rb"); char line[64];
        if (a) { while (fgets(line, sizeof line, a)) { long long v = atoll(line); if (v > max_ack) max_ack = v; } fclose(a); }
        bb_store *s; char err[256];
        int ro = bb_store_open(db, &s, err, sizeof err);
        if (ro) { bad_rounds++; continue; }
        int64_t head = 0; char *body = NULL;
        int bad = bb_store_verify(s, &revs);
        bb_store_head(s, "asset-1", "transcript", &head, &body);
        if (bad || head < max_ack) bad_rounds++;
        free(body); bb_store_close(s);
    }
    result("STORE-CRASH-RECOVERY", PASSFAIL(bad_rounds == 0 && revs > 0), "%d forced kills (SIGKILL/TerminateProcess) mid-commit: integrity ok, %lld revisions, every acknowledged commit (max %lld) present, bad rounds=%d",
           rounds, (long long)revs, max_ack, bad_rounds);
    /* a corrupted file is refused, not overwritten */
    char cp[1024]; snprintf(cp, sizeof cp, "%s/corrupt.bbdb", out);
    { bb_store *s; char err[256]; if (!bb_store_open(db, &s, err, sizeof err)) { bb_store_backup(s, cp); bb_store_close(s); } }
    FILE *f = fopen(cp, "r+b");
    /* damage 2 KiB in the middle of the file, where revision pages live (bytes in a page's unused
     * gap would be harmless and are not what this test is about) */
    if (f) { fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, (sz / 2) & ~4095L, SEEK_SET); fseek(f, 1024, SEEK_CUR); for (int i = 0; i < 2048; i++) fputc(0xA5, f); fclose(f); }
    char hb[65], ha[65]; bb_sha256_file(cp, hb);
    bb_store *s2; char err[256];
    int r = bb_store_open(cp, &s2, err, sizeof err);
    if (r == 0) bb_store_close(s2);
    bb_sha256_file(cp, ha);
    result("STORE-CORRUPT-REFUSED", PASSFAIL(r == BB_STORE_CORRUPT && !strcmp(ha, hb)), "open=%d (%s); corrupt file left byte-identical for recovery", r, err);
}

/* ------------------------------------------------------------ main */

static void usage(void) {
    puts("bbmedia probe FILE | caps | decode FILE [hw|none] | extract-audio FILE OUT.wav | waveform FILE N\n"
         "        subs WORDS.tsv W H static|highlight|pop|rise OUT.ass [OUT.srt]\n"
         "        export SRC DST [--ass F --fonts DIR --size WxH --enc NAME --in MS --out MS --bitrate KBPS --pad]\n"
         "        frame FILE MS OUT.png | preview SRC ASS FONTS MS W H OUT.png | sha256 FILE\n"
         "        make-fixtures FFMPEG DIR | selftest FIXTURES_DIR OUT_DIR FONTS_DIR [quick]\n"
         "        psnr-video A.mp4 B.mp4 MS... | hwdiag [VIDEO [FONTS_DIR [TMP_DIR]]]");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *c = argv[1];
    av_log_set_level(getenv("BB_VERBOSE") ? AV_LOG_INFO : AV_LOG_ERROR);
    if (!strcmp(c, "probe") && argc > 2) { bb_media_info mi; char e[256], js[4096]; int r = bb_media_probe(argv[2], &mi, e, sizeof e); if (r) { fprintf(stderr, "%s: %s\n", bb_err_name(r), e); return 1; } bb_media_info_json(&mi, js, sizeof js); puts(js); return 0; }
    if (!strcmp(c, "caps")) { bb_hwcaps k; bb_hwcaps_probe(&k); printf("{\"hw_devices\":\"%s\",\"encoders_ok\":\"%s\",\"encoders_failed\":\"%s\",\"selected\":\"%s\"}\n", k.hw_decoders, k.encoders_ok, k.encoders_failed, k.selected_encoder); return 0; }
    if (!strcmp(c, "sha256") && argc > 2) { char h[65]; if (bb_sha256_file(argv[2], h)) return 1; printf("%s  %s\n", h, argv[2]); return 0; }
    if (!strcmp(c, "store-writer") && argc > 3) return store_writer(argv[2], argv[3]);
    if (!strcmp(c, "make-fixtures") && argc > 3) return make_fixtures(argv[2], argv[3]) == N_FIXTURES ? 0 : 1;
    if (!strcmp(c, "extract-audio") && argc > 3) { bb_job j; memset(&j, 0, sizeof j); int r = bb_audio_extract_wav(argv[2], argv[3], 16000, &j); if (r) fprintf(stderr, "%s %s\n", bb_err_name(r), j.error); return r ? 1 : 0; }
    if (!strcmp(c, "waveform") && argc > 3) { int n = atoi(argv[3]); float *p = calloc((size_t)n, sizeof *p); bb_job j; memset(&j, 0, sizeof j); int r = bb_audio_waveform(argv[2], p, n, &j); for (int i = 0; i < n && !r; i++) printf("%.4f\n", p[i]); free(p); return r ? 1 : 0; }
    if (!strcmp(c, "decode") && argc > 2) {
        char e[256]; bb_decode_opts o = { .hw = argc > 3 && !strcmp(argv[3], "hw") ? BB_HW_AUTO : BB_HW_NONE, .apply_rotation = true };
        double t0 = now_s(); bb_decoder *d = bb_decoder_open(argv[2], &o, e, sizeof e); if (!d) { fprintf(stderr, "%s\n", e); return 1; }
        bb_frame f; int n = 0; while (bb_decoder_next(d, &f) == 1) n++;
        double dt = now_s() - t0;
        printf("{\"hw\":\"%s\",\"frames\":%d,\"seconds\":%.3f,\"fps\":%.2f,\"peak_rss_mb\":%.1f}\n", bb_decoder_hw(d), n, dt, n / dt, peak_rss_mb());
        bb_decoder_close(d); return 0;
    }
    if (!strcmp(c, "psnr-video") && argc > 4) {   /* PSNR of the frames displayed at each ms in two same-size videos */
        printf("{\"a\":\"%s\",\"b\":\"%s\",\"frames\":[", argv[2], argv[3]);
        double worst = 99; int bad = 0;
        for (int i = 4; i < argc; i++) {
            uint8_t *a = NULL, *b = NULL; int aw = 0, ah = 0, bw = 0, bh = 0; double q = -1;
            if (bb_decode_frame_at(argv[2], atoll(argv[i]) * 1000, &a, &aw, &ah) == 0 && bb_decode_frame_at(argv[3], atoll(argv[i]) * 1000, &b, &bw, &bh) == 0 && aw == bw && ah == bh)
                q = bb_psnr_rgba(a, b, aw, ah, 0, 0, 0, 0);
            else bad++;
            if (q < worst) worst = q;
            printf("%s{\"ms\":%s,\"psnr_db\":%.2f}", i > 4 ? "," : "", argv[i], q);
            bb_free(a); bb_free(b);
        }
        printf("],\"worst_db\":%.2f}\n", worst);
        return bad ? 1 : 0;
    }
    if (!strcmp(c, "hwdiag")) {   /* same report as bb_lab --hwdiag */
        size_t cap = 65536; char *buf = malloc(cap);
        bb_hw_diagnose(argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : ".", argc > 4 ? argv[4] : ".", buf, cap);
        fputs(buf, stdout); free(buf); return 0;
    }
    if (!strcmp(c, "frame") && argc > 4) { uint8_t *px; int w, h; int r = bb_decode_frame_at(argv[2], atoll(argv[3]) * 1000, &px, &w, &h); if (r) return 1; bb_write_png_rgba(argv[4], px, w, h); bb_free(px); return 0; }
    if (!strcmp(c, "preview") && argc > 8) {
        bb_render_desc d = { .src = argv[2], .ass_path = argv[3], .fonts_dir = argv[4], .out_w = atoi(argv[6]), .out_h = atoi(argv[7]) };
        uint8_t *px; int w, h; int r = bb_render_preview_frame(&d, atoll(argv[5]) * 1000, &px, &w, &h);
        if (r) { fprintf(stderr, "%s\n", bb_err_name(r)); return 1; }
        bb_write_png_rgba(argv[8], px, w, h); bb_free(px); return 0;
    }
    if (!strcmp(c, "subs") && argc > 6) {
        bb_subs *s = calloc(1, sizeof *s); s->canvas_w = atoi(argv[3]); s->canvas_h = atoi(argv[4]);
        if (bb_subs_load_tsv(s, argv[2]) <= 0) { fprintf(stderr, "no words\n"); return 1; }
        bb_subs_sanitize(s); bb_subs_reflow(s, 5, 2500, 600);
        bb_anim a = BB_ANIM_STATIC; for (int i = 0; i < BB_ANIM_COUNT; i++) if (!strcmp(argv[5], bb_anim_name((bb_anim)i))) a = (bb_anim)i;
        bb_sub_style st; bb_sub_preset(a, &st, s->canvas_w, s->canvas_h);
        int r = bb_subs_write_ass(s, &st, argv[6]); if (argc > 7) r |= bb_subs_write_srt(s, argv[7]);
        free(s); return r ? 1 : 0;
    }
    if (!strcmp(c, "export") && argc > 3) {
        bb_render_desc d = { .src = argv[2], .dst = argv[3] };
        for (int i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "--ass") && i + 1 < argc) d.ass_path = argv[++i];
            else if (!strcmp(argv[i], "--fonts") && i + 1 < argc) d.fonts_dir = argv[++i];
            else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &d.out_w, &d.out_h);
            else if (!strcmp(argv[i], "--enc") && i + 1 < argc) d.encoder = argv[++i];
            else if (!strcmp(argv[i], "--in") && i + 1 < argc) d.in_us = atoll(argv[++i]) * 1000;
            else if (!strcmp(argv[i], "--out") && i + 1 < argc) d.out_us = atoll(argv[++i]) * 1000;
            else if (!strcmp(argv[i], "--bitrate") && i + 1 < argc) d.bitrate_kbps = atoi(argv[++i]);
            else if (!strcmp(argv[i], "--pad")) d.fit_pad = true;
            else if (!strcmp(argv[i], "--hwdec")) d.hw_decode = BB_HW_AUTO;
        }
        bb_job j; memset(&j, 0, sizeof j); bb_render_result res; double t0 = now_s();
        int r = bb_render_export(&d, &j, &res);
        if (r) { fprintf(stderr, "%s: %s\n", bb_err_name(r), j.error); return 1; }
        printf("{\"encoder\":\"%s\",\"hw_decode\":\"%s\",\"hw_frames\":%lld,\"sw_frames\":%lld,\"frames\":%lld,\"seconds\":%.2f,\"fps\":%.1f,\"peak_rss_mb\":%.1f,\"manifest\":%s}\n", res.encoder, res.hw_decode, (long long)res.hw_frames, (long long)res.sw_frames, (long long)res.frames, now_s() - t0, res.frames / (now_s() - t0), peak_rss_mb(), res.manifest_json);
        return 0;
    }
    if (!strcmp(c, "selftest") && argc > 4) {
        const char *fx = argv[2], *out = argv[3], *fonts = argv[4];
        mkdir_p(out);
        char p[1024]; snprintf(p, sizeof p, "%s/results.tsv", out);
        results = fopen(p, "wb");
        double t0 = now_s();
        t_probe(fx);
        t_decode(fx, "sw");
        t_decode(fx, "hw");
        t_seek(fx);
        t_audio(fx, out);
        t_bidi(fx, out, fonts);
        t_export(fx, out, fonts);
        char self[1024]; snprintf(self, sizeof self, "%s", argv[0]);
#ifdef _WIN32
        GetModuleFileNameA(NULL, self, sizeof self);
#endif
        t_store(self, out);
        { bb_live_counts lc; bb_live_get(&lc);
          result("MEDIA-LIFECYCLE-LIVE-OBJECTS", PASSFAIL(!lc.previews && !lc.decoders && !lc.sources && !lc.graphs && !lc.exports),
                 "after all tests: previews=%d decoders=%d sources=%d graphs=%d exports=%d (all must be 0)", lc.previews, lc.decoders, lc.sources, lc.graphs, lc.exports); }
        printf("SUMMARY pass=%d fail=%d not_run=%d seconds=%.1f peak_rss_mb=%.1f\n", n_pass, n_fail, n_notrun, now_s() - t0, peak_rss_mb());
        if (results) fclose(results);
        return n_fail ? 1 : 0;
    }
    usage();
    return 2;
}
