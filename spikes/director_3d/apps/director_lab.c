/* Blueberry Director Lab — Phase 01R-B 3D previsualization prototype (NOT the product Director Studio).
 *
 * The host is a small CUI app (stand-in for Blueberry Core). The 3D Director is an optional module
 * (director_3d.dll / libdirector_3d.so) that the host loads when the user opens it and unloads when the
 * user closes it. Everything 3D goes through the bb3d_api table.
 *
 *   director_lab                       interactive
 *   director_lab --shots OUT_DIR       headless (CUI software renderer) screenshots driven by injected input
 *   director_lab --bench SECONDS OUT   interactive window measurements (startup, idle CPU, frame times, module RSS)
 *   director_lab --gpu-check OUT [N]   headless optional-GPU acceptance in the real Lab (exit 0 GPU ok, 5 CPU fallback, 1 fail)
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>
#include <cui/cui_icons.h>
#include "../include/director_3d_api.h"
#include "../include/director_3d_gpu.h"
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
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------ platform */
static double now_s(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
static double cpu_s(void) {
#ifdef _WIN32
    FILETIME c, e, k, u; ULARGE_INTEGER a, b; GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    a.LowPart = k.dwLowDateTime; a.HighPart = k.dwHighDateTime; b.LowPart = u.dwLowDateTime; b.HighPart = u.dwHighDateTime;
    return (double)(a.QuadPart + b.QuadPart) / 1e7;
#else
    struct rusage r; getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
#endif
}
static double rss_mb(int peak) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS p; if (!GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof p)) return -1;
    return (double)(peak ? p.PeakWorkingSetSize : p.WorkingSetSize) / 1048576.0;
#else
    FILE *f = fopen("/proc/self/status", "r"); char line[256]; double v = -1;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, peak ? "VmHWM:" : "VmRSS:", 6)) { v = atof(line + 6) / 1024.0; break; }
    fclose(f); return v;
#endif
}
static void exe_dir(char *out, size_t cap, const char *argv0) {
    char *s, *b;
#ifdef _WIN32
    wchar_t w[MAX_PATH]; (void)argv0; GetModuleFileNameW(NULL, w, MAX_PATH);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
#else
    snprintf(out, cap, "%s", argv0);
#endif
    s = strrchr(out, '/'); b = strrchr(out, '\\');
    if (b > s) s = b;
    if (s) *s = 0; else snprintf(out, cap, ".");
}
#ifdef _WIN32
#define MODULE_FILE "director_3d.dll"
#define GPU_FILE "bb3d_gpu_r3d.dll"
#else
#define MODULE_FILE "libdirector_3d.so"
#define GPU_FILE "libbb3d_gpu_r3d.so"
#endif

/* ------------------------------------------------------------ strings (EN / FA) */
typedef enum { S_TITLE, S_LANG, S_OPEN3D, S_CLOSE3D, S_MODULE_OFF, S_MODULE_ON, S_SCENES, S_SHOTS, S_OUTLINER, S_PERSP, S_TOP, S_ISO, S_THROUGH,
    S_GRID, S_FRUSTA, S_PATHS, S_SHADOWS, S_RESET, S_SELECT_MOVE, S_ROTATE, S_PREVIEW, S_TIME, S_PLAY, S_PROPS, S_POS, S_YAW, S_FOV, S_FRAMING,
    S_WIDE, S_MEDIUM, S_CLOSE, S_MOVE, S_AMOUNT, S_INTENSITY, S_ON, S_SAVE, S_STORYBOARD, S_GLB, S_CAMPNG, S_AI, S_AI_LOAD, S_AI_RING, S_AI_BACK,
    S_HELP, S_NOSEL, S_SHOTLIST_ONLY, S_ASSUME, S_HEIGHT, S_DIST, S_FOCAL, S_FILL, S_QUALITY, S_REF, S_IMPORT, S_LOADREF, S_OWNER, S_LOCATION, S_COUNT } sid;
static const char *const EN[S_COUNT] = {
    "Blueberry Director Lab — 3D previs (Phase 01R-B)", "فارسی", "Open 3D Director", "Close 3D Director",
    "3D Director module is not loaded. Text shot planning stays available without it.", "3D module loaded", "Scenes", "Shots", "Scene",
    "Perspective", "Top", "Isometric", "Shot camera", "Grid", "Frusta", "Paths", "Shadows", "Reset view", "Select / move", "Rotate",
    "Shot preview", "Time", "Play", "Properties", "Position (m)", "Yaw / pan (deg)", "Vertical FOV (deg)", "Framing", "Wide", "Medium", "Close-up",
    "Camera move", "Amount", "Intensity (relative)", "On", "Save scene JSON", "Export storyboard", "Export GLB", "Camera PNG",
    "Simulated AI workflow (fixtures, no live AI)", "Load approved script + AI scene proposal", "Creator: \"I only have one ring light\"", "Back to built-in scene",
    "LMB: select / drag to move (Shift: up-down) | RMB drag: orbit | MMB or Ctrl+RMB: pan | wheel: zoom | arrows: nudge | Q/E: rotate | F: frame",
    "Nothing selected — click an object, actor, light or camera.", "Approved shot list (text planning, no 3D needed)", "Assumptions",
    "Camera height", "Distance to subject", "≈ FF-equivalent focal*", "Subject height in frame",
    "Quality", "Reference photo", "Import location scene…", "Load reference image…", "Photo-derived rooms (3 owner refs + 1 public domain)", "Location layer" };
static const char *const FA[S_COUNT] = {
    "آزمایشگاه کارگردانی بلوبری — پیش‌نمایش سه‌بعدی (فاز 01R-B)", "English", "باز کردن کارگردان سه‌بعدی", "بستن کارگردان سه‌بعدی",
    "ماژول کارگردان سه‌بعدی بارگذاری نشده است. برنامه‌ریزی متنی نماها بدون آن هم در دسترس است.", "ماژول سه‌بعدی بارگذاری شد", "صحنه‌ها", "نماها", "صحنه",
    "پرسپکتیو", "بالا", "ایزومتریک", "دوربین نما", "شبکه", "مخروط دید", "مسیرها", "سایه‌ها", "بازنشانی دید", "انتخاب / جابه‌جایی", "چرخش",
    "پیش‌نمایش نما", "زمان", "پخش", "ویژگی‌ها", "موقعیت (متر)", "چرخش / پن (درجه)", "میدان دید عمودی (درجه)", "قاب‌بندی", "باز", "متوسط", "نزدیک",
    "حرکت دوربین", "مقدار", "شدت (نسبی)", "روشن", "ذخیره JSON صحنه", "خروجی استوری‌بورد", "خروجی GLB", "تصویر دوربین",
    "گردش کار هوش مصنوعی شبیه‌سازی‌شده (بدون هوش مصنوعی زنده)", "بارگذاری فیلم‌نامه تأییدشده و پیشنهاد صحنه", "سازنده: «فقط یک رینگ‌لایت دارم»", "بازگشت به صحنه پیش‌فرض",
    "کلیک چپ: انتخاب / کشیدن برای جابه‌جایی (Shift: بالا-پایین) | کلیک راست: چرخش دید | کلیک وسط: جابه‌جایی دید | چرخ: بزرگ‌نمایی",
    "چیزی انتخاب نشده — روی شیء، بازیگر، نور یا دوربین کلیک کنید.", "فهرست نماهای تأییدشده (برنامه‌ریزی متنی، بدون سه‌بعدی)", "فرض‌ها",
    "ارتفاع دوربین", "فاصله تا سوژه", "≈ فاصله کانونی معادل*", "ارتفاع سوژه در قاب",
    "کیفیت بالا", "عکس مرجع", "وارد کردن صحنه مکان…", "بارگذاری تصویر مرجع…", "اتاق‌های ساخته‌شده از عکس (۳ مرجع مالک + ۱ مالکیت عمومی)", "لایه مکان" };

typedef struct lab {
    cui_ctx *ui; cui_app *app; int fa, dark;
    char dir[1024], out_dir[1200];
    cui_font f_latin[2], f_fa[2];
    /* module */
    void *mod; const bb3d_api *api; double rss_core, rss_loaded, rss_after_unload, load_ms; char mod_msg[200];
    /* scene */
    bb3d_scene *scene, *r1_backup; bb3d_world *world; int scene_idx; char scene_path[1300]; int ai_mode;
    bb3d_script script; int script_ok; bb3d_revision_report rep; bb3d_world_stats last_stats; char ai_msg[400];
    /* views */
    bb3d_frame vp, pv; cui_texture vp_tex, pv_tex; int vp_tw, vp_th, pv_tw, pv_th; int vp_dirty, pv_dirty;
    cui_rect vp_rect, pv_rect; float scale;
    int view_mode; float yaw, pitch, dist, extent; v3 target;
    bool grid, frusta, paths, shadows;
    int shot; float t; int playing; double play_t0; float play_from;
    uint32_t sel; int tool;
    int drag; float last_mx, last_my, down_mx, down_my; v3 drag_off; int prev_l, prev_r, prev_m; float drag_plane_z;
    double vp_ms, pv_ms; int frames_rendered;
    char status[400];
    /* final validation: quality refinement, reference photo, location import */
    bool hq; int refine_pending; double refine_at; int last_quality;
    bool show_ref; cui_texture ref_tex; int ref_w, ref_h; char ref_msg[400]; char ref_for[1300];
    bb3d_errors import_errs; char import_msg[400];
    /* renderer refinement: optional material/asset packs and optional GPU backend (CPU stays the fallback) */
    const bb3d_api_ext *ext; struct bb3d_matlib *mats; bool use_mats, use_gpu; int gpu_active;
    void *gpu_mod; const bb3d_gpu_backend *gb; bb3d_gpu *gpu; bb3d_gpu_caps gcaps; bb3d_gpu_stats gst; char gpu_msg[300], mat_msg[300];
    bb3d_frame pick_f; int pick_valid;
} lab;
#define T(L, s) ((L)->fa ? FA[s] : EN[s])

static const char *ltype_name(bb3d_light_type t) { static const char *n[] = { "softbox", "ring", "spot", "point", "sun", "panel" }; return (unsigned)t < 6 ? n[t] : "?"; }
static const char *lrole_name(bb3d_light_role r) { static const char *n[] = { "key", "fill", "back", "practical", "ambient" }; return (unsigned)r < 5 ? n[r] : "?"; }
static const char *move_name(bb3d_move_type m) { static const char *n[] = { "static", "push-in", "pull-out", "pan", "orbit", "dolly" }; return (unsigned)m < 6 ? n[m] : "?"; }
#define N_SCENES 7
static const char *SCENE_FILES[N_SCENES] = { "scenes/01_talking_head.json", "scenes/02_cafe_product_demo.json", "scenes/03_outdoor_street.json",
    "locations/owner_01_home_office.plan.json", "locations/owner_02_coffee_shop.plan.json", "locations/owner_03_clothing_boutique.plan.json",
    "locations/supp_cabinet_room_1946.plan.json" };

/* ------------------------------------------------------------ optional packs + GPU backend */
/* Installed packs: packs/INSTALLED lists one pack directory per line (relative to the Lab folder), first = material base.
 * Installing a pack = copying its folder + adding a line; the executable is never rebuilt. */
