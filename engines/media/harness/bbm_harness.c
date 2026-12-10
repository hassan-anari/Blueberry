/* bbmedia_harness — Windows x64 engineering harness for the media@1 engine (G-MEDIA). Not product code.
 *
 *   bbmedia_harness [--module PATH] [--runtime DIR] <command> ...
 *     info                           load, negotiate, print descriptor/table/build info, unload
 *     probe FILE                     print blueberry.media_info.v1 JSON
 *     pcm FILE OUT.f32 [SECONDS]     decode to 16 kHz mono float32 (the asr@1 input) through a bbf_pcm_source_v1 pull
 *     frames FILE FMT [N] [OUT.raw]  decode N frames to FMT (bgra8_premul|rgba8_premul|rgba8|nv12|i420|p010)
 *     seek FILE SECONDS FMT          frame displayed at SECONDS
 *     hwdiag FILE                    hardware decode diagnostics (frames by path, fallback reason) -> JSON
 *     selftest FIXTURES EVIDENCE     full regression suite (results.json + per-test evidence)
 *     bench FIXTURES EVIDENCE        startup / probe / decode / memory / CPU / teardown measurements
 *     soak FIXTURES N                N load/decode/unload cycles with memory trend
 *
 * Defaults: --module = bb_media.dll beside the harness (module package layout), --runtime = ..\runtime.ffmpeg-min\bin
 * or the harness directory. The harness never downloads anything and needs no developer environment.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbm_host.h"
#include "bbm_tests.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

static const char *k_fmt_names[] = BBF_PIXEL_FORMAT_NAMES;
int bbm_pix_from_name(const char *s) {
    int i;
    for (i = 1; i < BBF_PIXEL_FORMAT_COUNT; i++) if (!strcmp(s, k_fmt_names[i])) return i;
    return 0;
}

static void exe_dir(char *out, size_t cap) {
#ifdef _WIN32
    wchar_t w[2048];
    DWORD n = GetModuleFileNameW(NULL, w, 2048);
    char *s;
    w[n < 2048 ? n : 2047] = 0;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    s = strrchr(out, '\\');
    if (s) *s = 0;
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    char *s;
    out[n > 0 ? n : 0] = 0;
    s = strrchr(out, '/');
    if (s) *s = 0;
#endif
}

void bbm_default_paths(char *module, size_t mcap, char *runtime, size_t rcap) {
    char d[1024];
    exe_dir(d, sizeof d);
#ifdef _WIN32
    /* bundle layout: <root>\harness\bbmedia_harness.exe, <root>\module.media\bb_media.dll, <root>\runtime.ffmpeg-min\bin */
    snprintf(module, mcap, "%s\\..\\module.media\\bb_media.dll", d);
    if (!bbm_file_exists(module)) snprintf(module, mcap, "%s\\bb_media.dll", d);
    snprintf(runtime, rcap, "%s\\..\\runtime.ffmpeg-min\\bin", d);
    if (!bbm_file_exists(runtime)) snprintf(runtime, rcap, "%s", d);
#else
    snprintf(module, mcap, "%s/libbb_media.so", d);
    snprintf(runtime, rcap, "%s", d);
#endif
}

static int cmd_info(const char *mod, const char *rt) {
    bbm_host h;
    char err[512];
    bbf_mod_resources res;
    int rc = bbm_host_load(&h, mod, rt, err, sizeof err);
    double td;
    if (rc) { fprintf(stderr, "load failed: %d %s\n", rc, err); return 1; }
    memset(&res, 0, sizeof res);
    res.abi = 1; res.size = sizeof res;
    h.desc->resources(h.inst, &res);
    printf("{\"module\":\"%s\",\"version\":\"%s\",\"provides\":\"%s\",\"core_api\":[%u,%u],\"media_table\":{\"abi\":%u,\"size\":%u,"
           "\"min_size\":%u},\"load_ms\":%.2f,\"create_ms\":%.2f,\"active_work\":%d,\"open_handles\":%d}\n",
           h.desc->id, h.desc->version, h.desc->provides, h.desc->core_api_min, h.desc->core_api_max, h.media->abi, h.media->size,
           (unsigned)BBF_MEDIA_V1_MIN_SIZE, h.load_ms, h.create_ms, h.desc->active_work(h.inst), res.open_handles);
    rc = bbm_host_unload(&h, &td);
    return rc != BBF_OK;
}

static int cmd_probe(const char *mod, const char *rt, const char *file) {
    bbm_host h;
    char err[512] = "", *json = NULL;
    int rc = bbm_host_load(&h, mod, rt, err, sizeof err);
    if (rc) { fprintf(stderr, "load failed: %d %s\n", rc, err); return 1; }
    rc = h.media->probe(h.inst, file, &json, err, sizeof err);
    if (rc == BBF_OK) { printf("%s\n", json); h.media->free_mem(json); }
    else fprintf(stderr, "probe: status %d: %s\n", rc, err);
    bbm_host_unload(&h, NULL);
    return rc != BBF_OK;
}

static int cmd_pcm(const char *mod, const char *rt, const char *file, const char *outp, double secs) {
    bbm_host h;
    char err[512] = "";
    bbm_pcm_stats st;
    int rc = bbm_host_load(&h, mod, rt, err, sizeof err);
    if (rc) { fprintf(stderr, "load failed: %d %s\n", rc, err); return 1; }
    rc = bbm_pcm_to_file(&h, file, outp, secs, &st, err, sizeof err);
    printf("{\"status\":%d,\"frames\":%lld,\"seconds\":%.3f,\"pulls\":%d,\"max_pull\":%u,\"decode_ms\":%.1f,\"rtf\":%.4f,\"err\":\"%s\"}\n", rc,
           (long long)st.frames, st.frames / 16000.0, st.pulls, st.max_pull, st.ms, st.frames ? st.ms / (st.frames / 16.0) : 0.0, rc ? err : "");
    bbm_host_unload(&h, NULL);
    return rc != BBF_OK;
}

