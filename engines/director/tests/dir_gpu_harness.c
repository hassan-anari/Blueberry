/* Optional GPU backend acceptance harness (PH05 M4 / TB-012). Synthetic input only (no keyboard/pointer, no window
 * messages). usage: dir_gpu_harness <repo_root> <out_dir> <backend_dll|-> <expect> [cycles] [timeout_ms]
 *   expect = missing | incompatible | precheck_fail | create_fail | render_fail | hang | ok
 * "ok" runs: repeated CPU->GPU->CPU switching, interactive viewport + vertical/landscape previews on the GPU, continuous
 * no-input rendering, close while a frame is in flight, failure cleanup, render-target lifecycle and memory per cycle.
 * Every expectation is exact; the process exit code is 0 only when all of them hold. */
#include "dir_testlib.h"
#include "dir_testdl.h"
#include "dir_gpu.h"
#include "../src/core/bb3d_sys.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static dir_catalog *CAT; static dir_session *SS; static const char *OUTDIR; static FILE *J;
static int timeout_ms = 2000;

static int cpu_frame(int w, int h) { bb3d_frame f; int ok; memset(&f, 0, sizeof f); ok = dir_session_render_viewport(SS, w, h, &f, NULL) == 0 && f.w == w; bb3d_frame_free(&f); return ok; }
static void save(const char *name, const bb3d_frame *f) { unsigned char *png; size_t n; char p[800]; if (dir_png_encode(f, &png, &n)) return; snprintf(p, sizeof p, "%s/%s", OUTDIR, name); bb3d_write_file(p, png, n); free(png); }
static int wait_threads_zero(int ms) { double t0 = t_now_ms(); while (dir_gpu_threads_alive() && t_now_ms() - t0 < ms) t_sleep_ms(20); return dir_gpu_threads_alive() == 0; }

typedef struct { dir_gpu *g; int rc; double ms; } bg_render;
static void *bg_thread(void *a) { bg_render *b = (bg_render *)a; bb3d_frame f; double t0 = t_now_ms(); memset(&f, 0, sizeof f); b->rc = dir_gpu_render_shot(b->g, SS, "wide", 1, 2048, &f); b->ms = t_now_ms() - t0; bb3d_frame_free(&f); return NULL; }

