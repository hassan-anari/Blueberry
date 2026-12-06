#include "bb3d_story.h"
#include "bb3d_sys.h"
#include "bb3d_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_IMAGE_WRITE_STATIC   /* private copy: an optional GPU backend (raylib) links its own stb_image_write */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_ASSERT(x) ((void)0)
#ifdef _MSC_VER
#define STBI_MSC_SECURE_CRT
#endif
#include "stb_image_write.h"

int bb3d_png_write(const char *path, const bb3d_frame *f) {
    char tmp[1024]; int ok;
    snprintf(tmp, sizeof tmp, "%s.part", path);
    stbi_write_png_compression_level = 6;
    ok = stbi_write_png(tmp, f->w, f->h, 4, f->rgba, f->w * 4);
    if (!ok) { remove(tmp); return -1; }
    remove(path);
    return rename(tmp, path) ? -1 : 0;
}
uint64_t bb3d_frame_hash(const bb3d_frame *f) { return bb3d_fnv1a(f->rgba, (size_t)f->w * f->h * 4, 0); }

int bb3d_render_shot(bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra, bb3d_frame *out) {
    bb3d_render_opts o; bb3d_cam_state cs; int W, H, ci;
    if (shot < 0 || shot >= s->n_shots) return -1;
    bb3d_shot_camera(s, &s->shots[shot], t, &cs);
    if (cs.aspect < 1) { H = long_px; W = (int)(long_px * cs.aspect + 0.5f); } else { W = long_px; H = (int)(long_px / cs.aspect + 0.5f); }
    if (!out->rgba || out->w != W || out->h != H) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, W, H)) return -1; }
    bb3d_world_sync(w, s, shot, t, NULL);
    memset(&o, 0, sizeof o);
    bb3d_view_shot(&o.view, &cs);
    o.flags = BB3D_DRAW_SHOT | extra; o.shot = shot; o.time_s = t;
    ci = bb3d_find_camera(s, s->shots[shot].camera); o.exclude_camera = ci;
    bb3d_render(w, s, &o, out);
    return 0;
}
int bb3d_render_plan(bb3d_world *w, const bb3d_scene *s, int shot, int px, bb3d_frame *out) {
    bb3d_render_opts o; float ext = (s->room.width > s->room.depth ? s->room.width : s->room.depth) + 0.6f;
    if (!out->rgba || out->w != px || out->h != px) { bb3d_frame_free(out); if (bb3d_frame_alloc(out, px, px)) return -1; }
    bb3d_world_sync(w, s, shot, 0, NULL);
    memset(&o, 0, sizeof o);
    bb3d_view_top(&o.view, v3make(0, 0, 0), ext, 1);
    o.flags = (BB3D_DRAW_OVERVIEW & ~BB3D_DRAW_SELECTION & ~BB3D_DRAW_SHADOWS) | BB3D_DRAW_SHADOWS; o.shot = shot; o.exclude_camera = -1;
    bb3d_render(w, s, &o, out);
    return 0;
}
void bb3d_shot_facts_get(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_shot_facts *f) {
    bb3d_cam_state cs; float sp[3]; const bb3d_shot *sh = &s->shots[shot]; int ci = bb3d_find_camera(s, sh->camera);
    memset(f, 0, sizeof *f);
    bb3d_shot_camera(s, sh, t, &cs);
    f->height_m = cs.pos[2];
    if (ci >= 0) f->focal_equiv_mm = bb3d_focal_equiv_mm(&s->cameras[ci]);
    if (sh->subject[0] && !bb3d_subject_point(s, sh->subject, sp)) {
        float dx = sp[0] - cs.pos[0], dy = sp[1] - cs.pos[1], dz = sp[2] - cs.pos[2];
        f->distance_m = sqrtf(dx * dx + dy * dy + dz * dz);
    }
    if (w && sh->subject[0]) {
        bb3d_view v; float box[4]; int ai = bb3d_find_actor(s, sh->subject), oi = bb3d_find_object(s, sh->subject);
        uint32_t e = ai >= 0 ? BB3D_ENTITY(BB3D_KIND_ACTOR, ai) : BB3D_ENTITY(BB3D_KIND_OBJECT, oi);
        int H = 960, W = (int)(960 * cs.aspect + 0.5f);
        if (cs.aspect >= 1) { W = 960; H = (int)(960 / cs.aspect + 0.5f); }
        bb3d_world_sync(w, s, shot, t, NULL);
        bb3d_view_shot(&v, &cs);
        if (!bb3d_entity_screen_box(w, &v, W, H, e, box)) {
            float y0 = box[1] < 0 ? 0 : box[1], y1 = box[3] > H ? (float)H : box[3];
            f->subject_visible = box[2] > 0 && box[0] < W && box[3] > 0 && box[1] < H;
            f->subject_fill = f->subject_visible ? (y1 - y0) / (float)H : 0;
        }
    }
}

