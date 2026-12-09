/* Director interaction acceptance harness (PH05 M3). Exercises the engine behaviour a future Director Studio host binds
 * to, with synthetic input only (no window, no keyboard/pointer): selection + picking, position/rotation edits, camera
 * and lighting edits, redraw, landscape viewport and vertical (9:16) preview, scene reload with preserved parameters,
 * and on-demand rendering (no idle CPU). usage: dir_interact <repo_root> <out_dir> [frames]
 * Writes <out_dir>/interact.json (measurements) and PNG evidence. */
#include "dir_testlib.h"
#include "dir_render.h"
#include "../src/core/bb3d_render.h"
#include "../src/core/bb3d_sys.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint64_t frame_hash(const bb3d_frame *f) { uint64_t h = 1469598103934665603ULL; size_t i, n = (size_t)f->w * f->h * 4; for (i = 0; i < n; i++) { h ^= f->rgba[i]; h *= 1099511628211ULL; } return h; }
static double luma(const bb3d_frame *f) { double s = 0; size_t i, n = (size_t)f->w * f->h; for (i = 0; i < n; i++) s += 0.2126 * f->rgba[i * 4] + 0.7152 * f->rgba[i * 4 + 1] + 0.0722 * f->rgba[i * 4 + 2]; return s / (double)n; }
static void save_png(const char *dir, const char *name, const bb3d_frame *f) {
    unsigned char *png; size_t n; char p[800];
    if (dir_png_encode(f, &png, &n)) return;
    snprintf(p, sizeof p, "%s/%s", dir, name); bb3d_write_file(p, png, n); free(png);
}
static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double pct(double *v, int n, double p) { int i = (int)(p * (n - 1) + 0.5); qsort(v, (size_t)n, sizeof *v, cmp_d); return v[i < 0 ? 0 : i >= n ? n - 1 : i]; }