static void packs_load(lab *L) {
    char p[1300], line[600]; FILE *f; int n = 0;
    L->mats = NULL; L->mat_msg[0] = 0;
    if (!L->ext) { snprintf(L->mat_msg, sizeof L->mat_msg, "module has no extension table: flat colours"); return; }
    snprintf(p, sizeof p, "%s/packs/INSTALLED", L->dir);
    if (!(f = fopen(p, "r"))) { snprintf(L->mat_msg, sizeof L->mat_msg, "no packs installed: flat colours"); return; }
    while (fgets(line, sizeof line, f)) {
        char full[1300], err[256] = ""; size_t k = strlen(line);
        while (k && (line[k - 1] == '\n' || line[k - 1] == '\r' || line[k - 1] == ' ')) line[--k] = 0;
        if (!k || line[0] == '#') continue;
        snprintf(full, sizeof full, "%s/%s", L->dir, line);
        if (!L->mats) { L->mats = L->ext->materials_load(full, err, sizeof err); if (!L->mats) { snprintf(L->mat_msg, sizeof L->mat_msg, "pack %s unusable: %s", line, err); continue; } }
        else if (L->ext->materials_add_pack(L->mats, full, err, sizeof err)) { snprintf(L->mat_msg, sizeof L->mat_msg, "pack %s skipped: %s", line, err); continue; }
        n++;
    }
    fclose(f);
    if (L->mats && !L->mat_msg[0]) L->ext->materials_summary(L->mats, L->mat_msg, sizeof L->mat_msg);
    (void)n;
}
static void gpu_close(lab *L) {
    if (L->gpu && L->gb) L->gb->destroy(L->gpu);
    L->gpu = NULL;
    if (L->gpu_mod) {
#ifdef _WIN32
        FreeLibrary((HMODULE)L->gpu_mod);
#else
        dlclose(L->gpu_mod);
#endif
    }
    L->gpu_mod = NULL; L->gb = NULL; L->gpu_active = 0;
}
/* load the optional GPU backend only when the user selects it; any failure leaves the CPU renderer active */
static int gpu_open(lab *L) {
    char p[1300], err[256] = ""; bb3d_gpu_get_backend_fn fn = NULL;
    if (L->gpu) { L->gpu_active = 1; return 0; }
    snprintf(p, sizeof p, "%s/%s", L->dir, GPU_FILE);
#ifdef _WIN32
    L->gpu_mod = (void *)LoadLibraryA(p);
    if (L->gpu_mod) fn = (bb3d_gpu_get_backend_fn)(void (*)(void))GetProcAddress((HMODULE)L->gpu_mod, BB3D_GPU_GET_BACKEND_SYMBOL);
#else
    L->gpu_mod = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (L->gpu_mod) *(void **)(&fn) = dlsym(L->gpu_mod, BB3D_GPU_GET_BACKEND_SYMBOL);
#endif
    if (!fn) { snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU backend not installed (%s): CPU renderer", GPU_FILE); gpu_close(L); return -1; }
    L->gb = fn();
    if (!L->gb || L->gb->api_version != BB3D_GPU_API_VERSION) { snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU backend API mismatch: CPU renderer"); gpu_close(L); return -1; }
    if (L->gb->precheck(&L->gcaps, err, sizeof err)) { snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU unavailable: %s -> CPU renderer", err); gpu_close(L); return -1; }
    L->gpu = L->gb->create(640, 360, err, sizeof err);
    if (!L->gpu) { snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU init failed: %s -> CPU renderer", err); gpu_close(L); return -1; }
    snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU %s on %s (%s)%s", L->gb->name, L->gcaps.renderer, L->gcaps.version, L->gcaps.software ? " [software]" : "");
    L->gpu_active = 1; return 0;
}

/* ------------------------------------------------------------ module load / unload */
static int module_open(lab *L) {
    char p[1200]; bb3d_get_api_fn fn = NULL; double t0 = now_s();
    if (L->api) return 0;
    L->rss_core = rss_mb(0);
    snprintf(p, sizeof p, "%s/%s", L->dir, MODULE_FILE);
#ifdef _WIN32
    L->mod = (void *)LoadLibraryA(p);
    if (L->mod) fn = (bb3d_get_api_fn)(void (*)(void))GetProcAddress((HMODULE)L->mod, BB3D_GET_API_SYMBOL);
#else
    L->mod = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (L->mod) *(void **)(&fn) = dlsym(L->mod, BB3D_GET_API_SYMBOL);
#endif
    if (!fn) { snprintf(L->mod_msg, sizeof L->mod_msg, "cannot load %s", p); return -1; }
    L->api = fn();
    if (!L->api || L->api->api_version != BB3D_API_VERSION) { snprintf(L->mod_msg, sizeof L->mod_msg, "API version mismatch"); L->api = NULL; return -1; }
    L->load_ms = (now_s() - t0) * 1000.0;
#ifdef _WIN32
    L->ext = (const bb3d_api_ext *)NULL; { bb3d_get_api_ext_fn ef = (bb3d_get_api_ext_fn)(void (*)(void))GetProcAddress((HMODULE)L->mod, BB3D_GET_API_EXT_SYMBOL); if (ef) L->ext = ef(); }
#else
    L->ext = NULL; { bb3d_get_api_ext_fn ef = NULL; *(void **)(&ef) = dlsym(L->mod, BB3D_GET_API_EXT_SYMBOL); if (ef) L->ext = ef(); }
#endif
    if (L->ext && L->ext->ext_version != BB3D_API_EXT_VERSION) L->ext = NULL;
    packs_load(L);
    return 0;
}
static void scene_close(lab *L) {
    if (!L->api) return;
    if (L->vp_tex) { cui_image_destroy(L->ui, L->vp_tex); L->vp_tex = 0; }
    if (L->pv_tex) { cui_image_destroy(L->ui, L->pv_tex); L->pv_tex = 0; }
    if (L->ref_tex) { cui_image_destroy(L->ui, L->ref_tex); L->ref_tex = 0; } L->ref_for[0] = 0; L->ref_msg[0] = 0;
    L->api->frame_free(&L->vp); L->api->frame_free(&L->pv); L->api->frame_free(&L->pick_f); L->pick_valid = 0;
    if (L->gpu && L->gb) L->gb->trim(L->gpu);
    if (L->world) L->api->world_destroy(L->world);
    if (L->scene) L->api->scene_free(L->scene);
    if (L->r1_backup) L->api->scene_free(L->r1_backup);
    L->world = NULL; L->scene = NULL; L->r1_backup = NULL; L->sel = 0;
}
static void module_close(lab *L) {
    scene_close(L);
    gpu_close(L);
    if (L->mats && L->ext) L->ext->materials_free(L->mats);
    L->mats = NULL; L->ext = NULL;
    if (L->mod) {
#ifdef _WIN32
        FreeLibrary((HMODULE)L->mod);
#else
        dlclose(L->mod);
#endif
    }
    L->mod = NULL; L->api = NULL;
    L->rss_after_unload = rss_mb(0);
    snprintf(L->mod_msg, sizeof L->mod_msg, "3D module unloaded: RSS %.1f MB (core only before load: %.1f MB, with scene: %.1f MB)", L->rss_after_unload, L->rss_core, L->rss_loaded);
}
static void reset_view(lab *L) {
    const bb3d_scene *s = L->scene; float ext = s ? fmaxf(s->room.width, s->room.depth) : 6;
    L->yaw = 28; L->pitch = 30; L->target = v3make(0, s && s->room.indoor ? 0.3f : 1.0f, 0.9f);
    L->dist = s && s->room.indoor ? ext * 1.25f : ext * 0.75f; L->extent = ext + 0.6f;
    L->vp_dirty = L->pv_dirty = 1;
}
static int scene_open_path(lab *L, const char *path) {
    bb3d_errors e; char dir[1300]; char *sl;
    if (!L->api && module_open(L)) return -1;
    scene_close(L);
    L->scene = L->api->scene_new(); L->world = L->api->world_create();
    snprintf(L->scene_path, sizeof L->scene_path, "%s", path);
    if (L->api->scene_load(L->scene, path, &e)) {
        snprintf(L->status, sizeof L->status, "Invalid scene %s: %s", path, e.n ? e.msg[0] : "?");
        L->api->scene_free(L->scene); L->scene = NULL; return -1;
    }
    snprintf(dir, sizeof dir, "%s", path); sl = strrchr(dir, '/'); if (!sl) sl = strrchr(dir, '\\'); if (sl) *sl = 0;
    L->api->world_set_base_dir(L->world, dir);
    if (L->ext && L->use_mats) L->ext->world_set_materials(L->world, L->mats);
    L->shot = 0; L->t = 0; L->playing = 0; L->sel = 0;
    reset_view(L);
    L->rss_loaded = rss_mb(0);
    snprintf(L->status, sizeof L->status, "Opened %s (rev %d)", L->scene->scene_id, L->scene->revision);
    return 0;
}
static int scene_open(lab *L, int idx) {
    char p[1300];
    L->scene_idx = idx; L->ai_mode = 0;
    snprintf(p, sizeof p, "%s/%s", L->dir, SCENE_FILES[idx]);
    return scene_open_path(L, p);
}

/* ------------------------------------------------------------ views and picking */
static void current_view(lab *L, bb3d_view *v, int w, int h) {
    float aspect = (float)w / (float)(h > 0 ? h : 1);
    switch (L->view_mode) {
    case 1: L->api->view_top(v, L->target, L->extent, aspect); break;
    case 2: L->api->view_iso(v, L->target, L->extent, aspect); break;
    case 3: { bb3d_cam_state cs; L->api->shot_camera(L->scene, &L->scene->shots[L->shot], L->t, &cs); cs.aspect = aspect; L->api->view_shot(v, &cs); break; }
    default: L->api->view_orbit(v, L->target, L->yaw, L->pitch, L->dist, 50, aspect); break;
    }
}
static void upload(lab *L, bb3d_frame *f, cui_texture *tex, int *tw, int *th) {
    if (!*tex || *tw != f->w || *th != f->h) { if (*tex) cui_image_destroy(L->ui, *tex); *tex = cui_image_create(L->ui, f->w, f->h, f->rgba); *tw = f->w; *th = f->h; }
    else cui_image_update(L->ui, *tex, 0, 0, f->w, f->h, f->rgba, f->w * 4);
}
static void render_viewport_q(lab *L, int quality);
static void render_viewport(lab *L) { render_viewport_q(L, 0); }
static void render_viewport_q(lab *L, int quality) {
    int W = (int)(L->vp_rect.w * L->scale), H = (int)(L->vp_rect.h * L->scale); bb3d_render_opts o; double t0;
    if (W < 16 || H < 16 || !L->scene) return;
    if (!L->vp.rgba || L->vp.w != W || L->vp.h != H) { L->api->frame_free(&L->vp); if (L->api->frame_alloc(&L->vp, W, H)) return; }
    t0 = now_s();
    L->api->world_sync(L->world, L->scene, L->shot, L->t, &L->last_stats);
    memset(&o, 0, sizeof o);
    current_view(L, &o.view, W, H);
    o.flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS | BB3D_DRAW_AXES | BB3D_DRAW_LIGHT_DIRS | BB3D_DRAW_SELECTION;
    if (L->grid) o.flags |= BB3D_DRAW_GRID;
    if (L->frusta) o.flags |= BB3D_DRAW_FRUSTA;
    if (L->paths) o.flags |= BB3D_DRAW_CAM_PATHS | BB3D_DRAW_ACTOR_PATHS;
    if (L->shadows) o.flags |= BB3D_DRAW_SHADOWS;
    if (quality) o.flags |= BB3D_DRAW_QUALITY;
    o.shot = L->shot; o.time_s = L->t; o.selected = L->sel;
    o.exclude_camera = L->view_mode == 3 ? 0 : -1;
    if (L->view_mode == 3) { int ci; for (ci = 0; ci < L->scene->n_cameras; ci++) if (!strcmp(L->scene->cameras[ci].id, L->scene->shots[L->shot].camera)) o.exclude_camera = ci; o.flags &= ~(unsigned)BB3D_DRAW_FRUSTA; }
    L->pick_valid = 0;
    if (L->gpu_active && L->gpu) {   /* optional GPU backend: overview presentation lighting except in the camera view */
        if (L->gb->render(L->gpu, L->world, L->scene, &o, L->view_mode != 3, &L->vp, &L->gst)) { snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU render failed -> CPU renderer"); gpu_close(L); L->use_gpu = false; L->api->render(L->world, L->scene, &o, &L->vp); }
    } else L->api->render(L->world, L->scene, &o, &L->vp);
    L->vp_ms = (now_s() - t0) * 1000.0; L->frames_rendered++;
    upload(L, &L->vp, &L->vp_tex, &L->vp_tw, &L->vp_th);
    L->vp_dirty = 0;
}
static void render_preview_q(lab *L, int quality) {
    int H = (int)(L->pv_rect.h * L->scale); double t0;
    if (H < 32 || !L->scene) return;
    t0 = now_s();
    if (L->gpu_active && L->gpu && L->gb->render_shot(L->gpu, L->world, L->scene, L->shot, L->t, H, BB3D_DRAW_SAFE_GUIDES | (quality ? BB3D_DRAW_QUALITY : 0), &L->pv, &L->gst) == 0) {}
    else if (L->gpu_active && L->gpu) {   /* GPU preview failure: same rule as the viewport - drop the backend, CPU renders both */
        snprintf(L->gpu_msg, sizeof L->gpu_msg, "GPU preview render failed -> CPU renderer"); gpu_close(L); L->use_gpu = false; L->vp_dirty = 1;
        if (L->api->render_shot(L->world, L->scene, L->shot, L->t, H, BB3D_DRAW_SAFE_GUIDES | (quality ? BB3D_DRAW_QUALITY : 0), &L->pv)) return;
    }
    else if (L->api->render_shot(L->world, L->scene, L->shot, L->t, H, BB3D_DRAW_SAFE_GUIDES | (quality ? BB3D_DRAW_QUALITY : 0), &L->pv)) return;
    L->pv_ms = (now_s() - t0) * 1000.0;
    upload(L, &L->pv, &L->pv_tex, &L->pv_tw, &L->pv_th);
    L->pv_dirty = 0;
}
static void render_preview(lab *L) { render_preview_q(L, 0); }
static float *entity_pos(lab *L, uint32_t e) {
    int k = BB3D_ENTITY_KIND(e), i = BB3D_ENTITY_INDEX(e); bb3d_scene *s = L->scene;
    if (k == BB3D_KIND_OBJECT && i < s->n_objects) return s->objects[i].pos;
    if (k == BB3D_KIND_ACTOR && i < s->n_actors) return s->actors[i].pos;
    if (k == BB3D_KIND_LIGHT && i < s->n_lights) return s->lights[i].pos;
    if (k == BB3D_KIND_CAMERA && i < s->n_cameras) return s->cameras[i].pos;
    return NULL;
}
static const char *entity_name(lab *L, uint32_t e, char *buf, int cap) {
    int k = BB3D_ENTITY_KIND(e), i = BB3D_ENTITY_INDEX(e); bb3d_scene *s = L->scene;
    const char *kind = k == BB3D_KIND_OBJECT ? "object" : k == BB3D_KIND_ACTOR ? "actor" : k == BB3D_KIND_LIGHT ? "light" : k == BB3D_KIND_CAMERA ? "camera" : "?";
    const char *id = k == BB3D_KIND_OBJECT ? s->objects[i].id : k == BB3D_KIND_ACTOR ? s->actors[i].id : k == BB3D_KIND_LIGHT ? s->lights[i].id : k == BB3D_KIND_CAMERA ? s->cameras[i].id : "";
    snprintf(buf, (size_t)cap, "%s: %s", kind, id); return buf;
}
static void entity_moved(lab *L, uint32_t e, float dx, float dy, float dz) {
    int k = BB3D_ENTITY_KIND(e), i = BB3D_ENTITY_INDEX(e), j; bb3d_scene *s = L->scene;
    float *p = entity_pos(L, e);
    if (!p) return;
    p[0] += dx; p[1] += dy; p[2] += dz;
    if (k == BB3D_KIND_OBJECT && s->objects[i].origin) { s->objects[i].pv_pos.prov = BB3D_PROV_USER_PROVIDED; s->objects[i].pv_pos.conf = 0.9f; s->objects[i].pv_pos.set = 1; }
    if (p[2] < 0 && k != BB3D_KIND_LIGHT) p[2] = 0;
    if (k == BB3D_KIND_ACTOR) for (j = 0; j < s->actors[i].n_path; j++) { s->actors[i].path[j].pos[0] += dx; s->actors[i].path[j].pos[1] += dy; }
    L->vp_dirty = L->pv_dirty = 1;
}
static void entity_rotate(lab *L, uint32_t e, float deg) {
    int k = BB3D_ENTITY_KIND(e), i = BB3D_ENTITY_INDEX(e); bb3d_scene *s = L->scene; float *pos = NULL, *tg = NULL;
    if (k == BB3D_KIND_OBJECT) s->objects[i].rot[0] = fmodf(s->objects[i].rot[0] + deg, 360.0f);
    else if (k == BB3D_KIND_ACTOR) s->actors[i].yaw = fmodf(s->actors[i].yaw + deg, 360.0f);
    else if (k == BB3D_KIND_LIGHT) { pos = s->lights[i].pos; tg = s->lights[i].target; }
    else if (k == BB3D_KIND_CAMERA) { pos = s->cameras[i].pos; tg = s->cameras[i].target; }
    if (pos) {   /* pan the aim around the fixture / camera position */
        float c = cosf(BB3D_DEG2RAD(deg)), sn = sinf(BB3D_DEG2RAD(deg)), dx = tg[0] - pos[0], dy = tg[1] - pos[1];
        tg[0] = pos[0] + dx * c - dy * sn; tg[1] = pos[1] + dx * sn + dy * c;
    }
    L->vp_dirty = L->pv_dirty = 1;
}
static int ray_plane(lab *L, float mx, float my, float z, v3 *hit) {
    bb3d_view v; v3 o, d; int W = L->vp.w, H = L->vp.h; float t;
    current_view(L, &v, W, H);
    L->api->unproject_ray(&v, W, H, mx * L->scale, my * L->scale, &o, &d);
    if (fabsf(d.z) < 1e-5f) return -1;
    t = (z - o.z) / d.z; if (t < 0) return -1;
    *hit = v3add(o, v3scale(d, t)); return 0;
}
static uint32_t pick(lab *L, float mx, float my) {
    int x = (int)(mx * L->scale), y = (int)(my * L->scale); uint32_t id; const bb3d_frame *src = &L->vp;
    if (!L->vp.ids || x < 0 || y < 0 || x >= L->vp.w || y >= L->vp.h) return 0;
    if (L->gpu_active && L->gpu) {   /* GPU frames carry no ids: one CPU id pass of the same view, on demand (same picking semantics) */
        if (!L->pick_valid) {
            bb3d_render_opts o; memset(&o, 0, sizeof o);
            if (!L->pick_f.rgba || L->pick_f.w != L->vp.w || L->pick_f.h != L->vp.h) { L->api->frame_free(&L->pick_f); if (L->api->frame_alloc(&L->pick_f, L->vp.w, L->vp.h)) return 0; }
            current_view(L, &o.view, L->vp.w, L->vp.h);
            o.flags = BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS; o.shot = L->shot; o.time_s = L->t; o.exclude_camera = -1;
            L->api->render(L->world, L->scene, &o, &L->pick_f); L->pick_valid = 1;
        }
        src = &L->pick_f;
    }
    id = src->ids[y * src->w + x];
    if (!id) return 0;
    id -= 1;
    return BB3D_ENTITY_KIND(id) == BB3D_KIND_ROOM ? 0 : id;
}
static void viewport_input(lab *L, cui_canvas_result r) {
    cui_ctx *ui = L->ui; int l = cui_mouse_down(ui, CUI_MOUSE_LEFT), rb = cui_mouse_down(ui, CUI_MOUSE_RIGHT), mb = cui_mouse_down(ui, CUI_MOUSE_MIDDLE);
    int mods = cui_key_mods(ui); float mx = r.mouse.x, my = r.mouse.y, dx = mx - L->last_mx, dy = my - L->last_my;
    int inside = mx >= 0 && my >= 0 && mx < r.rect.w && my < r.rect.h;
    cui_id wid = cui_make_id(ui, "vp_wheel"); cui_vec2 wheel;
    if (cui_wheel_take(ui, wid, &wheel)) {
        float k = powf(1.15f, -wheel.y);
        if (L->view_mode == 0) L->dist = bb3d_clampf(L->dist * k, 0.5f, 80); else L->extent = bb3d_clampf(L->extent * k, 0.5f, 80);
        L->vp_dirty = 1;
    }
    /* press */
    if (inside && ((l && !L->prev_l) || (rb && !L->prev_r) || (mb && !L->prev_m)) && !L->drag) {
        L->down_mx = mx; L->down_my = my;
        if (l && !(mods & CUI_MOD_CTRL)) {
            uint32_t hit = pick(L, mx, my);
            if (hit && hit == L->sel && L->view_mode != 3) {
                float *p = entity_pos(L, hit); v3 h;
                L->drag = L->tool == 1 ? 4 : 3; L->drag_plane_z = p ? p[2] : 0;
                {   /* drag on the horizontal plane through the grabbed point (ray vs. entity bounds), so it stays under the cursor */
                    bb3d_view v; v3 o, d, lo, hi; float t0 = 0, t1 = 1e9f; int a, ok = !L->api->entity_bounds(L->world, hit, &lo, &hi);
                    current_view(L, &v, L->vp.w, L->vp.h);
                    L->api->unproject_ray(&v, L->vp.w, L->vp.h, mx * L->scale, my * L->scale, &o, &d);
                    for (a = 0; a < 3 && ok; a++) {
                        float oo = a == 0 ? o.x : a == 1 ? o.y : o.z, dd = a == 0 ? d.x : a == 1 ? d.y : d.z, l0 = a == 0 ? lo.x : a == 1 ? lo.y : lo.z, h0 = a == 0 ? hi.x : a == 1 ? hi.y : hi.z;
                        if (fabsf(dd) < 1e-8f) { if (oo < l0 || oo > h0) ok = 0; continue; }
                        { float ta = (l0 - oo) / dd, tb = (h0 - oo) / dd; if (ta > tb) { float x = ta; ta = tb; tb = x; } if (ta > t0) t0 = ta; if (tb < t1) t1 = tb; }
                    }
                    if (ok && t0 <= t1) L->drag_plane_z = o.z + d.z * t0;
                }
                if (L->drag == 3 && p && !ray_plane(L, mx, my, L->drag_plane_z, &h)) L->drag_off = v3make(p[0] - h.x, p[1] - h.y, 0);
            } else L->drag = 10; /* click-select candidate, becomes orbit if moved */
        } else if (mb || (rb && (mods & CUI_MOD_CTRL)) || (l && (mods & CUI_MOD_CTRL))) L->drag = 2;
        else if (rb) L->drag = 1;
    }
    /* drag */
    if (L->drag && (dx != 0 || dy != 0)) {
        if (L->drag == 10 && fabsf(mx - L->down_mx) + fabsf(my - L->down_my) > 4) L->drag = 1;
        if (L->drag == 1 && L->view_mode == 0) { L->yaw -= dx * 0.4f; L->pitch = bb3d_clampf(L->pitch + dy * 0.3f, -5, 89); L->vp_dirty = 1; }
        else if (L->drag == 1 || L->drag == 2) {
            float k = (L->view_mode == 0 ? L->dist * 0.0018f : L->extent / (r.rect.h > 1 ? r.rect.h : 1));
            float cy = cosf(BB3D_DEG2RAD(L->view_mode == 1 ? 0 : L->view_mode == 2 ? 45 : L->yaw)), sy = sinf(BB3D_DEG2RAD(L->view_mode == 1 ? 0 : L->view_mode == 2 ? 45 : L->yaw));
            L->target.x += (-dx * cy - dy * sy) * k; L->target.y += (-dx * sy + dy * cy) * k; L->vp_dirty = 1;
        } else if (L->drag == 3) {
            float *p = entity_pos(L, L->sel); v3 h;
            if (p && (mods & CUI_MOD_SHIFT)) entity_moved(L, L->sel, 0, 0, -dy * 0.01f);
            else if (p && !ray_plane(L, mx, my, L->drag_plane_z, &h)) entity_moved(L, L->sel, h.x + L->drag_off.x - p[0], h.y + L->drag_off.y - p[1], 0);
        } else if (L->drag == 4) entity_rotate(L, L->sel, -dx * 0.6f);
    }
    /* release */
    if (L->drag && !l && !rb && !mb) {
        if (L->drag == 10) { L->sel = pick(L, mx, my); L->vp_dirty = 1; }
        L->drag = 0;
    }
    L->prev_l = l; L->prev_r = rb; L->prev_m = mb; L->last_mx = mx; L->last_my = my;
    if (r.hovered && L->sel && !cui_wants_keyboard(ui)) {
        float step = (mods & CUI_MOD_SHIFT) ? 0.25f : 0.05f;
        if (cui_key_pressed(ui, CUI_KEY_LEFT)) entity_moved(L, L->sel, -step, 0, 0);
        if (cui_key_pressed(ui, CUI_KEY_RIGHT)) entity_moved(L, L->sel, step, 0, 0);
        if (cui_key_pressed(ui, CUI_KEY_UP)) entity_moved(L, L->sel, 0, step, 0);
        if (cui_key_pressed(ui, CUI_KEY_DOWN)) entity_moved(L, L->sel, 0, -step, 0);
        if (cui_key_pressed(ui, CUI_KEY_Q)) entity_rotate(L, L->sel, 5);
        if (cui_key_pressed(ui, CUI_KEY_E)) entity_rotate(L, L->sel, -5);
        if (cui_key_pressed(ui, CUI_KEY_F)) { v3 lo, hi; if (!L->api->entity_bounds(L->world, L->sel, &lo, &hi)) { L->target = v3scale(v3add(lo, hi), 0.5f); L->vp_dirty = 1; } }
    }
    if (r.hovered && cui_key_pressed(ui, CUI_KEY_R) && !cui_wants_keyboard(ui)) reset_view(L);
}

typedef struct { cui_texture tex; int w, h; cui_id wheel; int mode; } img_paint;
static void paint_image(cui_ctx *ui, cui_rect r, void *user) {
    img_paint *p = (img_paint *)user; cui_rect uv = { 0, 0, 1, 1 };
    if (p->wheel) cui_wheel_region(ui, p->wheel, r);
    cui_draw_rect(ui, r, CUI_CORNERS(6), (cui_color){ 20, 22, 26, 255 });
    if (p->tex) {
        cui_rect d = r;
        if (p->mode == 1) {  /* letterbox preserving the frame aspect */
            float a = (float)p->w / (float)p->h, ra = r.w / r.h;
            if (a < ra) { d.w = r.h * a; d.x = r.x + (r.w - d.w) * 0.5f; } else { d.h = r.w / a; d.y = r.y + (r.h - d.h) * 0.5f; }
        }
        cui_draw_image(ui, p->tex, d, uv, CUI_CORNERS(6), (cui_color){ 255, 255, 255, 255 });
    }
}


/* ------------------------------------------------------------ reference photo (loaded at runtime, never bundled) */
static int file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return 0; fclose(f); return 1; }
static void ref_load_path(lab *L, const char *path, const char *expect_sha) {
    int w = 0, h = 0; char hex[65]; cui_texture t; const char *b = strrchr(path, '/'), *b2 = strrchr(path, '\\');
    if (b2 > b) b = b2;
    b = b ? b + 1 : path;
    if (L->ref_tex) { cui_image_destroy(L->ui, L->ref_tex); L->ref_tex = 0; }
    t = cui_image_load(L->ui, path, &w, &h);
    if (!t) { snprintf(L->ref_msg, sizeof L->ref_msg, "Cannot decode %s (PNG/JPEG expected).", b); return; }
    L->ref_tex = t; L->ref_w = w; L->ref_h = h;
    if (expect_sha && expect_sha[0] && L->api && !L->api->sha256_file(path, hex) && strcmp(hex, expect_sha))
        snprintf(L->ref_msg, sizeof L->ref_msg, "%s (%dx%d) — SHA-256 differs from the location layer (%.12s… vs %.12s…): not the photo it was derived from?", b, w, h, hex, expect_sha);
    else snprintf(L->ref_msg, sizeof L->ref_msg, "%s (%dx%d)%s — local file, not redistributed", b, w, h, expect_sha && expect_sha[0] ? ", SHA-256 verified" : "");
}
static void ref_auto(lab *L) {
    const bb3d_photo *ph; char p[1600], ldir[700]; char *sl;
    if (!L->scene) return;
    if (!strcmp(L->ref_for, L->scene_path)) return;
    snprintf(L->ref_for, sizeof L->ref_for, "%s", L->scene_path);
    if (L->ref_tex) { cui_image_destroy(L->ui, L->ref_tex); L->ref_tex = 0; }
    if (!L->scene->loc.present || L->scene->loc.n_photos < 1) {
        snprintf(L->ref_msg, sizeof L->ref_msg, L->fa ? "این صحنه از عکس ساخته نشده و عکس مرجع ندارد." : "This scene is not photo-derived: no reference photo.");
        return;
    }
    ph = &L->scene->loc.photos[0];
    snprintf(p, sizeof p, "%s/refs/%s", L->dir, ph->file);
    if (!file_exists(p)) {
        snprintf(ldir, sizeof ldir, "%s", L->scene->loc.path); sl = strrchr(ldir, '/'); if (!sl) sl = strrchr(ldir, '\\'); if (sl) *sl = 0; else ldir[0] = 0;
        snprintf(p, sizeof p, "%s/%s", ldir[0] ? ldir : ".", ph->file);
    }
    if (file_exists(p)) { ref_load_path(L, p, ph->sha256); return; }
    snprintf(L->ref_msg, sizeof L->ref_msg, L->fa ? "عکس مرجع موجود نیست (منتشر نمی‌شود). فایل %s را در پوشه refs کنار برنامه بگذارید یا «بارگذاری تصویر مرجع» را بزنید. SHA-256: %.16s…"
                                              : "Reference photo not present (owner photos are not redistributed). Put %s in the refs folder next to director_lab.exe, or use Load reference image. SHA-256 %.16s…",
             ph->file, ph->sha256);
}
/* ------------------------------------------------------------ Import Location Scene */
static int import_location(lab *L, const char *path) {
    bb3d_scene *ns; bb3d_errors e; char dir[1300]; char *sl; const char *b = strrchr(path, '/'), *b2 = strrchr(path, '\\');
    if (b2 > b) b = b2;
    b = b ? b + 1 : path;
    if (!L->api && module_open(L)) return -1;
    ns = L->api->scene_new();
    memset(&e, 0, sizeof e);
    if (L->api->location_import(ns, path, &e)) {
        L->import_errs = e;
        snprintf(L->import_msg, sizeof L->import_msg, L->fa ? "وارد کردن ناموفق: %d مشکل در %s" : "Import failed: %d problem(s) in %s", e.n, b);
        L->api->scene_free(ns); return -1;
    }
    scene_close(L);
    L->scene = ns; L->world = L->api->world_create();
    snprintf(L->scene_path, sizeof L->scene_path, "%s", path);
    snprintf(dir, sizeof dir, "%s", path); sl = strrchr(dir, '/'); if (!sl) sl = strrchr(dir, '\\'); if (sl) *sl = 0; else snprintf(dir, sizeof dir, ".");
    L->api->world_set_base_dir(L->world, dir);
    if (L->ext && L->use_mats) L->ext->world_set_materials(L->world, L->mats);
    L->scene_idx = -1; L->ai_mode = 0; L->shot = 0; L->t = 0; L->playing = 0; L->sel = 0; L->import_errs.n = 0;
    reset_view(L);
    { int i, nl = 0; for (i = 0; i < ns->n_objects; i++) nl += ns->objects[i].origin;
      snprintf(L->import_msg, sizeof L->import_msg, L->fa ? "مکان «%s» وارد شد: %d شیء؛ برنامه نمای اولیه (مجری، گوشی روی سه‌پایه، رینگ‌لایت، ۳ نما) اضافه شد."
                                                         : "Imported location \"%s\": %d objects; starter plan added (presenter, phone on tripod, ring light, 3 shots).", ns->loc.id, nl); }
    snprintf(L->status, sizeof L->status, "Imported %s", b);
    return 0;
}

/* ------------------------------------------------------------ AI workflow */
static void ai_load(lab *L) {
    char p[1300]; bb3d_errors e;
    snprintf(p, sizeof p, "%s/fixtures/ai/cafe_approved_script.json", L->dir);
    L->script_ok = !L->api->script_load(&L->script, p, &e);
    snprintf(p, sizeof p, "%s/fixtures/ai/cafe_scene_proposal_r1.json", L->dir);
    if (scene_open_path(L, p)) { snprintf(L->ai_msg, sizeof L->ai_msg, "proposal rejected by validation"); return; }
    L->ai_mode = 1; L->scene_idx = 1;
    if (L->script_ok && L->api->script_check(&L->script, L->scene, &e)) snprintf(L->ai_msg, sizeof L->ai_msg, "script mismatch: %s", e.msg[0]);
    else snprintf(L->ai_msg, sizeof L->ai_msg, "Approved script %s + AI scene proposal r%d validated (untrusted input). Lights: 2 softboxes + practical.", L->script.script_id, L->scene->revision);
}
static void ai_ring_only(lab *L) {
    char p[1300]; bb3d_errors e; bb3d_constraint c; bb3d_scene *r2; bb3d_world_stats before = L->last_stats, after;
    if (!L->scene || L->ai_mode != 1) return;
    snprintf(p, sizeof p, "%s/fixtures/ai/cafe_constraint_ring_only.json", L->dir);
    if (L->api->constraint_load(&c, p, &e)) { snprintf(L->ai_msg, sizeof L->ai_msg, "constraint: %s", e.msg[0]); return; }
    r2 = L->api->scene_new();
    if (L->api->apply_constraint(L->scene, &c, r2, &L->rep, &e)) { snprintf(L->ai_msg, sizeof L->ai_msg, "revision failed: %s", e.n ? e.msg[0] : "?"); L->api->scene_free(r2); return; }
    if (L->r1_backup) L->api->scene_free(L->r1_backup);
    L->r1_backup = L->scene; L->scene = r2; L->ai_mode = 2; L->sel = 0;
    L->api->world_sync(L->world, L->scene, L->shot, L->t, &after);
    snprintf(L->ai_msg, sizeof L->ai_msg, "Revision r%d: removed %d, added %d, modified %d, unchanged %d entities. Geometry: %d new meshes, %d reused (r1 had %d).",
             L->scene->revision, L->rep.removed, L->rep.added, L->rep.modified, L->rep.unchanged, after.meshes_generated, after.meshes_reused, before.instances);
    snprintf(L->status, sizeof L->status, "%s rev %d (simulated AI revision)", L->scene->scene_id, L->scene->revision);
    L->vp_dirty = L->pv_dirty = 1;
}

/* ------------------------------------------------------------ panels */
static void panel_left(lab *L) {
    cui_ctx *ui = L->ui; bb3d_scene *s = L->scene; int i; char buf[200];
    static const char *scenes_en[N_SCENES] = { "Talking head", "Cafe product", "Outdoor walk", "Home office", "Coffee shop", "Clothing boutique", "Cabinet Room 1946 (public domain, 2 photos)" };
    static const char *scenes_fa[N_SCENES] = { "گفت‌وگوی رو به دوربین", "محصول در کافه", "پیاده‌روی بیرونی", "دفتر کار خانگی", "کافه", "بوتیک لباس", "اتاق کابینه ۱۹۴۶ (مالکیت عمومی، ۲ عکس)" };
    cui_column(ui, .width = CUI_PX(270), .height = CUI_FILL, .gap = 6, .scroll_y = true, .id = "left") {
        cui_label(ui, T(L, S_SCENES));
        for (i = 0; i < 3; i++) if (cui_list_item(ui, L->fa ? scenes_fa[i] : scenes_en[i], .icon = CUI_ICON_LAYERS, .selected = L->scene_idx == i && !L->ai_mode)) scene_open(L, i);
        cui_text(ui, T(L, S_OWNER), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        for (i = 3; i < N_SCENES; i++) if (cui_list_item(ui, L->fa ? scenes_fa[i] : scenes_en[i], .icon = CUI_ICON_IMAGE, .selected = L->scene_idx == i && !L->ai_mode)) scene_open(L, i);
        if (cui_button(ui, T(L, S_IMPORT), .icon = CUI_ICON_UPLOAD, .size = CUI_SIZE_SM, .full_width = true)) {
            char path[1300] = ""; cui_file_dialog_opts fo; memset(&fo, 0, sizeof fo);
            fo.kind = CUI_FILE_OPEN; fo.title = "Import location scene (blueberry.director3d.location JSON)"; fo.filter_name = "Location JSON"; fo.filter = "json";
            if (L->app && cui_app_file_dialog(L->app, &fo, path, sizeof path)) import_location(L, path);
        }
        if (L->import_msg[0]) cui_text(ui, L->import_msg, .size = 12, .color = L->import_errs.n ? CUI_COLOR_DANGER : CUI_COLOR_TEXT_SECONDARY);
        for (i = 0; i < L->import_errs.n && i < 10; i++) cui_text(ui, L->import_errs.msg[i], .size = 11, .color = CUI_COLOR_DANGER);
        if (!s) return;
        cui_separator(ui);
        cui_text(ui, L->fa ? s->title.fa : s->title.en, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        cui_textf(ui, "rev %d  •  %s", s->revision, s->provenance);
        if (s->loc.present) {
            int no = 0; for (i = 0; i < s->n_objects; i++) no += s->objects[i].origin;
            cui_textf(ui, "%s: %s r%d · %d objects · %s", T(L, S_LOCATION), s->loc.id, s->loc.revision, no, s->loc.gen_kind);
            if (s->loc.summary.en[0]) cui_text(ui, L->fa && s->loc.summary.fa[0] ? s->loc.summary.fa : s->loc.summary.en, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY);
        }
        cui_label(ui, T(L, S_SHOTS));
        for (i = 0; i < s->n_shots; i++) {
            const bb3d_shot *sh = &s->shots[i];
            snprintf(buf, sizeof buf, "%s · %s · %.0fs", L->api && sh->framing ? (sh->framing == BB3D_FRAMING_WIDE ? T(L, S_WIDE) : sh->framing == BB3D_FRAMING_MEDIUM ? T(L, S_MEDIUM) : T(L, S_CLOSE)) : "custom", move_name(sh->move.type), (double)sh->duration_s);
            if (cui_list_item(ui, L->fa ? sh->name.fa : sh->name.en, .icon = CUI_ICON_CAMERA, .subtitle = buf, .selected = L->shot == i)) { L->shot = i; L->t = 0; L->playing = 0; L->vp_dirty = L->pv_dirty = 1; }
        }
        cui_label(ui, T(L, S_OUTLINER));
#define ENTRY(kind, idx, title, ic) do { uint32_t e_ = BB3D_ENTITY(kind, idx); if (cui_list_item(ui, title, .icon = ic, .selected = L->sel == e_)) { L->sel = e_; L->vp_dirty = 1; } } while (0)
        for (i = 0; i < s->n_actors; i++) ENTRY(BB3D_KIND_ACTOR, i, s->actors[i].id, CUI_ICON_USER);
        for (i = 0; i < s->n_cameras; i++) ENTRY(BB3D_KIND_CAMERA, i, s->cameras[i].id, CUI_ICON_CAMERA);
        for (i = 0; i < s->n_lights; i++) ENTRY(BB3D_KIND_LIGHT, i, s->lights[i].id, CUI_ICON_SUN);
        for (i = 0; i < s->n_objects; i++) ENTRY(BB3D_KIND_OBJECT, i, s->objects[i].id, CUI_ICON_BOX);
#undef ENTRY
        if (s->n_assumptions) {
            cui_label(ui, T(L, S_ASSUME));
            for (i = 0; i < s->n_assumptions; i++) cui_text(ui, L->fa ? s->assumptions[i].text.fa : s->assumptions[i].text.en, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        }
    }
}
static void panel_props(lab *L) {
    cui_ctx *ui = L->ui; bb3d_scene *s = L->scene; char buf[200]; int k, i; double v;
    if (!L->sel) { cui_muted(ui, T(L, S_NOSEL)); return; }
    k = BB3D_ENTITY_KIND(L->sel); i = BB3D_ENTITY_INDEX(L->sel);
    cui_label(ui, entity_name(L, L->sel, buf, sizeof buf));
    {
        float *p = entity_pos(L, L->sel); int a;
        cui_text(ui, T(L, S_POS), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        if (p) for (a = 0; a < 3; a++) {
            static const char *ids[3] = { "px", "py", "pz" }, *ax[3] = { "X", "Y", "Z" };
            v = p[a];
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                cui_text(ui, ax[a], .size = 12);
                if (cui_number(ui, ids[a], &v, -50, 50, .step = 0.05, .decimals = 2, .suffix = "m", .width = CUI_FILL)) { float d[3] = {0, 0, 0}; d[a] = (float)v - p[a]; entity_moved(L, L->sel, d[0], d[1], d[2]); }
            }
        }
    }
    if (k == BB3D_KIND_OBJECT && s->objects[i].origin) {
        const bb3d_object *ob = &s->objects[i];
        cui_textf(ui, "%s · %s", T(L, S_LOCATION), ob->label[0] ? ob->label : ob->asset);
        cui_textf(ui, "pos: %s %.0f%% · size: %s %.0f%%", L->api->prov_name((bb3d_prov)ob->pv_pos.prov), (double)(ob->pv_pos.conf * 100),
                  ob->pv_scale.set ? L->api->prov_name((bb3d_prov)ob->pv_scale.prov) : "nominal", (double)(ob->pv_scale.conf * 100));
        if (ob->material[0]) cui_text(ui, ob->material, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY);
        if (ob->note[0]) cui_text(ui, ob->note, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY);
    }
    if (k == BB3D_KIND_OBJECT) { float y = s->objects[i].rot[0]; if (cui_slider(ui, T(L, S_YAW), &y, -180, 180, .show_value = true, .width = CUI_FILL)) { s->objects[i].rot[0] = y; L->vp_dirty = L->pv_dirty = 1; } }
    if (k == BB3D_KIND_ACTOR) {
        static const char *poses[5] = { "standing", "sitting", "talking", "pointing", "walking" }; int pi = (int)s->actors[i].pose; float y = s->actors[i].yaw;
        if (cui_slider(ui, T(L, S_YAW), &y, -180, 180, .show_value = true, .width = CUI_FILL)) { s->actors[i].yaw = y; L->vp_dirty = L->pv_dirty = 1; }
        if (cui_select(ui, "pose", poses, 5, &pi, .label = "pose", .width = CUI_FILL)) { s->actors[i].pose = (bb3d_pose)pi; L->vp_dirty = L->pv_dirty = 1; }
    }
    if (k == BB3D_KIND_LIGHT) {
        bb3d_light *l = &s->lights[i]; bool on = l->enabled != 0;
        cui_textf(ui, "%s · %s · %.0f K", ltype_name(l->type), lrole_name(l->role), (double)l->color_temp_k);
        if (cui_slider(ui, T(L, S_INTENSITY), &l->intensity, 0, 3, .show_value = true, .format = "%.2f", .width = CUI_FILL)) L->vp_dirty = L->pv_dirty = 1;
        if (cui_switch(ui, T(L, S_ON), &on)) { l->enabled = on; L->vp_dirty = L->pv_dirty = 1; }
        cui_muted(ui, L->fa ? "نور فقط برای برنامه‌ریزی است، نه نورسنجی دقیق." : "Illustrative planning light, not calibrated photometry.");
    }
    if (k == BB3D_KIND_CAMERA) {
        bb3d_camera *c = &s->cameras[i];
        if (cui_slider(ui, T(L, S_FOV), &c->fov_v_deg, 10, 100, .show_value = true, .format = "%.1f", .width = CUI_FILL)) L->vp_dirty = L->pv_dirty = 1;
        cui_textf(ui, "%s ≈ %.0f mm  (%d:%d)", T(L, S_FOCAL), (double)L->api->focal_equiv_mm(c), c->aspect_w, c->aspect_h);
    }
}
static void panel_right(lab *L) {
    cui_ctx *ui = L->ui; bb3d_scene *s = L->scene; bb3d_shot *sh; img_paint ip; cui_canvas_result r; bb3d_shot_facts fa; char p[1400];
    if (!s) return;
    sh = &s->shots[L->shot];
    cui_column(ui, .width = CUI_PX(330), .height = CUI_FILL, .gap = 6, .scroll_y = true, .id = "right") {
        { int ci, aw = 9, ah = 16; for (ci = 0; ci < s->n_cameras; ci++) if (!strcmp(s->cameras[ci].id, sh->camera)) { aw = s->cameras[ci].aspect_w; ah = s->cameras[ci].aspect_h; }
          cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) { cui_label(ui, T(L, S_PREVIEW)); cui_spacer(ui); cui_textf(ui, "%s · %d:%d", sh->camera, aw, ah); } }
        memset(&ip, 0, sizeof ip); ip.tex = L->pv_tex; ip.w = L->pv_tw; ip.h = L->pv_th; ip.mode = 1;
        r = cui_canvas(ui, "preview", CUI_FILL, CUI_PX(500), paint_image, &ip, sizeof ip);
        if (r.rect.w > 0 && (fabsf(r.rect.h - L->pv_rect.h) > 0.5f)) L->pv_dirty = 1;
        L->pv_rect = r.rect;
        cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
            if (cui_icon_button(ui, L->playing ? CUI_ICON_PAUSE : CUI_ICON_PLAY, .tooltip = T(L, S_PLAY))) { L->playing = !L->playing; L->play_t0 = now_s(); L->play_from = L->t >= sh->duration_s ? 0 : L->t; }
            if (cui_slider(ui, T(L, S_TIME), &L->t, 0, sh->duration_s, .format = "%.1f s", .show_value = true, .width = CUI_FILL)) { L->playing = 0; L->vp_dirty = L->pv_dirty = 1; }
        }
        L->api->shot_facts(L->world, s, L->shot, L->t, &fa);
        cui_textf(ui, "%s %.2f m · %s %.2f m", T(L, S_HEIGHT), (double)fa.height_m, T(L, S_DIST), (double)fa.distance_m);
        cui_textf(ui, "%s %.0f mm · %s %.0f%%", T(L, S_FOCAL), (double)fa.focal_equiv_mm, T(L, S_FILL), (double)(fa.subject_fill * 100));
        {
            static const char *fr_en[3] = { "Wide", "Medium", "Close-up" }; const char *fr[3]; int fi = sh->framing >= BB3D_FRAMING_WIDE ? (int)sh->framing - 1 : -1, nfi;
            fr[0] = T(L, S_WIDE); fr[1] = T(L, S_MEDIUM); fr[2] = T(L, S_CLOSE); (void)fr_en; nfi = fi < 0 ? 1 : fi;
            cui_text(ui, T(L, S_FRAMING), .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
            if (cui_segmented(ui, "framing", fr, 3, &nfi, .full_width = true, .size = CUI_SIZE_SM) && sh->subject[0]) { L->api->apply_framing(s, L->shot, (bb3d_framing)(nfi + 1)); L->vp_dirty = L->pv_dirty = 1; }
        }
        {
            static const char *mv[6] = { "static", "push_in", "pull_out", "pan", "orbit", "dolly" }; int mi = (int)sh->move.type;
            if (cui_select(ui, "move", mv, 6, &mi, .label = T(L, S_MOVE), .width = CUI_FILL)) { sh->move.type = (bb3d_move_type)mi; if (mi == 1 || mi == 2) sh->move.amount = 0.3f; else if (mi == 3 || mi == 4) sh->move.amount = 20; else if (mi == 5) sh->move.amount = 1.0f; else sh->move.amount = 0; L->vp_dirty = L->pv_dirty = 1; }
            if (sh->move.type != BB3D_MOVE_STATIC) {
                float lo = sh->move.type <= BB3D_MOVE_PULL_OUT ? 0 : sh->move.type == BB3D_MOVE_DOLLY ? -5 : -90, hi = sh->move.type <= BB3D_MOVE_PULL_OUT ? 0.9f : sh->move.type == BB3D_MOVE_DOLLY ? 5 : 90;
                if (cui_slider(ui, T(L, S_AMOUNT), &sh->move.amount, lo, hi, .format = "%.2f", .show_value = true, .width = CUI_FILL)) L->vp_dirty = L->pv_dirty = 1;
            }
        }
        cui_separator(ui);
        cui_label(ui, T(L, S_PROPS));
        panel_props(L);
        cui_separator(ui);
        cui_row(ui, .gap = 6, .wrap = true) {
            if (cui_button(ui, T(L, S_SAVE), .icon = CUI_ICON_SAVE, .size = CUI_SIZE_SM)) {
                snprintf(p, sizeof p, "%s/%s_r%d.json", L->out_dir, s->scene_id, s->revision);
                snprintf(L->status, sizeof L->status, "%s %s%s", L->api->scene_save_layers(s, p) ? "FAILED" : "Saved", p, s->loc.present ? " (+ location layer)" : "");
            }
            if (cui_button(ui, T(L, S_STORYBOARD), .icon = CUI_ICON_IMAGE, .size = CUI_SIZE_SM)) {
                bb3d_story_result sr; double t0 = now_s(); int rc = L->api->storyboard_export(L->world, s, L->out_dir, &sr);
                snprintf(L->status, sizeof L->status, rc ? "Storyboard failed" : "Storyboard: %d files in %.0f ms -> %s", sr.frames_written, (now_s() - t0) * 1000, sr.sheet_path); L->vp_dirty = L->pv_dirty = 1;
            }
            if (cui_button(ui, T(L, S_GLB), .icon = CUI_ICON_PACKAGE, .size = CUI_SIZE_SM)) {
                snprintf(p, sizeof p, "%s/%s_r%d.glb", L->out_dir, s->scene_id, s->revision);
                L->api->world_sync(L->world, s, L->shot, 0, NULL);
                snprintf(L->status, sizeof L->status, "%s %s", L->api->glb_export(p, s, L->world, L->shot) ? "FAILED" : "Wrote", p);
            }
            if (cui_button(ui, T(L, S_CAMPNG), .icon = CUI_ICON_CAMERA, .size = CUI_SIZE_SM)) {
                bb3d_frame f; memset(&f, 0, sizeof f);
                snprintf(p, sizeof p, "%s/%s_r%d_%s_t%.1f.png", L->out_dir, s->scene_id, s->revision, sh->id, (double)L->t);
                if (!L->api->render_shot(L->world, s, L->shot, L->t, 1920, 0, &f)) snprintf(L->status, sizeof L->status, "%s %s", L->api->png_write(p, &f) ? "FAILED" : "Wrote", p);
                L->api->frame_free(&f); L->vp_dirty = L->pv_dirty = 1;
            }
        }
        cui_separator(ui);
        cui_label(ui, T(L, S_AI));
        if (cui_button(ui, T(L, S_AI_LOAD), .icon = CUI_ICON_SPARKLES, .size = CUI_SIZE_SM, .full_width = true)) ai_load(L);
        if (cui_button(ui, T(L, S_AI_RING), .icon = CUI_ICON_SUN, .size = CUI_SIZE_SM, .full_width = true, .disabled = L->ai_mode != 1)) ai_ring_only(L);
        if (L->ai_mode && L->script_ok) {
            int i;
            for (i = 0; i < L->script.n_shots; i++) cui_text(ui, L->fa ? L->script.shots[i].description.fa : L->script.shots[i].description.en, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY);
        }
        if (L->ai_msg[0]) cui_text(ui, L->ai_msg, .size = 12);
        if (L->ai_mode == 2) { int i; for (i = 0; i < L->rep.n_log; i++) cui_text(ui, L->rep.log[i], .size = 11, .color = CUI_COLOR_TEXT_SECONDARY); }
    }
}
static void frame(lab *L) {
    cui_ctx *ui = L->ui; char buf[300];
    L->scale = cui_dpi_scale(ui);
    if (L->playing && L->scene) {
        float d = L->scene->shots[L->shot].duration_s;
        L->t = L->play_from + (float)(now_s() - L->play_t0);
        if (L->t >= d) { L->t = d; L->playing = 0; }
        L->vp_dirty = L->pv_dirty = 1;
        cui_request_redraw(ui);    /* frames only while a move is playing */
    }
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND, .direction = L->fa ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
        cui_row(ui, .pad = 10, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_heading(ui, T(L, S_TITLE), 4);
            cui_spacer(ui);
            if (L->api) { if (cui_button(ui, T(L, S_CLOSE3D), .size = CUI_SIZE_SM, .icon = CUI_ICON_X)) module_close(L); }
            else if (cui_button(ui, T(L, S_OPEN3D), .size = CUI_SIZE_SM, .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_BOX)) { if (!module_open(L)) { scene_open(L, L->scene_idx < 0 ? 0 : L->scene_idx); snprintf(L->mod_msg, sizeof L->mod_msg, "3D module loaded in %.1f ms", L->load_ms); } }
            if (cui_button(ui, T(L, S_LANG), .size = CUI_SIZE_SM)) L->fa = !L->fa;
            if (cui_icon_button(ui, L->dark ? CUI_ICON_SUN : CUI_ICON_MOON, .size = CUI_SIZE_SM)) { L->dark = !L->dark; cui_set_theme(ui, L->dark ? CUI_THEME_DARK : CUI_THEME_LIGHT); }
        }
        cui_separator(ui);
        if (!L->api || !L->scene) {
            cui_column(ui, .pad = 24, .gap = 10, .width = CUI_FILL, .height = CUI_FILL) {
                cui_heading(ui, T(L, S_MODULE_OFF), 4);
                if (L->mod_msg[0]) cui_muted(ui, L->mod_msg);
                if (L->status[0]) cui_muted(ui, L->status);
                cui_label(ui, T(L, S_SHOTLIST_ONLY));
                cui_text(ui, L->fa ? "۱. سلام و معرفی — نمای متوسط، ۵ ثانیه" : "1. Hello — medium shot, 5 s");
                cui_text(ui, L->fa ? "۲. محصول روی پیشخوان — نمای نزدیک با پوش‌این، ۴ ثانیه" : "2. Product on counter — close-up push-in, 4 s");
                cui_text(ui, L->fa ? "۳. فضای کافه — نمای باز با پن، ۶ ثانیه" : "3. Cafe space — wide pan, 6 s");
            }
            return;
        }
        cui_row(ui, .pad = 10, .gap = 10, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
            panel_left(L);
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 6) {
                const char *modes[4], *tools[2]; img_paint ip; cui_canvas_result r; int vm = L->view_mode, tl = L->tool;
                modes[0] = T(L, S_PERSP); modes[1] = T(L, S_TOP); modes[2] = T(L, S_ISO); modes[3] = T(L, S_THROUGH);
                tools[0] = T(L, S_SELECT_MOVE); tools[1] = T(L, S_ROTATE);
                cui_row(ui, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER) {
                    if (cui_segmented(ui, "view", modes, 4, &vm, .size = CUI_SIZE_SM)) { L->view_mode = vm; L->vp_dirty = 1; }
                    if (cui_segmented(ui, "tool", tools, 2, &tl, .size = CUI_SIZE_SM)) L->tool = tl;
                    if (cui_switch(ui, T(L, S_GRID), &L->grid)) L->vp_dirty = 1;
                    if (cui_switch(ui, T(L, S_FRUSTA), &L->frusta)) L->vp_dirty = 1;
                    if (cui_switch(ui, T(L, S_PATHS), &L->paths)) L->vp_dirty = 1;
                    if (cui_switch(ui, T(L, S_SHADOWS), &L->shadows)) L->vp_dirty = L->pv_dirty = 1;
                    if (cui_switch(ui, T(L, S_QUALITY), &L->hq)) L->vp_dirty = L->pv_dirty = 1;
                    if (cui_switch(ui, T(L, S_REF), &L->show_ref)) { L->ref_for[0] = 0; L->vp_dirty = 1; }
                    if (cui_switch(ui, L->fa ? "متریال‌ها" : "Materials", &L->use_mats)) { if (L->ext && L->world) L->ext->world_set_materials(L->world, L->use_mats ? L->mats : NULL); L->vp_dirty = L->pv_dirty = 1; }
                    if (cui_switch(ui, L->fa ? "پردازنده گرافیکی" : "GPU (R3D)", &L->use_gpu)) { if (L->use_gpu) { if (gpu_open(L)) L->use_gpu = false; } else { gpu_close(L); snprintf(L->gpu_msg, sizeof L->gpu_msg, "CPU renderer"); } L->vp_dirty = L->pv_dirty = 1; }
                    if (cui_button(ui, T(L, S_RESET), .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) reset_view(L);
                }
                memset(&ip, 0, sizeof ip); ip.tex = L->vp_tex; ip.w = L->vp_tw; ip.h = L->vp_th; ip.wheel = cui_make_id(ui, "vp_wheel");
                if (L->show_ref) {
                    ref_auto(L);
                    cui_row(ui, .gap = 8, .width = CUI_FILL, .height = CUI_FILL) {
                        r = cui_canvas(ui, "viewport", CUI_FILL, CUI_FILL, paint_image, &ip, sizeof ip);
                        cui_column(ui, .width = CUI_PX(420), .height = CUI_FILL, .gap = 6) {
                            img_paint rp; memset(&rp, 0, sizeof rp); rp.tex = L->ref_tex; rp.w = L->ref_w; rp.h = L->ref_h; rp.mode = 1;
                            cui_label(ui, T(L, S_REF));
                            cui_canvas(ui, "refphoto", CUI_FILL, CUI_PX(300), paint_image, &rp, sizeof rp);
                            cui_text(ui, L->ref_msg[0] ? L->ref_msg : "", .size = 11, .color = L->ref_tex ? CUI_COLOR_TEXT_SECONDARY : CUI_COLOR_WARNING);
                            if (cui_button(ui, T(L, S_LOADREF), .icon = CUI_ICON_IMAGE, .size = CUI_SIZE_SM)) {
                                char path[1300] = ""; cui_file_dialog_opts fo; memset(&fo, 0, sizeof fo);
                                fo.kind = CUI_FILE_OPEN; fo.title = "Load reference image"; fo.filter_name = "Images"; fo.filter = "jpg;jpeg;png";
                                if (L->app && cui_app_file_dialog(L->app, &fo, path, sizeof path))
                                    ref_load_path(L, path, L->scene->loc.present && L->scene->loc.n_photos ? L->scene->loc.photos[0].sha256 : NULL);
                            }
                            if (L->scene->loc.present) cui_text(ui, L->fa ? "برای مقایسه قاب، نمای «مرجع» (photo_view) را انتخاب کنید." : "Tip: pick the \"Reference view\" shot (photo_view camera) to compare framing.", .size = 11, .color = CUI_COLOR_TEXT_SECONDARY);
                        }
                    }
                } else r = cui_canvas(ui, "viewport", CUI_FILL, CUI_FILL, paint_image, &ip, sizeof ip);
                if (r.rect.w > 0 && (fabsf(r.rect.w - L->vp_rect.w) > 0.5f || fabsf(r.rect.h - L->vp_rect.h) > 0.5f)) L->vp_dirty = 1;
                L->vp_rect = r.rect;
                viewport_input(L, r);
                cui_muted(ui, T(L, S_HELP));
                snprintf(buf, sizeof buf, "viewport %dx%d %.1f ms · preview %.1f ms · %d tris, %d instances · meshes new %d / reused %d · RSS %.1f MB · frames rendered %d · %s",
                         L->vp.w, L->vp.h, L->vp_ms, L->pv_ms, L->last_stats.triangles, L->last_stats.instances, L->last_stats.meshes_generated, L->last_stats.meshes_reused, rss_mb(0), L->frames_rendered, L->status);
                cui_text(ui, buf, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY, .nowrap = true);
                snprintf(buf, sizeof buf, "renderer: %s%s · %s", L->gpu_active ? "GPU" : "CPU", L->gpu_active ? "" : " (fallback/default)", L->gpu_msg[0] ? L->gpu_msg : "CPU renderer");
                if (L->gpu_active) { size_t k = strlen(buf); snprintf(buf + k, sizeof buf - k, " · render %.1f ms, readback %.2f ms, overlays %.2f ms, %d draws, GPU objects %d, VRAM est %.1f MB", L->gst.render_ms, L->gst.readback_ms, L->gst.overlay_ms, L->gst.draws, L->gb->live_objects(L->gpu), L->gst.vram_est_bytes / 1048576.0); }
                cui_text(ui, buf, .size = 11, .color = CUI_COLOR_TEXT_SECONDARY, .nowrap = true);
                cui_text(ui, L->mat_msg[0] ? L->mat_msg : "materials: none", .size = 11, .color = CUI_COLOR_TEXT_SECONDARY, .nowrap = true);
            }
            panel_right(L);
        }
    }
    /* render only what changed: no continuous rendering of an unchanged scene. With Quality on, edits render the fast
     * interactive mode immediately and ONE supersampled refinement frame follows 0.3 s after the last change. */
    if (L->vp_dirty || L->pv_dirty) {
        int vd = L->vp_dirty, pd = L->pv_dirty;
        if (vd) render_viewport_q(L, 0);
        if (pd) render_preview_q(L, 0);
        L->last_quality = 0;
        if (L->hq && L->scene) { L->refine_pending |= (vd ? 1 : 0) | (pd ? 2 : 0); L->refine_at = now_s() + 0.3; cui_request_wakeup(ui, 0.32f); }
    } else if (L->refine_pending && L->scene && !L->drag && !L->playing) {
        if (now_s() >= L->refine_at) {
            if (L->refine_pending & 1) render_viewport_q(L, 1);
            if (L->refine_pending & 2) render_preview_q(L, 1);
            L->refine_pending = 0; L->last_quality = 1;
        } else cui_request_wakeup(ui, (float)(L->refine_at - now_s()) + 0.02f);
    }
}

/* ------------------------------------------------------------ setup */
static void load_fonts(lab *L) {
    static const char *lat[2] = { "Inter-Regular.ttf", "Inter-Medium.ttf" }, *fa[2] = { "Vazirmatn-Regular.ttf", "Vazirmatn-Medium.ttf" };
    char p[1300]; int i;
    for (i = 0; i < 2; i++) {
        snprintf(p, sizeof p, "%s/fonts/%s", L->dir, lat[i]); L->f_latin[i] = cui_font_load_file(L->ui, p);
        snprintf(p, sizeof p, "%s/fonts/%s", L->dir, fa[i]); L->f_fa[i] = cui_font_load_file(L->ui, p);
        if (L->f_latin[i] >= 0) {
            if (L->f_fa[i] >= 0) cui_font_add_fallback(L->ui, L->f_latin[i], L->f_fa[i]);
            cui_font_set_role(L->ui, i == 0 ? CUI_FONT_BODY : CUI_FONT_MEDIUM, L->f_latin[i]);
        } else if (L->f_fa[i] >= 0) cui_font_add_fallback(L->ui, i == 0 ? CUI_FONT_BODY : CUI_FONT_MEDIUM, L->f_fa[i]);
    }
    if (L->f_latin[1] >= 0) cui_font_set_role(L->ui, CUI_FONT_DISPLAY, L->f_latin[1]);
}
static void lab_init(lab *L, cui_ctx *ui, const char *dir, int open3d) {
    memset(L, 0, sizeof *L);
    L->ui = ui; snprintf(L->dir, sizeof L->dir, "%s", dir);
    snprintf(L->out_dir, sizeof L->out_dir, "%s/exports", dir);
#ifdef _WIN32
    CreateDirectoryA(L->out_dir, NULL);
#else
    mkdir(L->out_dir, 0755);
#endif
    L->grid = L->frusta = L->paths = L->shadows = true; L->dark = 1; L->hq = true; L->use_mats = true;
    cui_set_theme(ui, CUI_THEME_DARK);
    load_fonts(L);
    if (open3d && !module_open(L)) scene_open(L, 0);
}

/* ------------------------------------------------------------ headless screenshots with injected input */
static void run_frames(lab *L, int n) { int i; for (i = 0; i < n; i++) { cui_begin_frame(L->ui, 1.0f / 60); frame(L); cui_end_frame(L->ui); } }
static int snap(lab *L, cui_sw_renderer *sw, const char *out, const char *name, int W, int H, int *written) {
    char p[1400];
    if (L->refine_pending) { L->refine_at = 0; run_frames(L, 1); }   /* headless: do not wait 0.3 s for the quality refinement */ unsigned char *px = (unsigned char *)malloc((size_t)W * H * 4); int ok;
    cui_sw_render(sw, cui_get_draw_data(L->ui), px, W, H, W * 4, CUI_SW_RGBA);
    snprintf(p, sizeof p, "%s/%s.png", out, name);
    ok = cui_write_png(p, px, W, H, W * 4);
    free(px); if (ok) (*written)++;
    printf("SHOT %s %s\n", name, ok ? "ok" : "FAILED");
    return ok;
}
static int project(const bb3d_view *v, int w, int h, v3 p, float *sx, float *sy) {
    float c[4]; m4 vp = m4mul(v->proj, v->view);
    m4xform4(vp, p, c);
    if (c[3] <= 1e-5f) return -1;
    *sx = (c[0] / c[3] * 0.5f + 0.5f) * (float)w; *sy = (1.0f - (c[1] / c[3] * 0.5f + 0.5f)) * (float)h;
    return 0;
}
static void drag_entity(lab *L, uint32_t e, float dx_m, float dy_m) {
    /* real interaction path: press on the entity in the viewport, move the mouse, release */
    bb3d_view v; float sx, sy, ex, ey; v3 lo, hi, c, c2;
    if (L->api->entity_bounds(L->world, e, &lo, &hi)) return;
    c = v3scale(v3add(lo, hi), 0.5f);
    {   /* grab point: the actor's head, a light's emitter, an object's top centre (rarely occluded) */
        float *p = entity_pos(L, e); int k = BB3D_ENTITY_KIND(e);
        if (p && k == BB3D_KIND_ACTOR) c = v3make(p[0], p[1], hi.z - 0.1f);
        else if (p && (k == BB3D_KIND_LIGHT || k == BB3D_KIND_CAMERA)) c = v3make(p[0], p[1], p[2]);
        else c.z = hi.z - 0.02f;
    }
    c2 = v3add(c, v3make(dx_m, dy_m, 0));
    current_view(L, &v, L->vp.w, L->vp.h);
    if (project(&v, L->vp.w, L->vp.h, c, &sx, &sy) || project(&v, L->vp.w, L->vp.h, c2, &ex, &ey)) return;
    sx /= L->scale; sy /= L->scale; ex /= L->scale; ey /= L->scale;
    sx += L->vp_rect.x; sy += L->vp_rect.y; ex += L->vp_rect.x; ey += L->vp_rect.y;
    cui_input_mouse_move(L->ui, sx, sy); run_frames(L, 1);
    cui_input_mouse_button(L->ui, CUI_MOUSE_LEFT, true); run_frames(L, 1);
    cui_input_mouse_button(L->ui, CUI_MOUSE_LEFT, false); run_frames(L, 1);       /* click: select */
    cui_input_mouse_button(L->ui, CUI_MOUSE_LEFT, true); run_frames(L, 1);        /* press on selected: move tool */
    { int k; for (k = 1; k <= 8; k++) { cui_input_mouse_move(L->ui, sx + (ex - sx) * k / 8.0f, sy + (ey - sy) * k / 8.0f); run_frames(L, 1); } }
    cui_input_mouse_button(L->ui, CUI_MOUSE_LEFT, false); run_frames(L, 2);
}
static void orbit_drag(lab *L, float dx, float dy) {
    float x = L->vp_rect.x + L->vp_rect.w * 0.5f, y = L->vp_rect.y + L->vp_rect.h * 0.5f; int k;
    cui_input_mouse_move(L->ui, x, y); run_frames(L, 1);
    cui_input_mouse_button(L->ui, CUI_MOUSE_RIGHT, true); run_frames(L, 1);
    for (k = 1; k <= 6; k++) { cui_input_mouse_move(L->ui, x + dx * k / 6, y + dy * k / 6); run_frames(L, 1); }
    cui_input_mouse_button(L->ui, CUI_MOUSE_RIGHT, false); run_frames(L, 1);
}
static uint64_t frame_fnv(const bb3d_frame *f) {
    uint64_t h = 1469598103934665603ULL; size_t i, n;
    if (!f || !f->rgba) return 0;
    n = (size_t)f->w * f->h * 4;
    for (i = 0; i < n; i++) { h ^= f->rgba[i]; h *= 1099511628211ULL; }
    return h;
}
/* Fix C (01R-B final pass): GPU-mode presenter drag through the real input path, with explicit acceptance:
 * the CPU id pass resolves the presenter, only the presenter moves (by about the dragged distance), the scene changes,
 * the GPU viewport and the 9:16 GPU preview both change, and CPU picking at the same pixel resolves the same entity. */
static int gpu_drag_check(lab *L, FILE *log, FILE *res) {
    uint32_t want = BB3D_ENTITY(BB3D_KIND_ACTOR, 0), cpu_id = 0, gpu_id = 0; float before[3], *p; uint64_t sh0, sh1, vh0, vh1, ph0, ph1;
    bb3d_scene *snap0; int others_same, ok_sel, ok_move, i; float moved; float px = 0, py = 0;
    if (!L->scene || L->scene->n_actors < 1) { if (res) fprintf(res, "RESULT lab_gpu_presenter_drag NOT_RUN no presenter in scene\n"); return 1; }
    L->sel = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    snap0 = (bb3d_scene *)malloc(sizeof *snap0); memcpy(snap0, L->scene, sizeof *snap0);
    memcpy(before, L->scene->actors[0].pos, sizeof before);
    sh0 = L->api->scene_hash(L->scene); vh0 = frame_fnv(&L->vp); ph0 = frame_fnv(&L->pv);
    drag_entity(L, want, 0.25f, 0);
    L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    sh1 = L->api->scene_hash(L->scene); vh1 = frame_fnv(&L->vp); ph1 = frame_fnv(&L->pv);
    moved = sqrtf((L->scene->actors[0].pos[0] - before[0]) * (L->scene->actors[0].pos[0] - before[0]) + (L->scene->actors[0].pos[1] - before[1]) * (L->scene->actors[0].pos[1] - before[1]));
    others_same = L->scene->n_objects == snap0->n_objects && L->scene->n_lights == snap0->n_lights && L->scene->n_cameras == snap0->n_cameras;
    for (i = 0; others_same && i < L->scene->n_objects; i++) others_same = !memcmp(L->scene->objects[i].pos, snap0->objects[i].pos, sizeof snap0->objects[i].pos) && !memcmp(L->scene->objects[i].rot, snap0->objects[i].rot, sizeof snap0->objects[i].rot);
    for (i = 0; others_same && i < L->scene->n_lights; i++) others_same = !memcmp(L->scene->lights[i].pos, snap0->lights[i].pos, sizeof snap0->lights[i].pos);
    for (i = 0; others_same && i < L->scene->n_cameras; i++) others_same = !memcmp(L->scene->cameras[i].pos, snap0->cameras[i].pos, sizeof snap0->cameras[i].pos);
    for (i = 1; others_same && i < L->scene->n_actors; i++) others_same = !memcmp(L->scene->actors[i].pos, snap0->actors[i].pos, sizeof snap0->actors[i].pos);
    free(snap0);
    ok_sel = L->sel == want; ok_move = moved > 0.12f && moved < 0.40f;
    /* CPU vs GPU picking at the presenter's head pixel in the current view */
    if ((p = entity_pos(L, want)) != NULL) {
        bb3d_view v; v3 lo, hi; v3 c = v3make(p[0], p[1], p[2] + 1.5f);
        if (!L->api->entity_bounds(L->world, want, &lo, &hi)) c.z = hi.z - 0.1f;
        current_view(L, &v, L->vp.w, L->vp.h);
        if (!project(&v, L->vp.w, L->vp.h, c, &px, &py)) {
            L->pick_valid = 0; gpu_id = pick(L, px / L->scale, py / L->scale);                    /* GPU mode: CPU id pass */
            L->gpu_active = 0; render_viewport(L); cpu_id = pick(L, px / L->scale, py / L->scale); /* CPU renderer ids */
            L->gpu_active = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
        }
    }
    {   int pass = ok_sel && ok_move && others_same && sh1 != sh0 && vh1 != vh0 && ph1 != ph0 && gpu_id == want && cpu_id == want;
        char d[600];
        snprintf(d, sizeof d, "selected=%u (want %u) moved=%.3f m (dragged 0.25) others_unchanged=%d scene %016llx->%016llx viewport %s preview %s pick gpu=%u cpu=%u at (%.0f,%.0f)",
                 (unsigned)L->sel, (unsigned)want, (double)moved, others_same, (unsigned long long)sh0, (unsigned long long)sh1,
                 vh1 != vh0 ? "changed" : "UNCHANGED", ph1 != ph0 ? "changed" : "UNCHANGED", (unsigned)gpu_id, (unsigned)cpu_id, (double)px, (double)py);
        if (log) fprintf(log, "gpu_drag_check %s %s\n", pass ? "PASS" : "FAIL", d);
        if (res) fprintf(res, "RESULT lab_gpu_presenter_drag %s %s\n", pass ? "PASS" : "FAIL", d);
        return pass;
    }
}
static int shots(const char *dir, const char *out) {
    int W = 1600, H = 960, written = 0, gpu_fail = 0; FILE *gres = NULL; cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    lab *L = (lab *)malloc(sizeof *L); FILE *log; char p[1400];
    cui_set_reduced_motion(ui, true); cui_set_viewport(ui, (float)W, (float)H, 1);
    lab_init(L, ui, dir, 0);
    snprintf(L->out_dir, sizeof L->out_dir, "%s", out);
    snprintf(p, sizeof p, "%s/lab_shots_log.txt", out); log = fopen(p, "wb");
    run_frames(L, 3); snap(L, sw, out, "lab_00_module_not_loaded_en", W, H, &written);
    if (log) fprintf(log, "rss_core_only_mb %.1f\n", rss_mb(0));
    if (module_open(L) || scene_open(L, 0)) { printf("cannot open module/scene: %s %s\n", L->mod_msg, L->status); return 1; }
    run_frames(L, 4); snap(L, sw, out, "lab_01_talking_head_perspective_en", W, H, &written);
    if (log) fprintf(log, "module_load_ms %.2f rss_with_scene_mb %.1f\n", L->load_ms, rss_mb(0));
    /* select + drag the host 0.6 m to the right: the viewport and the 9:16 preview both update */
    { char hb[64]; snprintf(hb, sizeof hb, "%016llx", (unsigned long long)L->api->scene_hash(L->scene));
      drag_entity(L, BB3D_ENTITY(BB3D_KIND_ACTOR, 0), 0.3f, 0);
      if (log) fprintf(log, "drag_actor: scene hash %s -> %016llx, host x = %.3f, selected=%u\n", hb, (unsigned long long)L->api->scene_hash(L->scene), (double)L->scene->actors[0].pos[0], (unsigned)L->sel); }
    snap(L, sw, out, "lab_02_actor_dragged_preview_updates_en", W, H, &written);
    /* move the key light by drag and change camera FOV via the shot framing control */
    drag_entity(L, BB3D_ENTITY(BB3D_KIND_LIGHT, 0), -0.5f, -0.6f);
    L->shot = 1; L->t = 4; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_03_light_moved_shot2_pushin_end_en", W, H, &written);
    orbit_drag(L, 220, -60); L->sel = BB3D_ENTITY(BB3D_KIND_CAMERA, 1); L->vp_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_04_orbit_camera_selected_en", W, H, &written);
    L->fa = 1; scene_open(L, 1); L->view_mode = 1; L->vp_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_05_cafe_top_view_fa", W, H, &written);
    L->view_mode = 2; L->shot = 2; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_06_cafe_isometric_wide_pan_fa", W, H, &written);
    L->fa = 0; scene_open(L, 2); L->view_mode = 0; L->shot = 0; L->t = 3; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_07_outdoor_walk_dolly_t3_en", W, H, &written);
    L->view_mode = 3; L->vp_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_08_outdoor_through_shot_camera_en", W, H, &written);
    ai_load(L); L->view_mode = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_09_ai_proposal_r1_two_softboxes_en", W, H, &written);
    ai_ring_only(L); run_frames(L, 4);
    snap(L, sw, out, "lab_10_ai_revision_r2_ring_light_only_en", W, H, &written);
    if (log) fprintf(log, "ai: %s\n", L->ai_msg);
    L->fa = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_11_ai_revision_r2_fa", W, H, &written);
    { double before = rss_mb(0); module_close(L); run_frames(L, 3);
      if (log) fprintf(log, "close_3d: rss before %.1f MB after unload %.1f MB\n", before, rss_mb(0)); }
    snap(L, sw, out, "lab_12_module_unloaded_fa", W, H, &written);
    /* ---- final validation: photo-derived owner rooms, quality refinement, reference panel, Import Location Scene */
    L->fa = 0;
    if (module_open(L) || scene_open(L, 3)) { printf("cannot open owner scene: %s\n", L->status); return 1; }
    L->view_mode = 0; L->shot = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_13_owner_home_office_quality_en", W, H, &written);
    L->view_mode = 3; L->shot = 3; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_14_owner_home_office_photo_view_en", W, H, &written);
    L->fa = 1; scene_open(L, 4); L->view_mode = 0; L->shot = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_15_owner_coffee_shop_fa", W, H, &written);
    L->fa = 0; scene_open(L, 5); L->view_mode = 0; L->yaw = -35; L->pitch = 55; L->shot = 0; L->t = 6; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_16_owner_boutique_walk_path_en", W, H, &written);
    { uint32_t e = 0; int i; for (i = 0; i < L->scene->n_objects; i++) if (!strcmp(L->scene->objects[i].id, "table_onyx")) e = BB3D_ENTITY(BB3D_KIND_OBJECT, i);
      if (e) { L->sel = e; L->vp_dirty = 1; run_frames(L, 2); }
      if (log) fprintf(log, "owner boutique: objects=%d selected=%u\n", L->scene->n_objects, (unsigned)L->sel); }
    L->show_ref = true; L->view_mode = 3; L->shot = 3; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_17_reference_panel_en", W, H, &written);
    if (log) fprintf(log, "reference panel: %s\n", L->ref_msg);
    L->show_ref = false;
    snprintf(p, sizeof p, "%s/fixtures/invalid_location/bad_unknown_asset.location.json", dir);
    import_location(L, p); L->vp_dirty = 1; run_frames(L, 3);
    snap(L, sw, out, "lab_18_import_location_invalid_en", W, H, &written);
    if (log) { int i; fprintf(log, "import invalid: %s\n", L->import_msg); for (i = 0; i < L->import_errs.n; i++) fprintf(log, "  - %s\n", L->import_errs.msg[i]); }
    snprintf(p, sizeof p, "%s/locations/supp_cabinet_room_1946.location.json", dir);
    if (!import_location(L, p)) { L->view_mode = 0; L->shot = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4); }
    snap(L, sw, out, "lab_19_import_location_valid_starter_plan_en", W, H, &written);
    if (log) fprintf(log, "import valid: %s\n", L->import_msg);
    /* public-domain multi-photo room with its reference photo (committable: NARA, public domain) */
    L->fa = 0; scene_open(L, 6); L->show_ref = true; L->view_mode = 3; L->shot = 3; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_20_supp_cabinet_room_reference_panel_en", W, H, &written);
    if (log) fprintf(log, "supp reference panel: %s\n", L->ref_msg);
    L->show_ref = false; L->view_mode = 0; L->shot = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_21_supp_cabinet_room_perspective_en", W, H, &written);
    /* ---- renderer refinement: materials off/on (A0 vs A1 in the Lab), optional GPU backend, GPU picking + drag, release */
    scene_open(L, 3); L->view_mode = 0; L->shot = 0; L->t = 0;
    L->use_mats = false; if (L->ext) L->ext->world_set_materials(L->world, NULL); L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_22_home_office_materials_off_cpu_en", W, H, &written);
    L->use_mats = true; if (L->ext) L->ext->world_set_materials(L->world, L->mats); L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
    snap(L, sw, out, "lab_23_home_office_materials_on_cpu_en", W, H, &written);
    if (log) fprintf(log, "materials: %s\n", L->mat_msg);
    L->use_gpu = true;
    { char gp[1400]; snprintf(gp, sizeof gp, "%s/lab_gpu_checks.txt", out); gres = fopen(gp, "wb"); }
    if (gpu_open(L) == 0) {
        uint32_t chair = 0; int i; char hb[64];
        L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
        snap(L, sw, out, "lab_24_home_office_gpu_r3d_materials_en", W, H, &written);
        (void)i; (void)hb; chair = L->scene->n_actors ? BB3D_ENTITY(BB3D_KIND_ACTOR, 0) : 0;   /* presenter: grab point on the head (same as lab_02) */
        if (!gpu_drag_check(L, log, gres)) gpu_fail++;
        if (log) fprintf(log, "gpu: %s | render %.1f ms readback %.2f ms overlays %.2f ms | live GPU objects %d | targets viewport=%d preview=%d internal_resizes=%d\n",
                         L->gpu_msg, L->gst.render_ms, L->gst.readback_ms, L->gst.overlay_ms, L->gb->live_objects(L->gpu), L->gst.target_recreations[0], L->gst.target_recreations[1], L->gst.internal_resizes);
        snap(L, sw, out, "lab_25_gpu_presenter_dragged_en", W, H, &written);
        L->view_mode = 3; L->shot = 1; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
        snap(L, sw, out, "lab_26_gpu_camera_view_shot_lights_only_en", W, H, &written);
        L->fa = 1; scene_open(L, 4); L->view_mode = 0; L->shot = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
        snap(L, sw, out, "lab_27_gpu_coffee_shop_fa", W, H, &written);
        L->fa = 0;
        { double before = rss_mb(0); module_close(L); run_frames(L, 2);
          if (log) fprintf(log, "gpu close: module + GPU backend unloaded, rss %.1f -> %.1f MB, gpu handle %p\n", before, rss_mb(0), (void *)L->gpu); }
        if (module_open(L) || scene_open(L, 3)) return 1;
    } else {
        if (log) fprintf(log, "gpu: %s (CPU fallback kept)\n", L->gpu_msg);
        if (gres) fprintf(gres, "RESULT lab_gpu_presenter_drag %s GPU backend unavailable: %s\n", getenv("BB_LAB_REQUIRE_GPU") ? "FAIL" : "NOT_RUN", L->gpu_msg);
        if (getenv("BB_LAB_REQUIRE_GPU")) gpu_fail++;
        /* the Lab must stay fully usable on the CPU renderer after a refused/missing GPU backend */
        L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
        if (gres) fprintf(gres, "RESULT lab_cpu_after_gpu_refusal %s viewport %dx%d preview %dx%d renderer=%s\n", L->vp.rgba && L->pv.rgba && !L->gpu_active ? "PASS" : "FAIL", L->vp.w, L->vp.h, L->pv.w, L->pv.h, L->gpu_active ? "GPU" : "CPU");
        if (!(L->vp.rgba && L->pv.rgba && !L->gpu_active)) gpu_fail++;
    }
    if (gres) fclose(gres);
    L->use_gpu = false;
    /* PRIVATE owner-pack shots (reference panel filled with the owner's photos from refs/). Only when explicitly asked:
     * never in CI, never committed (owner photos are not redistributable). */
    if (getenv("BB_LAB_PRIVATE_REF_SHOTS")) {
        int i; static const char *nm[3] = { "private_owner_01_home_office_reference_panel", "private_owner_02_coffee_shop_reference_panel", "private_owner_03_clothing_boutique_reference_panel" };
        for (i = 0; i < 3; i++) {
            scene_open(L, 3 + i); L->show_ref = true; L->view_mode = 3; L->shot = 3; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
            snap(L, sw, out, nm[i], W, H, &written);
            L->view_mode = 0; L->shot = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 4);
            { char n2[120]; snprintf(n2, sizeof n2, "%s_perspective", nm[i]); snap(L, sw, out, n2, W, H, &written); }
            if (log) fprintf(log, "%s: %s\n", nm[i], L->ref_msg);
        }
        L->show_ref = false;
    }
    if (log) fclose(log);
    cui_destroy(ui); cui_sw_destroy(sw); free(L);
    printf("{\"screenshots\":%d}\n", written);
    if (gpu_fail) printf("GPU acceptance checks failed (%d), see lab_gpu_checks.txt\n", gpu_fail);
    return written >= 21 && !gpu_fail ? 0 : 1;
}

/* --gpu-check OUT [CYCLES]: headless acceptance of the optional GPU backend inside the real Lab (01R-B final pass).
 * Exit 0 = GPU backend active and every check passed; 5 = backend missing/refused and the Lab stayed usable on the CPU
 * renderer (the documented unsupported-backend outcome); 1 = a check failed. RESULT lines -> OUT/lab_gpu_check.txt. */
static int gpu_check(const char *dir, const char *out, int cycles) {
    cui_sw_renderer *sw = cui_sw_create(); cui_ctx *ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    lab *L = (lab *)malloc(sizeof *L); FILE *r; char p[1400]; int fail = 0, c, k; double t0, rss0, rss1, rss_first = 0;
    cui_set_reduced_motion(ui, true); cui_set_viewport(ui, 1600, 960, 1);
    lab_init(L, ui, dir, 0);
#ifdef _WIN32
    CreateDirectoryA(out, NULL);
#else
    mkdir(out, 0755);
#endif
    snprintf(p, sizeof p, "%s/lab_gpu_check.txt", out); r = fopen(p, "wb"); if (!r) r = stdout;
#define RES(name, st, ...) do { fprintf(r, "RESULT %-30s %s ", name, st); fprintf(r, __VA_ARGS__); fputc('\n', r); fflush(r); printf("RESULT %-30s %s ", name, st); printf(__VA_ARGS__); putchar('\n'); } while (0)
    run_frames(L, 2);
    if (module_open(L) || scene_open(L, 3)) { RES("lab_open", "FAIL", "%s %s", L->mod_msg, L->status); return 1; }
    L->use_mats = L->mats != NULL; if (L->ext && L->world) L->ext->world_set_materials(L->world, L->use_mats ? L->mats : NULL);
    L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    RES("lab_cpu_baseline", L->vp.rgba && L->pv.rgba ? "PASS" : "FAIL", "viewport %dx%d %.1f ms, preview %dx%d %.1f ms, %s", L->vp.w, L->vp.h, L->vp_ms, L->pv.w, L->pv.h, L->pv_ms, L->mat_msg);
    if (!(L->vp.rgba && L->pv.rgba)) fail++;
    rss0 = rss_mb(0);
    L->use_gpu = true; t0 = now_s();
    if (gpu_open(L)) {
        L->use_gpu = false; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
        RES("lab_gpu_backend", "REFUSED", "%s (%.1f ms)", L->gpu_msg, (now_s() - t0) * 1000);
        k = L->vp.rgba && L->pv.rgba && !L->gpu_active && L->gpu == NULL && L->gpu_mod == NULL;
        RES("lab_cpu_fallback", k ? "PASS" : "FAIL", "renderer=%s backend_module=%s viewport %dx%d preview %dx%d", L->gpu_active ? "GPU" : "CPU", L->gpu_mod ? "LOADED" : "unloaded", L->vp.w, L->vp.h, L->pv.w, L->pv.h);
        L->yaw += 20; L->vp_dirty = 1; run_frames(L, 2);
        RES("lab_cpu_after_refusal_interactive", L->vp.rgba ? "PASS" : "FAIL", "orbit re-render %.1f ms", L->vp_ms);
        module_close(L);
        if (r != stdout) fclose(r);
        return k && !fail ? 5 : 1;
    }
    RES("lab_gpu_backend", "ACTIVE", "%s, init %.1f ms", L->gpu_msg, (now_s() - t0) * 1000);
    L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
    if (!gpu_drag_check(L, NULL, r)) fail++;
    {   /* persistent targets: alternate viewport and preview at unchanged sizes */
        int v0, p0, i0, n = 20;
        L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
        v0 = L->gst.target_recreations[0]; p0 = L->gst.target_recreations[1]; i0 = L->gst.internal_resizes;
        for (k = 0; k < n; k++) { L->yaw += 2; L->vp_dirty = 1; render_viewport(L); L->t += 0.05f; render_preview(L); }
        k = L->gst.target_recreations[0] == v0 && L->gst.target_recreations[1] == p0 && L->gst.internal_resizes == i0;
        RES("lab_gpu_persistent_targets", k ? "PASS" : "FAIL", "%d alternating viewport %dx%d / preview %dx%d pairs: recreations viewport %d->%d preview %d->%d internal resizes %d->%d",
            n, L->vp.w, L->vp.h, L->pv.w, L->pv.h, v0, L->gst.target_recreations[0], p0, L->gst.target_recreations[1], i0, L->gst.internal_resizes);
        if (!k) fail++;
    }
    {   /* resize the window: one recreation of the viewport target, then stable */
        int v0 = L->gst.target_recreations[0];
        cui_set_viewport(ui, 1280, 800, 1); L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3);
        k = L->vp.rgba && L->gst.target_recreations[0] >= v0 + 1;
        { int v1 = L->gst.target_recreations[0]; L->vp_dirty = 1; run_frames(L, 3); k = k && L->gst.target_recreations[0] == v1; }
        RES("lab_gpu_resize", k ? "PASS" : "FAIL", "viewport now %dx%d, recreations %d->%d", L->vp.w, L->vp.h, v0, L->gst.target_recreations[0]);
        if (!k) fail++;
        cui_set_viewport(ui, 1600, 960, 1); L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
    }
    {   /* scene switching under GPU */
        int ok = 1, sc[2] = { 4, 5 };
        for (k = 0; k < 2; k++) { if (scene_open(L, sc[k])) ok = 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3); ok = ok && L->gpu_active && L->vp.rgba && L->pv.rgba; }
        if (scene_open(L, 3)) ok = 0;
        L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
        RES("lab_gpu_scene_switch", ok ? "PASS" : "FAIL", "coffee shop, boutique, home office under GPU; live GPU objects %d", L->gb ? L->gb->live_objects(L->gpu) : -1);
        if (!ok) fail++;
    }
    {   /* CPU <-> GPU switching and repeated backend open/close; GPU objects released, memory bounded */
        int ok = 1;
        for (c = 0; c < cycles; c++) {
            gpu_close(L); L->use_gpu = false; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2);
            ok = ok && !L->gpu_active && L->gpu == NULL && L->gpu_mod == NULL && L->vp.rgba;
            L->use_gpu = true; if (gpu_open(L)) { ok = 0; break; }
            L->vp_dirty = L->pv_dirty = 1; run_frames(L, 2); ok = ok && L->gpu_active && L->vp.rgba;
            if (c == 0) rss_first = rss_mb(0);
        }
        rss1 = rss_mb(0);
        RES("lab_gpu_switch_cycles", ok ? "PASS" : "FAIL", "%d CPU->GPU cycles; rss before GPU %.1f MB, after 1st cycle %.1f MB, after %d cycles %.1f MB (growth %.1f MB)",
            cycles, rss0, rss_first, cycles, rss1, rss1 - rss_first);
        if (!ok) fail++;
    }
    {   /* module closure releases the GPU backend; reopen works */
        double before = rss_mb(0); int ok;
        module_close(L); run_frames(L, 2);
        ok = L->gpu == NULL && L->gpu_mod == NULL && L->api == NULL;
        RES("lab_module_close_releases_gpu", ok ? "PASS" : "FAIL", "rss %.1f -> %.1f MB after closing Director (GPU backend + module unloaded)", before, rss_mb(0));
        if (!ok) fail++;
        ok = module_open(L) == 0 && scene_open(L, 3) == 0;
        L->use_gpu = true; ok = ok && gpu_open(L) == 0; L->vp_dirty = L->pv_dirty = 1; run_frames(L, 3); ok = ok && L->gpu_active && L->vp.rgba;
        RES("lab_reopen_gpu", ok ? "PASS" : "FAIL", "Director reopened with GPU: %s", L->gpu_msg);
        if (!ok) fail++;
        module_close(L);
    }
#undef RES
    if (r != stdout) fclose(r);
    return fail ? 1 : 0;
}
int main(int argc, char **argv) {
    double t_start = now_s(), bench = 0; char dir[1024]; cui_app *app; lab *L; int frames = 0;
    double first_frame = -1, idle_cpu0 = 0, idle_t0 = 0, rss_core_first = 0; int phase = 0, phase_frames0 = 0, nf = 0; double ft[240]; double t_phase = 0;
    double open3d_ms = 0, rss_open = 0, idle_cpu = 0, first_scene_ms = -1; int idle_frames = 0, min_frames = 0, idle_renders = 0, vpw = 0, vph = 0; double rss_before_close = 0;
    exe_dir(dir, sizeof dir, argv[0]);
    if (argc > 2 && !strcmp(argv[1], "--shots")) return shots(dir, argv[2]);
    if (argc > 2 && !strcmp(argv[1], "--gpu-check")) return gpu_check(dir, argv[2], argc > 3 ? atoi(argv[3]) : 5);
    if (argc > 3 && !strcmp(argv[1], "--bench")) bench = atof(argv[2]);
    app = cui_app_create(&(cui_app_desc){ .title = "Blueberry Director Lab — Phase 01R-B", .width = 1500, .height = 900, .min_width = 1100, .min_height = 680 });
    if (!app) return 1;
    L = (lab *)malloc(sizeof *L); lab_init(L, cui_app_ui(app), dir, bench > 0 ? 0 : 1); L->app = app;
    while (cui_app_frame(app)) {
        frame(L); frames++;
        if (first_frame < 0 && frames == 2) { first_frame = now_s() - t_start; rss_core_first = rss_mb(0); }
        if (bench <= 0 || first_frame < 0) continue;
        /* bench state machine: 0 open 3D, 1 idle, 2 orbit frames, 3 minimized, 4 close 3D, 5 write */
        if (phase == 0) { double t0 = now_s(); module_open(L); scene_open(L, 0); open3d_ms = (now_s() - t0) * 1000;
                          phase = 10; t_phase = now_s(); cui_request_redraw(cui_app_ui(app)); continue; }
        if (phase == 10) {   /* settle: first viewport + preview renders happen here (layout needs one frame) */
            if (L->vp_dirty || L->pv_dirty || now_s() - t_phase < 1.5) { if (first_scene_ms < 0 && !L->vp_dirty && !L->pv_dirty) first_scene_ms = (now_s() - t_phase) * 1000; cui_request_wakeup(cui_app_ui(app), 0.25f); continue; }
            rss_open = rss_mb(0); vpw = L->vp.w; vph = L->vp.h;
            phase = 1; idle_t0 = now_s(); idle_cpu0 = cpu_s(); phase_frames0 = L->frames_rendered; min_frames = frames; cui_request_wakeup(cui_app_ui(app), (float)bench); continue;
        }
        if (phase == 1) {
            if (now_s() - idle_t0 < bench) { cui_request_wakeup(cui_app_ui(app), (float)(bench - (now_s() - idle_t0))); continue; }
            idle_cpu = cpu_s() - idle_cpu0; idle_frames = frames - min_frames - 1; idle_renders = L->frames_rendered - phase_frames0; phase = 2; nf = 0; t_phase = now_s();
        }
        if (phase == 2) {
            if (nf < 120) { double t0 = now_s(); L->yaw += 3; L->vp_dirty = 1; render_viewport(L); ft[nf++] = (now_s() - t0) * 1000; cui_request_redraw(cui_app_ui(app)); continue; }
            phase = 3; cui_app_minimize(app); t_phase = now_s(); min_frames = L->frames_rendered; cui_request_wakeup(cui_app_ui(app), 2.0f); continue;
        }
        if (phase == 3) {
            if (now_s() - t_phase < 2.0) { cui_request_wakeup(cui_app_ui(app), 0.5f); continue; }
            min_frames = L->frames_rendered - min_frames; cui_app_restore(app);
            rss_before_close = rss_mb(0); module_close(L); phase = 4; t_phase = now_s(); cui_request_wakeup(cui_app_ui(app), 0.5f); continue;
        }
        if (phase == 4) {
            FILE *o = fopen(argv[3], "wb"); int i; double sum = 0, mx = 0, sorted[240];
            for (i = 0; i < nf; i++) { sum += ft[i]; if (ft[i] > mx) mx = ft[i]; sorted[i] = ft[i]; }
            { int a, b; for (a = 0; a < nf; a++) for (b = a + 1; b < nf; b++) if (sorted[b] < sorted[a]) { double t = sorted[a]; sorted[a] = sorted[b]; sorted[b] = t; } }
            if (o) {
                fprintf(o, "{\"kind\":\"blueberry.director3d.lab_bench\",\"startup_to_first_frame_s\":%.3f,\"rss_core_only_mb\":%.1f,\"open_3d_module_and_scene_ms\":%.1f,"
                           "\"module_load_ms\":%.2f,\"first_viewport_and_preview_ms\":%.1f,\"rss_with_scene_mb\":%.1f,\"idle_seconds\":%.1f,\"idle_cpu_seconds\":%.3f,\"idle_cpu_percent_of_one_core\":%.2f,"
                           "\"idle_ui_frames\":%d,\"viewport_renders_during_idle\":%d,\"orbit_frames\":%d,\"orbit_viewport_render_ms_avg\":%.2f,\"orbit_viewport_render_ms_p50\":%.2f,"
                           "\"orbit_viewport_render_ms_p95\":%.2f,\"orbit_viewport_render_ms_max\":%.2f,\"viewport_px\":[%d,%d],\"viewport_renders_while_minimized_2s\":%d,"
                           "\"rss_before_close_mb\":%.1f,\"rss_after_close_and_unload_mb\":%.1f,\"rss_peak_mb\":%.1f,\"window_backend\":\"%s\",\"window_software_renderer\":%s,\"dpi_scale\":%.2f}\n",
                        first_frame, rss_core_first, open3d_ms, L->load_ms, first_scene_ms, rss_open, bench, idle_cpu, 100.0 * idle_cpu / bench, idle_frames, idle_renders, nf,
                        nf ? sum / nf : 0, nf ? sorted[nf / 2] : 0, nf ? sorted[(int)(nf * 0.95)] : 0, mx, vpw, vph, min_frames,
                        rss_before_close, rss_mb(0), rss_mb(1), cui_app_backend(app), cui_app_is_software(app) ? "true" : "false", cui_dpi_scale(cui_app_ui(app)));
                fclose(o);
            }
            (void)phase_frames0;
            cui_app_quit(app);
        }
    }
    module_close(L);
    cui_app_destroy(app);
    free(L);
    return 0;
}