static void label(bb3d_frame *f, int x, int y, const char *txt, int scale) {
    uint8_t bg[4] = {0, 0, 0, 150}, fg[4] = {255, 255, 255, 255};
    int n = 0, lines = 1, cur = 0; const char *p;
    for (p = txt; *p; p++) { if (*p == '\n') { lines++; if (cur > n) n = cur; cur = 0; } else cur++; }
    if (cur > n) n = cur;
    bb3d_fill_rect(f, x - 4, y - 3, n * 6 * scale + 8, lines * 12 * scale + 4, bg);
    bb3d_draw_text(f, x, y, txt, fg, scale);
}
static unsigned g_story_quality = BB3D_DRAW_QUALITY;   /* storyboards are exports: quality mode by default */
void bb3d_storyboard_set_quality(int on) { g_story_quality = on ? BB3D_DRAW_QUALITY : 0; }
int bb3d_storyboard_quality(void) { return g_story_quality != 0; }
int bb3d_storyboard_export(bb3d_world *w, const bb3d_scene *s, const char *dir, bb3d_story_result *res) {
    bb3d_frame fr, plan, sheet, small; int i, frames = 0, cell_w = 270, cell_h = 480, row_h = 480 + 40, sheet_w = 270 * 2 + 300 + 360 + 50;
    char path[700], base[200], txt[600]; bj_writer jw; uint8_t white[4] = {245, 245, 245, 255}, dark[4] = {24, 26, 30, 255};
    memset(&fr, 0, sizeof fr); memset(&plan, 0, sizeof plan); memset(&small, 0, sizeof small);
    memset(res, 0, sizeof *res);
    if (s->n_shots < 1) return -1;
    bb3d_mkdirs(dir);
    if (bb3d_frame_alloc(&sheet, sheet_w, 60 + row_h * s->n_shots)) return -1;
    bb3d_fill_rect(&sheet, 0, 0, sheet.w, sheet.h, dark);
    snprintf(base, sizeof base, "%s_r%d", s->scene_id, s->revision);
    snprintf(txt, sizeof txt, "BLUEBERRY DIRECTOR 3D  |  %s  rev %d  |  scene hash %016llx  |  %d shots  |  planning previs, not a lens/photometric simulation",
             s->scene_id, s->revision, (unsigned long long)bb3d_scene_hash(s), s->n_shots);
    bb3d_draw_text(&sheet, 16, 22, txt, white, 1);
    bjw_init(&jw);
    bjw_obj_begin(&jw, NULL);
    bjw_str(&jw, "kind", "blueberry.director3d.storyboard"); bjw_int(&jw, "version", 1);
    bjw_str(&jw, "scene_id", s->scene_id); bjw_int(&jw, "revision", s->revision);
    { char h[20]; snprintf(h, sizeof h, "%016llx", (unsigned long long)bb3d_scene_hash(s)); bjw_str(&jw, "scene_hash", h); }
    bjw_str(&jw, "renderer", "bb3d_render CPU rasteriser (same code path as the interactive preview)"); bjw_str(&jw, "render_mode", g_story_quality ? "quality (2x2 SSAA, 1024 shadow map)" : "interactive");
    bjw_arr_begin(&jw, "shots");
    for (i = 0; i < s->n_shots; i++) {
        const bb3d_shot *sh = &s->shots[i]; int moving = sh->move.type != BB3D_MOVE_STATIC, k, y0 = 60 + row_h * i;
        bb3d_shot_facts fa; bb3d_cam_state cs;
        bjw_obj_begin(&jw, NULL);
        bjw_str(&jw, "id", sh->id); bjw_str(&jw, "camera", sh->camera); bjw_str(&jw, "framing", bb3d_framing_name(sh->framing));
        bjw_str(&jw, "move", bb3d_move_name(sh->move.type)); bjw_num(&jw, "move_amount", sh->move.amount); bjw_num(&jw, "duration_s", sh->duration_s);
        bjw_arr_begin(&jw, "frames");
        for (k = 0; k < (moving ? 2 : 1); k++) {
            float t = k ? sh->duration_s : 0; char hh[20], sha[65];
            if (bb3d_world_tick_cancel(w)) { bjw_free(&jw); bb3d_frame_free(&fr); bb3d_frame_free(&plan); bb3d_frame_free(&sheet); bb3d_frame_free(&small); res->frames_written = frames; return BB3D_CANCELLED; }
            if (bb3d_render_shot(w, s, i, t, 960, g_story_quality, &fr)) continue;
            snprintf(path, sizeof path, "%s/%s_%s_%s.png", dir, base, sh->id, k ? "end" : "start");
            if (bb3d_png_write(path, &fr) == 0) frames++;
            bb3d_shot_camera(s, sh, t, &cs);
            bjw_obj_begin(&jw, NULL);
            bjw_num(&jw, "t", t);
            { const char *fn = strrchr(path, '/'); bjw_str(&jw, "file", fn ? fn + 1 : path); }
            bjw_int(&jw, "width", fr.w); bjw_int(&jw, "height", fr.h);
            snprintf(hh, sizeof hh, "%016llx", (unsigned long long)bb3d_frame_hash(&fr)); bjw_str(&jw, "pixel_hash", hh);
            bb3d_sha256(fr.rgba, (size_t)fr.w * fr.h * 4, sha); bjw_str(&jw, "pixel_sha256", sha);
            bjw_vec3(&jw, "camera_pos", cs.pos); bjw_vec3(&jw, "camera_target", cs.target); bjw_num(&jw, "fov_v_deg", cs.fov_v_deg); bjw_num(&jw, "roll", cs.roll);
            bjw_obj_end(&jw);
            /* sheet cell (render at cell size — not a downscale — so thin lines stay crisp) */
            if (!bb3d_render_shot(w, s, i, t, cell_h, BB3D_DRAW_SAFE_GUIDES | g_story_quality, &small)) bb3d_blit(&sheet, &small, 16 + k * (cell_w + 8), y0);
        }
        bjw_arr_end(&jw);
        if (!bb3d_render_plan(w, s, i, 300, &plan)) bb3d_blit(&sheet, &plan, 16 + 2 * (cell_w + 8), y0);
        bb3d_shot_facts_get(w, s, i, 0, &fa);
        bjw_num(&jw, "camera_height_m", fa.height_m); bjw_num(&jw, "subject_distance_m", fa.distance_m); bjw_num(&jw, "focal_equiv_mm_long_edge_36mm", fa.focal_equiv_mm);
        bjw_num(&jw, "subject_vertical_fill", fa.subject_fill);
        bjw_obj_end(&jw);
        {
            char lights[300] = ""; int l, nl = 0;
            for (l = 0; l < s->n_lights; l++) if (bb3d_shot_light_on(s, sh, l)) { size_t L = strlen(lights); if (L < 240) snprintf(lights + L, sizeof lights - L, "%s%s(%s)", nl++ ? ", " : "", s->lights[l].id, bb3d_light_role_name(s->lights[l].role)); }
            snprintf(txt, sizeof txt, "SHOT %d: %s\n%s\n\nframing   %s\nmove      %s %.2g\nduration  %.1f s\ncam       %s\nheight    %.2f m\ndistance  %.2f m\nFOV(v)    %.1f deg\n~%.0f mm FF-eq*\nsubject   %.0f%% of frame h\n\nlights:\n%s\n\n%s\n\n* long edge = 36 mm;\n  planning only",
                     i + 1, sh->id, sh->name.en, bb3d_framing_name(sh->framing), bb3d_move_name(sh->move.type), (double)sh->move.amount, (double)sh->duration_s,
                     sh->camera, (double)fa.height_m, (double)fa.distance_m, (double)s->cameras[bb3d_find_camera(s, sh->camera)].fov_v_deg, (double)fa.focal_equiv_mm,
                     (double)(fa.subject_fill * 100), lights, moving ? "frames: START | END" : "frame: START (static)");
            bb3d_draw_text(&sheet, 16 + 2 * (cell_w + 8) + 300 + 14, y0 + 4, txt, white, 1);
            label(&sheet, 16 + 2 * (cell_w + 8) + 6, y0 + 6, "TOP PLAN", 1);
        }
    }
    bjw_arr_end(&jw);
    bjw_obj_end(&jw);
    snprintf(res->sheet_path, sizeof res->sheet_path, "%s/%s_storyboard.png", dir, base);
    snprintf(res->manifest_path, sizeof res->manifest_path, "%s/%s_storyboard.json", dir, base);
    res->sheet_hash = bb3d_frame_hash(&sheet);
    if (bb3d_png_write(res->sheet_path, &sheet) == 0) frames++;
    if (jw.buf) bb3d_write_file(res->manifest_path, jw.buf, jw.len);
    bjw_free(&jw);
    res->frames_written = frames;
    bb3d_frame_free(&fr); bb3d_frame_free(&plan); bb3d_frame_free(&sheet); bb3d_frame_free(&small);
    return 0;
}