int main(int argc, char **argv) {
    const char *root, *out; char p[800], *scene_json, *committed = NULL; size_t len; dir_catalog *cat; dir_session *ss, *s2, *s3;
    dir_issues is; bb3d_frame f, g; double ms, *times; int frames = 60, i, W = 1280, H = 720;
    FILE *J;
    t_utf8_args(&argc, &argv);
    if (argc < 3) { fprintf(stderr, "usage: dir_interact <repo_root> <out_dir> [frames]\n"); return 2; }
    if (argc > 3) frames = atoi(argv[3]);
    root = argv[1]; out = argv[2]; bb3d_mkdirs(out);
    snprintf(p, sizeof p, "%s/interact.txt", out); t_open_log(p);
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/native/director-scene-cafe.json", root);
    if (!(scene_json = t_read(p, &len))) { printf("missing fixture\n"); return 2; }
    cat = dir_catalog_create();
    snprintf(p, sizeof p, "%s/engines/director/packs", root); dir_catalog_add_root(cat, p);
    dir_issues_init(&is);
    memset(&f, 0, sizeof f); memset(&g, 0, sizeof g);
    times = (double *)malloc(sizeof(double) * (size_t)(frames > 0 ? frames : 1));
    snprintf(p, sizeof p, "%s/interact.json", out); J = fopen(p, "w");
    fprintf(J, "{\n \"schema\": \"blueberry.director_interaction_evidence.v1\",\n \"input\": \"synthetic (no keyboard/pointer, no window)\",\n");

    ss = dir_session_open(cat, scene_json, len, &is);
    if (!t_case("session.open_cafe", ss != NULL, "%d issues", is.n)) return t_summary("dir_interact");

    /* ---- viewport + picking: every object visible in the overview is picked at its own screen centre */
    dir_session_render_viewport(ss, W, H, &f, &ms);
    save_png(out, "01_viewport.png", &f);
    {
        int ok = 1, tested = 0, o;
        for (o = 0; o < dir_session_scene(ss)->n_objects; o++) {
            int x, y, got;
            if (dir_session_object_screen_center(ss, o, W, H, &x, &y)) continue;
            got = dir_session_pick(ss, x, y); tested++;
            if (got != o) { ok = 0; printf("  pick %s at %d,%d -> %d\n", dir_session_scene(ss)->objects[o].id, x, y, got); }
        }
        t_case("pick.objects_at_screen_centre", ok && tested >= 2, "%d objects picked", tested);
        t_case("pick.empty_space_none", dir_session_pick(ss, 2, 2) == -1, NULL);
        t_case("pick.out_of_bounds_none", dir_session_pick(ss, -1, 5) == -1 && dir_session_pick(ss, W, 5) == -1, NULL);
    }
    /* ---- position + rotation edit -> redraw changes, picking follows the object */
    {
        const dir_object *o = &dir_session_scene(ss)->objects[1]; double pos[3], rot[3]; uint64_t h0 = frame_hash(&f), h1; int x, y;
        memcpy(pos, o->pos, sizeof pos); memcpy(rot, o->rot, sizeof rot);
        pos[0] += 0.6; rot[2] += 45;
        t_case("edit.move_rotate_object", dir_session_move_object(ss, 1, pos, rot) == 0, NULL);
        dir_session_render_viewport(ss, W, H, &f, &ms); h1 = frame_hash(&f);
        save_png(out, "02_viewport_moved.png", &f);
        t_case("edit.redraw_reflects_move", h1 != h0, "%.1f ms", ms);
        t_case("edit.pick_follows_object", !dir_session_object_screen_center(ss, 1, W, H, &x, &y) && dir_session_pick(ss, x, y) == 1, NULL);
        pos[0] = 1e9;
        t_case("edit.reject_invalid_position", dir_session_move_object(ss, 1, pos, rot) == -1 && fabs(dir_session_scene(ss)->objects[1].pos[0] - (o->pos[0])) < 1e-9, NULL);
    }
    /* ---- camera edit + vertical preview */
    {
        double cp[3] = { 0.6, -2.4, 1.5 }, ct[3] = { 0.25, 0.8, 1.0 }; uint64_t a, b;
        dir_session_render_preview(ss, "wide", 1080, 1920, 0, &g, &ms);
        t_case("preview.vertical_1080x1920", g.w == 1080 && g.h == 1920, "%.1f ms", ms);
        save_png(out, "03_vertical_before.png", &g);
        a = frame_hash(&g);
        t_case("edit.camera", dir_session_set_shot_camera(ss, "wide", cp, ct, 40) == 0, NULL);
        dir_session_render_preview(ss, "wide", 1080, 1920, 0, &g, &ms); b = frame_hash(&g);
        save_png(out, "04_vertical_after_camera.png", &g);
        t_case("edit.camera_redraw", a != b, NULL);
        t_case("edit.camera_reject_degenerate", dir_session_set_shot_camera(ss, "wide", cp, cp, 40) == -1 && dir_session_set_shot_camera(ss, "wide", cp, ct, 179.5) == -1, NULL);
        dir_session_render_preview(ss, "wide", 1920, 1080, 0, &g, &ms);
        t_case("preview.landscape_1920x1080", g.w == 1920 && g.h == 1080, "%.1f ms", ms);
        fprintf(J, " \"vertical_preview_1080x1920_ms\": %.2f,\n", ms);
    }
    /* ---- lighting edit (engine default rig, in-memory) */
    {
        float lp[3], inten, cct; int en; double l0, l1;
        dir_session_render_preview(ss, "close_product", 720, 1280, 0, &g, &ms); l0 = luma(&g);
        dir_session_light_get(ss, 0, lp, &inten, &cct, &en);
        t_case("edit.light_key_off", dir_session_light_set(ss, 0, lp, inten, cct, 0) == 0, NULL);
        dir_session_render_preview(ss, "close_product", 720, 1280, 0, &g, &ms); l1 = luma(&g);
        save_png(out, "05_vertical_key_off.png", &g);
        t_case("edit.light_redraw_darker", l1 < l0 - 1.0, "mean luma %.1f -> %.1f", l0, l1);
        t_case("edit.light_reject_out_of_range", dir_session_light_set(ss, 0, lp, 50, cct, 1) == -1 && dir_session_light_set(ss, 9, lp, 1, cct, 1) == -1, NULL);
        dir_session_light_set(ss, 0, lp, inten, 3200, 1);
        dir_session_render_preview(ss, "close_product", 720, 1280, 0, &g, &ms);
        save_png(out, "06_vertical_key_3200k.png", &g);
    }
    /* ---- reload with preserved parameters: commit -> reopen -> identical canonical scene + identical render */
    {
        dir_session_stats st; uint64_t ha, hb; char *again;
        committed = dir_session_commit(ss);
        s2 = dir_session_open(cat, committed, strlen(committed), &is);
        s3 = dir_session_open(cat, committed, strlen(committed), &is);
        t_case("reload.reopen_committed", s2 && s3, NULL);
        if (s2 && s3) {
            const dir_scene *a = dir_session_scene(ss), *b = dir_session_scene(s2);
            again = dir_scene_to_json(b);
            t_case("reload.revision_chain", b->revision == 3 && b->has_parent && b->parent_revision == 2 && !strcmp(b->provenance, "user"), "rev %lld parent %lld", (long long)b->revision, (long long)b->parent_revision);
            t_case("reload.parameters_preserved", again && !strcmp(again, committed) && b->objects[1].pos[0] == a->objects[1].pos[0] && b->objects[1].rot[2] == a->objects[1].rot[2]
                   && b->shots[0].fov_deg == 40 && b->shots[0].cam_pos[0] == 0.6, NULL);
            t_case("reload.identities_preserved", !strcmp(b->scene_id, a->scene_id) && !strcmp(b->content_id, a->content_id) && !strcmp(b->shots[0].id, "wide"), NULL);
            dir_session_render_viewport(s2, W, H, &f, &ms); ha = frame_hash(&f);
            dir_session_render_viewport(s3, W, H, &f, &ms); hb = frame_hash(&f);
            t_case("reload.render_identical", ha == hb, "%016llx", (unsigned long long)ha);
            {   /* lights are not serialisable in director.v1 1.0.0: reload returns to the default rig (documented IR-02) */
                float lp[3], inten, cct; int en; dir_session_light_get(s2, 0, lp, &inten, &cct, &en);
                t_case("reload.lights_reset_to_default_rig", en == 1 && cct == 5600, "contract carries no lights");
            }
            free(again);
        }
        dir_session_get_stats(ss, &st);
        fprintf(J, " \"session_rebuilds\": %d,\n", st.rebuilds);
    }
    /* ---- viewport responsiveness: orbit frames (synthetic drag) */
    {
        double t0 = t_now_ms(), c0 = t_cpu_ms(), r0 = t_rss_mb();
        for (i = 0; i < frames; i++) { dir_session_set_orbit(ss, 35.0f + i * 3.0f, 30.0f, 0); dir_session_render_viewport(ss, W, H, &f, &times[i]); }
        {
            double total = t_now_ms() - t0, p50 = pct(times, frames, 0.5), p95 = pct(times, frames, 0.95), fps = frames * 1000.0 / total;
            fprintf(J, " \"viewport\": {\"w\": %d, \"h\": %d, \"frames\": %d, \"p50_ms\": %.2f, \"p95_ms\": %.2f, \"fps\": %.1f, \"cpu_ms\": %.0f, \"rss_mb_before\": %.1f, \"rss_mb_after\": %.1f, \"target_fps\": 30, \"meets_target\": %s},\n",
                    W, H, frames, p50, p95, fps, t_cpu_ms() - c0, r0, t_rss_mb(), fps >= 30 ? "true" : "false");
            t_case("perf.viewport_measured", frames > 0, "1280x720 p50 %.1f ms p95 %.1f ms = %.1f fps (target 30 fps: %s; reported, not gated)", p50, p95, fps, fps >= 30 ? "met" : "NOT met");
        }
        save_png(out, "07_viewport_orbit_last.png", &f);
        for (i = 0; i < frames; i++) { dir_session_set_orbit(ss, 35.0f + i * 3.0f, 30.0f, 0); dir_session_render_viewport(ss, 960, 540, &f, &times[i]); }
        fprintf(J, " \"viewport_960x540\": {\"p50_ms\": %.2f, \"p95_ms\": %.2f},\n", pct(times, frames, 0.5), pct(times, frames, 0.95));
    }
    /* ---- edit + redraw soak: bounded memory */
    {
        double r0 = t_rss_mb(), r1; double pos[3] = { 0, 0.9, 0 }, rot[3] = { 0, 0, 0 };
        for (i = 0; i < 200; i++) { pos[0] = (i % 20) * 0.05; rot[2] = i * 7.0; dir_session_move_object(ss, 0, pos, rot); dir_session_render_viewport(ss, 640, 360, &f, NULL); }
        r1 = t_rss_mb();
        fprintf(J, " \"edit_soak_200\": {\"rss_mb_before\": %.1f, \"rss_mb_after\": %.1f},\n", r0, r1);
        t_case("memory.edit_redraw_soak_200", r1 - r0 < 8.0, "RSS %.1f -> %.1f MB", r0, r1);
    }
    /* ---- idle: nothing renders without a request (no thread, no timer) */
    {
        dir_session_stats a, b; double c0, c1;
        dir_session_get_stats(ss, &a); c0 = t_cpu_ms(); t_sleep_ms(2000); c1 = t_cpu_ms(); dir_session_get_stats(ss, &b);
        fprintf(J, " \"idle_2s\": {\"cpu_ms\": %.2f, \"renders\": %d},\n", c1 - c0, b.renders - a.renders);
        t_case("idle.no_render_no_cpu", b.renders == a.renders && c1 - c0 < 30.0, "%.2f ms CPU in 2 s idle", c1 - c0);
    }
    fprintf(J, " \"pass\": %d, \"fail\": %d\n}\n", t_pass, t_fail);
    fclose(J);
    bb3d_frame_free(&f); bb3d_frame_free(&g);
    dir_session_close(s2); dir_session_close(s3); dir_session_close(ss);
    free(committed); free(times); free(scene_json); dir_issues_free(&is); dir_catalog_free(cat);
    return t_summary("dir_interact");
}
