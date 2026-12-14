/* PH07-PUB-I01 populated SOC-02 / SOC-03 on the REAL Win32 window (Windows only). Engineering evidence, not an owner
 * GUI test (G-OWNER stays open): the shipped shell runs its BB_UI_SELFTEST loop on a hidden native window (Win32 backend)
 * with workspaces OPEN on the real C storage. Records are written through the publishing model's own functions
 * (bb_pub_attach_export: registry record + asset entity; bb_pub_draft_build + bbf_entity_create: the draft document) and
 * the storage policy fixture path for approval / linked authority; media files are SYNTHETIC (a generated PNG gradient,
 * opaque "mp4" bytes) and nothing is decoded, uploaded or published. Each capture is a frame the Win32 backend
 * presented; an in-process UIA client walks the marked shots. Output: $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_publish.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* bb_store_set_authority; bb_stg_test_legacy_stage_writes (labelled fixture) */
#include "miniz.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-pub"
#endif

static bbf_ui_context g_ctx;
static bbf_store *g_wa, *g_wb;
static bbf_scope g_sa, g_sb;
static int g_linked_from = 1000;

static int item(bbf_store *s, const bbf_scope *sc, const char *title, const char *format, char id[37]) {
    char op[37], data[700];
    bbf_rev_ref ref;
    bbf_error e;
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"%s\"}", title, format);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, data, id, &ref, op, &e);
}
static int write_png(const char *path, int w, int h, int tone) {
    unsigned char *px = (unsigned char *)malloc((size_t)w * h * 3);
    size_t len = 0;
    void *png;
    FILE *f;
    int x, y;
    if (!px) return -1;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            unsigned char *p = px + ((size_t)y * w + x) * 3;
            p[0] = (unsigned char)(tone ? 40 + y * 150 / h : 220 - y * 120 / h);
            p[1] = (unsigned char)(tone ? 90 + x * 100 / w : 150 + x * 60 / w);
            p[2] = (unsigned char)(tone ? 60 : 70 + (x + y) * 80 / (w + h));
        }
    png = tdefl_write_image_to_png_file_in_memory(px, w, h, 3, &len);
    free(px);
    if (!png) return -1;
    f = fopen(path, "wb");
    if (!f) { mz_free(png); return -1; }
    fwrite(png, 1, len, f);
    fclose(f);
    mz_free(png);
    return 0;
}
static void media_ref(bbf_store *s, const bbf_scope *sc, const char *asset_id, bb_pub_media_ref *m) {
    char *j = bbf_entity_get_json(s, sc, "asset", asset_id, NULL);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *d = o ? cJSON_GetObjectItem(o, "data") : NULL;
    memset(m, 0, sizeof *m);
    bbf_strlcpy(m->asset_id, asset_id, sizeof m->asset_id);
    if (o) {
        m->asset_rev = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble;
        bbf_strlcpy(m->asset_sha256, cJSON_GetObjectItem(o, "sha256")->valuestring, sizeof m->asset_sha256);
        bbf_strlcpy(m->file_sha256, cJSON_GetObjectItem(d, "sha256")->valuestring, sizeof m->file_sha256);
    }
    cJSON_Delete(o);
    bbf_free(j);
}
static int draft(bbf_store *s, const bbf_scope *sc, const char *cid, int fmt, const char *caption, const char *tags,
                 const char *const *assets, int n) {
    bb_pub_fields f;
    char *d, id[37], op[37];
    bbf_rev_ref ref;
    bbf_error e;
    int i, rc;
    memset(&f, 0, sizeof f);
    f.format = fmt;
    bbf_strlcpy(f.caption, caption, sizeof f.caption);
    bbf_strlcpy(f.tags, tags, sizeof f.tags);
    for (i = 0; i < n; i++) media_ref(s, sc, assets[i], &f.media[i]);
    f.nmedia = n;
    d = bb_pub_draft_build(NULL, cid, &f, NULL, &e);
    if (!d) return BBF_E_ARG;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_create(s, sc, "document", NULL, d, id, &ref, op, &e);
    bbf_free(d);
    return rc;
}
static void attach(const char *cid, const char *kind, const char *path, char out[37]) {
    bbf_error e;
    CHECK_EQ_INT(bb_pub_attach_export(bb_content_svc(), cid, kind, path, out, NULL, &e), BBF_OK);
}
/* shots from g_linked_from on run against the linked workspace B */
static void prepare(bb_shell *sh, int index, void *user) {
    (void)sh; (void)user;
    if (index >= g_linked_from && g_ctx.workspace != g_wb) {
        g_ctx.workspace = g_wb;
        g_ctx.scope = g_sb;
        g_ctx.generation++;
    }
}