static int cmd_frames(const char *mod, const char *rt, const char *file, const char *fmt, int n, const char *outp, double seek_s) {
    bbm_host h;
    char err[512] = "";
    bbf_media_reader *r = NULL;
    int pf = bbm_pix_from_name(fmt), rc, i;
    FILE *o = NULL;
    double t0;
    if (!pf) { fprintf(stderr, "unknown pixel format %s\n", fmt); return 2; }
    rc = bbm_host_load(&h, mod, rt, err, sizeof err);
    if (rc) { fprintf(stderr, "load failed: %d %s\n", rc, err); return 1; }
    rc = h.media->open(h.inst, file, 1, &r, err, sizeof err);
    if (rc) { fprintf(stderr, "open: %d %s\n", rc, err); bbm_host_unload(&h, NULL); return 1; }
    if (seek_s >= 0) {
        bbf_time t;
        t.pts = (int64_t)(seek_s * 1000000.0 + 0.5);
        t.timebase.num = 1; t.timebase.den = 1000000;
        rc = h.media->seek(r, t);
        if (rc) fprintf(stderr, "seek: %d\n", rc);
    }
    if (outp) o = fopen(outp, "wb");
    t0 = bbm_now_ms();
    for (i = 0; i < n; i++) {
        bbf_video_frame f;
        rc = h.media->read_video(r, pf, &f);
        if (rc == BBF_E_NOT_FOUND) break;
        if (rc) { fprintf(stderr, "read_video: %d\n", rc); break; }
        printf("{\"i\":%d,\"w\":%d,\"h\":%d,\"pts\":%lld,\"tb\":\"%d/%d\",\"dur\":%lld,\"rotation\":%d,\"strides\":[%d,%d,%d]}\n", i, f.width, f.height,
               (long long)f.time.pts, f.time.timebase.num, f.time.timebase.den, (long long)f.duration.pts, f.rotation, f.strides[0], f.strides[1], f.strides[2]);
        if (o) bbm_write_frame(o, &f);
        f.release(&f);
    }
    fprintf(stderr, "%d frames in %.1f ms\n", i, bbm_now_ms() - t0);
    if (o) fclose(o);
    h.media->close(r);
    bbm_host_unload(&h, NULL);
    return 0;
}

int main(int argc, char **argv) {
    char mod[1024], rt[1024];
    int a = 1;
#ifdef _WIN32
    /* UTF-8 argv: re-read the wide command line */
    static char *uargv[64];
    int wargc = 0, i;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (w && wargc < 64) {
        for (i = 0; i < wargc; i++) {
            int n = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
            uargv[i] = (char *)malloc((size_t)n);
            WideCharToMultiByte(CP_UTF8, 0, w[i], -1, uargv[i], n, NULL, NULL);
        }
        argc = wargc;
        argv = uargv;
    }
    SetConsoleOutputCP(CP_UTF8);
#endif
    bbm_default_paths(mod, sizeof mod, rt, sizeof rt);
    while (a + 1 < argc && argv[a][0] == '-' && argv[a][1] == '-') {
        if (!strcmp(argv[a], "--module")) snprintf(mod, sizeof mod, "%s", argv[a + 1]);
        else if (!strcmp(argv[a], "--runtime")) snprintf(rt, sizeof rt, "%s", argv[a + 1]);
        else if (!strcmp(argv[a], "--hwdec")) bbm_setenv("BBF_MEDIA_HWDEC", argv[a + 1]);
        else break;
        a += 2;
    }
    if (a >= argc) {
        fprintf(stderr, "usage: bbmedia_harness [--module DLL] [--runtime DIR] [--hwdec off|auto|require] "
                        "info|probe|pcm|frames|seek|hwdiag|selftest|bench|soak ...\n");
        return 2;
    }
    bbm_host_set_log(NULL, 0);
    if (!strcmp(argv[a], "info")) return cmd_info(mod, rt);
    if (!strcmp(argv[a], "probe") && a + 1 < argc) return cmd_probe(mod, rt, argv[a + 1]);
    if (!strcmp(argv[a], "pcm") && a + 2 < argc) return cmd_pcm(mod, rt, argv[a + 1], argv[a + 2], a + 3 < argc ? atof(argv[a + 3]) : -1);
    if (!strcmp(argv[a], "frames") && a + 2 < argc)
        return cmd_frames(mod, rt, argv[a + 1], argv[a + 2], a + 3 < argc ? atoi(argv[a + 3]) : 1, a + 4 < argc ? argv[a + 4] : NULL, -1);
    if (!strcmp(argv[a], "seek") && a + 3 < argc) return cmd_frames(mod, rt, argv[a + 1], argv[a + 3], 1, NULL, atof(argv[a + 2]));
    if (!strcmp(argv[a], "hwdiag") && a + 1 < argc) return bbm_hwdiag(mod, rt, argv[a + 1], stdout);
    if (!strcmp(argv[a], "selftest") && a + 2 < argc) return bbm_selftest(mod, rt, argv[a + 1], argv[a + 2]);
    if (!strcmp(argv[a], "bench") && a + 2 < argc) return bbm_bench(mod, rt, argv[a + 1], argv[a + 2]);
    if (!strcmp(argv[a], "soak") && a + 2 < argc) return bbm_soak(mod, rt, argv[a + 1], atoi(argv[a + 2]), stdout);
    fprintf(stderr, "unknown command or missing arguments: %s\n", argv[a]);
    return 2;
}