int main(int argc, char **argv) {
    const char *root, *dll, *expect; char p[800], why[300], *scene; size_t len; dir_issues is; int cycles, i;
    const char *pack_dirs[DIR_MAX_PACKAGES * 2]; const dir_resolution *res; dir_gpu *g; bb3d_frame f;
    t_utf8_args(&argc, &argv);
    if (argc < 5) { fprintf(stderr, "usage: dir_gpu_harness <repo_root> <out_dir> <backend_dll|-> <expect> [cycles] [timeout_ms]\n"); return 2; }
    root = argv[1]; OUTDIR = argv[2]; dll = strcmp(argv[3], "-") ? argv[3] : NULL; expect = argv[4];
    cycles = argc > 5 ? atoi(argv[5]) : 10; if (argc > 6) timeout_ms = atoi(argv[6]);
    bb3d_mkdirs(OUTDIR);
    snprintf(p, sizeof p, "%s/gpu_%s.txt", OUTDIR, expect); t_open_log(p);
    snprintf(p, sizeof p, "%s/gpu_%s.json", OUTDIR, expect); J = fopen(p, "w");
    fprintf(J, "{\n \"expect\": \"%s\", \"backend\": \"%s\", \"timeout_ms\": %d,\n", expect, dll ? dll : "", timeout_ms);
    CAT = dir_catalog_create();
    snprintf(p, sizeof p, "%s/engines/director/packs", root); dir_catalog_add_root(CAT, p);
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/director-scene-cafe.json", root);
    scene = t_read(p, &len); dir_issues_init(&is);
    SS = dir_session_open(CAT, scene, len, &is);
    if (!t_case("gpu.session_open", SS != NULL, NULL)) return t_summary("dir_gpu_harness");
    res = dir_session_resolution(SS);
    for (i = 0; i < res->n_pack_dirs; i++) pack_dirs[i] = res->pack_dirs[i];
    memset(&f, 0, sizeof f);
    t_case("gpu.cpu_before", cpu_frame(1280, 720), NULL);

    if (!strcmp(expect, "missing") || !strcmp(expect, "incompatible") || !strcmp(expect, "precheck_fail") || !strcmp(expect, "create_fail")) {
        double t0 = t_now_ms();
        g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);
        t_case("gpu.refused_falls_back_to_cpu", g == NULL && why[0], "%s (%.1f ms)", why, t_now_ms() - t0);
        t_case("gpu.cpu_after_refusal", cpu_frame(1280, 720), NULL);
        t_case("gpu.no_thread_left", wait_threads_zero(timeout_ms), NULL);
        fprintf(J, " \"refusal\": \"%s\"\n}\n", why);
    } else if (!strcmp(expect, "render_fail")) {
        g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);
        t_case("gpu.open", g != NULL, "%s", why);
        if (g) {
            int rc = dir_gpu_render_viewport(g, SS, 1280, 720, &f);
            t_case("gpu.render_failure_detected", rc == -1 && dir_gpu_get_state(g) == DIR_GPU_FAILED, NULL);
            t_case("gpu.failure_cleanup", dir_gpu_close(g, timeout_ms) == 0 && wait_threads_zero(timeout_ms), NULL);
        }
        t_case("gpu.cpu_after_failure", cpu_frame(1280, 720), NULL);
        fprintf(J, " \"ok\": true\n}\n");
    } else if (!strcmp(expect, "hang")) {
        double t0;
        g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);
        t_case("gpu.open", g != NULL, "%s", why);
        if (g) {
            int rc = 0, n = 0;
            t0 = t_now_ms();
            while (n < 10 && (rc = dir_gpu_render_viewport(g, SS, 960, 540, &f)) == 0) n++;
            {
                double el = t_now_ms() - t0;
                t_case("gpu.stall_bounded_by_timeout", rc == -2 && dir_gpu_get_state(g) == DIR_GPU_HUNG, "after %d frames, %.0f ms total (timeout %d ms)", n, el, timeout_ms);
                fprintf(J, " \"frames_before_stall\": %d, \"stall_detect_ms\": %.0f,\n", n, el);
            }
            t0 = t_now_ms();
            t_case("gpu.cpu_fallback_after_stall", cpu_frame(1280, 720), "%.1f ms", t_now_ms() - t0);
            t_case("gpu.close_after_stall_immediate", dir_gpu_close(g, timeout_ms) == 0, NULL);
            g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);
            t_case("gpu.no_reuse_after_stall", g == NULL, "%s", why);
            t0 = t_now_ms();
            t_case("gpu.abandoned_thread_cleans_up", wait_threads_zero(15000), "%.0f ms", t_now_ms() - t0);
        }
        fprintf(J, " \"ok\": true\n}\n");
    } else {   /* ok: switching, no-input rendering, close during render, lifecycle, memory */
        double rss0 = 0, rss_end = 0, *priv = (double *)calloc((size_t)cycles, sizeof(double)), *open_ms = (double *)calloc((size_t)cycles, sizeof(double)), *view_ms = (double *)calloc((size_t)cycles, sizeof(double));
        int ok_cycles = 0, live_ok = 1, dims_ok = 1; char gl_dll[1100]; const char *want = getenv("DIR_EXPECT_RENDERER");
        dir_gpu_info info; memset(&info, 0, sizeof info); gl_dll[0] = 0;
        fprintf(J, " \"cycles\": [\n");
        for (i = 0; i < cycles; i++) {
            double t0 = t_now_ms(); int c_ok = 1;
            g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);       /* CPU -> GPU */
            open_ms[i] = t_now_ms() - t0;
            if (!g) { printf("  cycle %d open failed: %s\n", i, why); c_ok = 0; }
            else {
                t0 = t_now_ms();
                c_ok &= dir_gpu_render_viewport(g, SS, 1280, 720, &f) == 0 && f.w == 1280 && f.h == 720;
                view_ms[i] = t_now_ms() - t0;
                if (i == 0) save("gpu_viewport_1280x720.png", &f);
                c_ok &= dir_gpu_render_shot(g, SS, "wide", 1, 1280, &f) == 0;
                dims_ok &= f.w == 720 && f.h == 1280;
                if (i == 0) save("gpu_vertical_720x1280.png", &f);
                c_ok &= dir_gpu_render_shot(g, SS, "close_product", 0, 1280, &f) == 0;
                dims_ok &= f.w == 1280 && f.h == 720;
                c_ok &= dir_gpu_render_viewport(g, SS, 960, 540, &f) == 0;      /* viewport resize -> target re-creation */
                dir_gpu_get_info(g, &info);
                if (!gl_dll[0]) t_gl_module(gl_dll, sizeof gl_dll);           /* PH05-M02 R1: the OpenGL DLL actually mapped */
                c_ok &= dir_gpu_close(g, timeout_ms) == 0;                           /* GPU -> CPU */
                live_ok &= info.live_objects_after_destroy == 0;
            }
            c_ok &= cpu_frame(1280, 720);
            c_ok &= wait_threads_zero(timeout_ms);
            ok_cycles += c_ok;
            if (i == 1) rss0 = t_rss_mb();
            rss_end = t_rss_mb(); priv[i] = t_private_mb();
            fprintf(J, "  {\"cycle\": %d, \"ok\": %s, \"open_ms\": %.1f, \"first_view_ms\": %.1f, \"working_set_mb\": %.1f, \"private_mb\": %.1f}%s\n", i, c_ok ? "true" : "false", open_ms[i], view_ms[i], rss_end, priv[i], i + 1 < cycles ? "," : "");
        }
        { char esc[2300]; size_t a = 0, b = 0; for (; gl_dll[a] && b + 2 < sizeof esc; a++) { if (gl_dll[a] == '\\' || gl_dll[a] == '"') esc[b++] = '\\'; esc[b++] = gl_dll[a]; } esc[b] = 0;
          fprintf(J, " ],\n \"renderer\": \"%s\", \"software\": %d, \"gl_dll\": \"%s\",\n", info.renderer, info.software, esc); }
        printf("GL_DLL %s\nRENDERER %s\n", gl_dll[0] ? gl_dll : "(none)", info.renderer);
        if (want && want[0]) t_case("gpu.renderer_identity", ok_cycles > 0 && strstr(info.renderer, want) != NULL, "expected '%s' in '%s'; opengl32 mapped from %s", want, info.renderer, gl_dll[0] ? gl_dll : "(none)");
        t_case("gpu.switch_cpu_gpu_cpu_repeated", ok_cycles == cycles, "%d/%d cycles; renderer %s", ok_cycles, cycles, info.renderer);
        t_case("gpu.preview_dims_vertical_landscape", dims_ok, NULL);
        t_case("gpu.resources_released_each_cycle", live_ok && dir_gpu_threads_alive() == 0, NULL);
        {   /* Bounded-memory check on committed private bytes. Runs 48335749372 / 48337007612 on Mesa llvmpipe showed private bytes
             * alternating between a ~50 MB floor and a ~93 MB plateau across cycles and returning to the floor (not monotonic),
             * so endpoint deltas and linear slope are not meaningful. Gate: (a) no accumulation: the upper envelope (max) of the
             * second half of cycles 2..N-1 does not exceed the first half's by >= 8 MB, and neither does the lower envelope (min);
             * (b) bounded: peak private bytes stay < floor(cycle 2) + 64 MB. Cause of the ~43 MB plateau is not root-caused. */
            int k, h, lo = 2, hi = cycles - 1; double max1 = -1, max2 = -1, min1 = 1e18, min2 = 1e18, peak = -1;
            h = lo + (hi - lo + 1) / 2;
            for (k = lo; k <= hi; k++) {
                if (k < h) { if (priv[k] > max1) max1 = priv[k]; if (priv[k] < min1) min1 = priv[k]; }
                else       { if (priv[k] > max2) max2 = priv[k]; if (priv[k] < min2) min2 = priv[k]; }
                if (priv[k] > peak) peak = priv[k];
            }
            fprintf(J, " \"private_mb_floor_cycle2\": %.1f, \"private_mb_peak\": %.1f, \"private_mb_max_first_half\": %.1f, \"private_mb_max_second_half\": %.1f, \"private_mb_min_first_half\": %.1f, \"private_mb_min_second_half\": %.1f, \"working_set_mb_cycle2\": %.1f, \"working_set_mb_last\": %.1f,\n", priv[2], peak, max1, max2, min1, min2, rss0, rss_end);
            /* PH05-M02 F4: this half-envelope gate was shown insufficient by independent QA (cannot detect < 0.25 MB/cycle,
             * can false-fail on state mix). GPU memory acceptance is now decided ONLY by the frozen criterion
             * (GPU_MEMORY_ACCEPTANCE_M02.md, tools/director/gpu_mem_rule.py, CI job windows-gpu-mem). Here the series is
             * recorded and reported; it is not an acceptance gate. */
            t_case("gpu.memory_series_recorded_not_gated", cycles > 0,
                   "private bytes floor %.1f peak %.1f MB; max %.1f -> %.1f, min %.1f -> %.1f (1st -> 2nd half, %d cycles); working set %.1f -> %.1f MB (acceptance: windows-gpu-mem)",
                   priv[2], peak, max1, max2, min1, min2, cycles - 2, rss0, rss_end);
        }
        /* continuous rendering without input: frames keep coming, each bounded */
        g = dir_test_gpu_open_path(dll, pack_dirs, res->n_pack_dirs, 1280, 720, timeout_ms, why, sizeof why);
        if (t_case("gpu.reopen_for_noinput", g != NULL, "%s", why)) {
            int n = 0, fails = 0; double t0 = t_now_ms(), worst = 0;
            while (t_now_ms() - t0 < 5000.0) {
                double a = t_now_ms();
                dir_session_set_orbit(SS, 20.0f + n * 2.0f, 30.0f, 0);
                if (dir_gpu_render_viewport(g, SS, 1280, 720, &f)) fails++; else n++;
                if (t_now_ms() - a > worst) worst = t_now_ms() - a;
                if (fails) break;
            }
            {
                double el = t_now_ms() - t0, fps = n * 1000.0 / el;
                fprintf(J, " \"noinput_5s\": {\"frames\": %d, \"fps\": %.1f, \"worst_ms\": %.1f, \"failures\": %d, \"target_fps\": 30, \"meets_target\": %s},\n", n, fps, worst, fails, fps >= 30 ? "true" : "false");
                t_case("gpu.noinput_rendering_advances", fails == 0 && n >= 5, "%d frames in %.1f s = %.1f fps, worst %.0f ms (30 fps target reported, not gated)", n, el / 1000, fps, worst);
            }
            dir_gpu_get_info(g, &info);
            fprintf(J, " \"target_recreations\": [%d, %d],\n", info.target_recreations[0], info.target_recreations[1]);
            t_case("gpu.render_target_reuse", info.target_recreations[0] <= 2, "viewport target created %d times over the continuous run", info.target_recreations[0]);
            /* close while a frame is in flight on another host thread */
            {
                bg_render b; pthread_t th; double t1; int rc;
                b.g = g; b.rc = 99;
                pthread_create(&th, NULL, bg_thread, &b);
                { double w0 = t_now_ms(); while (!dir_gpu_inflight(g) && b.rc == 99 && t_now_ms() - w0 < 2000) ; }
                t1 = t_now_ms(); rc = dir_gpu_close(g, timeout_ms); t1 = t_now_ms() - t1;
                pthread_join(th, NULL);
                fprintf(J, " \"close_during_render\": {\"close_rc\": %d, \"close_ms\": %.1f, \"inflight_rc\": %d, \"inflight_ms\": %.1f},\n", rc, t1, b.rc, b.ms);
                t_case("gpu.close_during_active_render_bounded", rc == 0 && t1 <= timeout_ms + 250 && wait_threads_zero(timeout_ms), "close %.0f ms, in-flight frame rc %d", t1, b.rc);
            }
        }
        t_case("gpu.cpu_after_all", cpu_frame(1280, 720), NULL);
        fprintf(J, " \"ok_cycles\": %d\n}\n", ok_cycles);
        free(open_ms); free(view_ms); free(priv);
    }
    fclose(J);
    bb3d_frame_free(&f);
    dir_session_close(SS); dir_catalog_free(CAT); dir_issues_free(&is); free(scene);
    return t_summary("dir_gpu_harness");
}