static char r_reel[64], r_img[64], r_car[64], r_plan[64], r_linked[64], r_dup[64], r_tags[64];

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_paths p;
    bbf_store_config sc;
    char root[600], media[700], wsa[37], wsb[37], a1[37], b1[37], reel[37], img[37], car[37], lk[37];
    char vid[37], png1[37], png2[37], png3[37], lpng[37], path[800], path2[800], dup[37], tagc[37], tpng[37];
    int rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-publish-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    snprintf(media, sizeof media, "%s\\media", root);
    CHECK(bbf_mkdirs(media) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(g_ctx, bbf_ui_context, 1);
    g_ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &g_ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    bb_services_bind(&g_ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Shared (linked)", wsb, &e), BBF_OK);
    g_wa = bbf_store_open(&sc, wsa, &e);
    g_wb = bbf_store_open(&sc, wsb, &e);
    CHECK(g_wa && g_wb);
    if (!g_wa || !g_wb) return CHECK_DONE("test_ui_publish_window");
    CHECK_EQ_INT(bbf_brand_create(g_wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(g_wb, "Kooch Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_wa, a1, &g_sa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_wb, b1, &g_sb, &e), BBF_OK);
    g_ctx.workspace = g_wa;
    g_ctx.scope = g_sa;
    g_ctx.generation++;

    /* ---- workspace A (local): a ready Reel, an image post with a real (synthetic) picture, a carousel missing a file */
    CHECK_EQ_INT(item(g_wa, &g_sa, "Travel Promo: the journey", "reel", reel), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "Saffron tea ritual", "image", img), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "\xD8\xAC\xD9\x86\xDA\xAF\xD9\x84 \xD9\x87\xDB\x8C\xD8\xB1\xDA\xA9\xD8\xA7\xD9\x86\xDB\x8C", "carousel", car), BBF_OK);
    snprintf(path, sizeof path, "%s\\travel-promo-final-r2.mp4", media);
    {
        static const char vb[] = "SYNTHETIC-FIXTURE not a real mp4: PH07-PUB-I01 window evidence bytes";
        FILE *f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f) { fwrite(vb, 1, sizeof vb - 1, f); fclose(f); }
    }
    attach(reel, "video", path, vid);
    {
        const char *as[1] = { vid };
        CHECK_EQ_INT(draft(g_wa, &g_sa, reel, BB_PUB_FMT_REEL,
                           "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87 \xDA\xA9\xD9\x87 \xD8\xB3\xD9\x81\xD8\xB1 \xD8\xB4\xD8\xB1\xD9\x88\xD8\xB9 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87.\n"
                           "Spring forest tours: DM \"tour\" for dates.",
                           "\xD8\xB7\xD8\xA8\xDB\x8C\xD8\xB9\xD8\xAA\xDA\xAF\xD8\xB1\xD8\xAF\xDB\x8C,travel,kooch", as, 1), BBF_OK);
    }
    snprintf(path, sizeof path, "%s\\saffron-tea-4x5.png", media);
    CHECK_EQ_INT(write_png(path, 1080, 1350, 0), 0);
    attach(img, "image", path, png1);
    {
        const char *as[1] = { png1 };
        CHECK_EQ_INT(draft(g_wa, &g_sa, img, BB_PUB_FMT_IMAGE, "Saffron tea, slow mornings in Kashan.", "tea,saffron", as, 1), BBF_OK);
    }
    snprintf(path, sizeof path, "%s\\forest-1.png", media);
    snprintf(path2, sizeof path2, "%s\\forest-2.png", media);
    CHECK_EQ_INT(write_png(path, 1080, 1350, 1), 0);
    CHECK_EQ_INT(write_png(path2, 1080, 1350, 0), 0);
    attach(car, "image", path, png2);
    attach(car, "image", path2, png3);
    {
        const char *as[2] = { png2, png3 };
        CHECK_EQ_INT(draft(g_wa, &g_sa, car, BB_PUB_FMT_CAROUSEL, "\xD8\xAC\xD9\x86\xDA\xAF\xD9\x84 \xD8\xAF\xD8\xB1 \xD8\xA8\xD9\x87\xD8\xA7\xD8\xB1", "hyrcanian", as, 2), BBF_OK);
    }
    CHECK_EQ_INT(remove(path2), 0);   /* an unavailable asset: the file is gone from this device */
    /* PH07-PUB-INT01 D: a feed post whose tag line starts with a Persian tag (mixed Persian/English hashtags) */
    CHECK_EQ_INT(item(g_wa, &g_sa, "Mixed hashtags (Persian first)", "image", tagc), BBF_OK);
    snprintf(path, sizeof path, "%s\\hashtags-4x5.png", media);
    CHECK_EQ_INT(write_png(path, 1080, 1350, 1), 0);
    attach(tagc, "image", path, tpng);
    {
        const char *as[1] = { tpng };
        CHECK_EQ_INT(draft(g_wa, &g_sa, tagc, BB_PUB_FMT_IMAGE, "\xD8\xB3\xD9\x81\xD8\xB1 \xD8\xA8\xD9\x87 \xD8\xAC\xD9\x86\xDA\xAF\xD9\x84",
                           "\xD8\xB7\xD8\xA8\xDB\x8C\xD8\xB9\xD8\xAA\xDA\xAF\xD8\xB1\xD8\xAF\xDB\x8C,travel,kooch", as, 1), BBF_OK);
    }
    /* PH07-PUB-INT01 C: pre-I02 duplicate drafts of one content item (labelled fixture: storage now refuses a second
     * live draft, so they are written through the legacy-writer test hook); the composer lists them for resolution */
    CHECK_EQ_INT(item(g_wa, &g_sa, "Duplicated drafts (written on two devices)", "reel", dup), BBF_OK);
    {
        static const char *const caps[] = { "Draft written on the laptop: autumn road trip, three stops.",
                                            "Draft written in the studio: autumn road trip, final cut.",
                                            "\xD9\xBE\xDB\x8C\xD8\xB4\xE2\x80\x8C\xD9\x86\xD9\x88\xDB\x8C\xD8\xB3 \xD9\x85\xD9\x88\xD8\xA8\xD8\xA7\xDB\x8C\xD9\x84: \xD8\xB3\xD9\x81\xD8\xB1 \xD9\xBE\xD8\xA7\xDB\x8C\xDB\x8C\xD8\xB2\xDB\x8C",
                                            "Draft from the old build: road trip teaser." };
        int i;
        bb_stg_test_legacy_stage_writes(g_wa, 1);
        for (i = 0; i < 4; i++) CHECK_EQ_INT(draft(g_wa, &g_sa, dup, BB_PUB_FMT_REEL, caps[i], "roadtrip", NULL, 0), BBF_OK);
        bb_stg_test_legacy_stage_writes(g_wa, 0);
    }

    /* ---- workspace B: a draft written while local, then the workspace is linked (drafts read-only, PUB-CR-01) */
    g_ctx.workspace = g_wb;
    g_ctx.scope = g_sb;
    g_ctx.generation++;
    CHECK_EQ_INT(item(g_wb, &g_sb, "Shared brand teaser", "image", lk), BBF_OK);
    snprintf(path, sizeof path, "%s\\teaser.png", media);
    CHECK_EQ_INT(write_png(path, 1080, 1350, 1), 0);
    attach(lk, "image", path, lpng);
    {
        const char *as[1] = { lpng };
        CHECK_EQ_INT(draft(g_wb, &g_sb, lk, BB_PUB_FMT_IMAGE, "Shared teaser caption", "kooch", as, 1), BBF_OK);
    }
    CHECK_EQ_INT(bbf_sync_link(g_wb, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                               "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(g_wb, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
    g_ctx.workspace = g_wa;
    g_ctx.scope = g_sa;
    g_ctx.generation++;

    snprintf(r_reel, sizeof r_reel, "publish/%s", reel);
    snprintf(r_img, sizeof r_img, "publish/%s", img);
    snprintf(r_car, sizeof r_car, "publish/%s", car);
    snprintf(r_plan, sizeof r_plan, "work/content/%s", reel);
    snprintf(r_linked, sizeof r_linked, "publish/%s", lk);
    snprintf(r_dup, sizeof r_dup, "publish/%s", dup);
    snprintf(r_tags, sizeof r_tags, "publish/%s", tagc);
    {
        static bb_selftest_shot shots[] = {
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-03_reel" },
            { NULL, 1, 0, 1600, 1000, 0, 0, 0, "PUB-SOC-03_reel" },
            { NULL, 0, 1, 1600, 1000, 0, 0, 1, "PUB-SOC-03_reel" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "PUB-SOC-03_reel" },
            { NULL, 0, 0, 1280, 720, 0, 0, 0, "PUB-SOC-03_reel" },
            { NULL, 1, 1, 1280, 720, 0, 0, 0, "PUB-SOC-03_reel" },
            { NULL, 0, 0, 1366, 768, 0, 0, 0, "PUB-SOC-03_reel" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 0, "PUB-SOC-03_image" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "PUB-SOC-03_image" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-03_carousel-missing-file" },
            { NULL, 1, 1, 1280, 720, 0, 0, 0, "PUB-SOC-03_carousel-missing-file" },
            { "SOC-02", 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-02_local-drafts" },
            { "SOC-02", 1, 1, 1280, 720, 0, 0, 0, "PUB-SOC-02_local-drafts" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-PLAN-04_publish-entry" },
            /* PH07-PUB-INT01: duplicate-draft resolution (every draft listed, one Keep per row) and the mixed hashtag line */
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-03_duplicate-resolution" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "PUB-SOC-03_duplicate-resolution" },
            { NULL, 0, 1, 1280, 720, 0, 0, 0, "PUB-SOC-03_duplicate-resolution" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-03_hashtags-fa-first" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "PUB-SOC-03_hashtags-fa-first" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "PUB-SOC-03_linked-readonly" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "PUB-SOC-03_linked-readonly" },
        };
        char dir[600];
        int k;
        for (k = 0; k <= 6; k++) shots[k].route = r_reel;
        shots[7].route = shots[8].route = r_img;
        shots[9].route = shots[10].route = r_car;
        shots[13].route = r_plan;
        shots[14].route = shots[15].route = shots[16].route = r_dup;
        shots[17].route = shots[18].route = r_tags;
        shots[19].route = shots[20].route = r_linked;
        g_linked_from = 19;
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        bb_shell_selftest_set_prepare(prepare, NULL);
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_publish_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_publish_window rc=%s %s dir=%s real_storage=1 synthetic_media=1 provider=none network=none\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    /* nothing the window showed changed the content stages or created a publication */
    {
        char *j = bbf_entity_list_json(g_wa, &g_sa, "content_item", 0, &e);
        CHECK(j && !strstr(j, "\"scheduled\"") && !strstr(j, "\"published\""));
        bbf_free(j);
    }
    bb_services_bind(NULL);
    bb_publish_reset_view();
    bb_content_reset_view();
    bbf_store_close(g_wa);
    bbf_store_close(g_wb);
    return CHECK_DONE("test_ui_publish_window");
}
