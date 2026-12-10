/* Procedural asset library — original Blueberry work (no external files).
 * Phase 01R-B final validation: "soft clay diorama" refinement. Rounded (bevelled) boxes, 10-16 segment round parts,
 * capsule limbs, lathe/loft profiles; meshes are crease-smoothed when built (bb3d_mesh_smooth). Recognisable
 * silhouettes for film-set equipment, plus furniture/decor types needed to rebuild the owner's reference rooms. */
#include "bb3d_assets.h"
#include <string.h>

static const bb3d_asset_info ASSETS[] = {
    { "mannequin",        BB3D_CAT_PEOPLE,      "Human mannequin (posable)", "آدمک انسان (قابل ژست)",   {0.50f, 0.30f, 1.75f} },
    { "smartphone",       BB3D_CAT_DEVICE,      "Smartphone",                "گوشی هوشمند",            {0.075f, 0.009f, 0.16f} },
    { "camera",           BB3D_CAT_DEVICE,      "Mirrorless camera",         "دوربین بدون آینه",        {0.13f, 0.18f, 0.09f} },
    { "laptop",           BB3D_CAT_DEVICE,      "Laptop (open)",             "لپ‌تاپ",                 {0.32f, 0.24f, 0.22f} },
    { "tripod",           BB3D_CAT_SUPPORT,     "Tripod (1.4 m)",            "سه‌پایه",                {0.70f, 0.70f, 1.40f} },
    { "phone_on_tripod",  BB3D_CAT_SUPPORT,     "Phone on tripod (portrait)","گوشی روی سه‌پایه",        {0.70f, 0.70f, 1.55f} },
    { "camera_on_tripod", BB3D_CAT_SUPPORT,     "Camera on tripod",          "دوربین روی سه‌پایه",      {0.70f, 0.70f, 1.50f} },
    { "light_stand",      BB3D_CAT_SUPPORT,     "Light stand (1.8 m)",       "پایه نور",               {0.60f, 0.60f, 1.80f} },
    { "ring_light",       BB3D_CAT_LIGHT,       "Ring light 18in on stand",  "رینگ‌لایت روی پایه",      {0.60f, 0.60f, 1.70f} },
    { "softbox",          BB3D_CAT_LIGHT,       "Softbox 60x90 on stand",    "سافت‌باکس روی پایه",      {0.90f, 0.60f, 1.90f} },
    { "led_panel",        BB3D_CAT_LIGHT,       "LED panel on stand",        "پنل LED روی پایه",        {0.40f, 0.60f, 1.80f} },
    { "microphone",       BB3D_CAT_AUDIO,       "Desk microphone on arm",    "میکروفون رومیزی",         {0.15f, 0.15f, 0.35f} },
    { "boom_mic",         BB3D_CAT_AUDIO,       "Boom microphone on stand",  "میکروفون بوم",           {0.30f, 1.20f, 2.00f} },
    { "table",            BB3D_CAT_FURNITURE,   "Table 120x70",              "میز",                   {1.20f, 0.70f, 0.75f} },
    { "counter",          BB3D_CAT_FURNITURE,   "Shop counter 160x60",       "پیشخوان فروشگاه",        {1.60f, 0.60f, 1.00f} },
    { "chair",            BB3D_CAT_FURNITURE,   "Chair",                     "صندلی",                 {0.45f, 0.50f, 0.90f} },
    { "stool",            BB3D_CAT_FURNITURE,   "Bar stool",                 "چهارپایه",               {0.40f, 0.40f, 0.75f} },
    { "shelf",            BB3D_CAT_FURNITURE,   "Wall shelf unit",           "قفسه",                  {1.20f, 0.35f, 1.80f} },
    { "backdrop",         BB3D_CAT_SET,         "Paper backdrop 2.7 m",      "پس‌زمینه کاغذی",          {2.70f, 0.80f, 2.40f} },
    { "plant",            BB3D_CAT_PROP,        "Potted plant",              "گلدان گیاه",             {0.45f, 0.45f, 1.10f} },
    { "product_box",      BB3D_CAT_PROP,        "Product box",               "جعبه محصول",             {0.20f, 0.12f, 0.28f} },
    { "coffee_cup",       BB3D_CAT_PROP,        "Coffee cup",                "فنجان قهوه",             {0.09f, 0.09f, 0.10f} },
    { "tree",             BB3D_CAT_ENVIRONMENT, "Tree (low-poly)",           "درخت",                  {2.40f, 2.40f, 4.50f} },
    { "bench",            BB3D_CAT_ENVIRONMENT, "Park bench",                "نیمکت پارک",             {1.60f, 0.60f, 0.85f} },
    { "building_block",   BB3D_CAT_ENVIRONMENT, "Building facade block",     "بلوک ساختمان",           {6.00f, 4.00f, 7.00f} },
    { "wall_segment",     BB3D_CAT_ENVIRONMENT, "Wall segment 2 m",          "دیوار",                 {2.00f, 0.15f, 2.70f} },
    { "street_lamp",      BB3D_CAT_ENVIRONMENT, "Street lamp",               "چراغ خیابان",            {0.40f, 0.40f, 4.00f} },
    /* --- added in the final validation for photo-derived locations (all scale to the observed size) --- */
    { "bookshelf",        BB3D_CAT_FURNITURE,   "Bookshelf with books 1.2 x 2.2 m", "کتابخانه با کتاب",  {1.20f, 0.32f, 2.20f} },
    { "desk",             BB3D_CAT_FURNITURE,   "Desk, trestle legs 160x80",  "میز کار",               {1.60f, 0.80f, 0.74f} },
    { "office_chair",     BB3D_CAT_FURNITURE,   "Office swivel chair",        "صندلی اداری",           {0.66f, 0.66f, 1.05f} },
    { "monitor",          BB3D_CAT_DEVICE,      "Desktop monitor 27in",       "مانیتور",               {0.62f, 0.20f, 0.52f} },
    { "window",           BB3D_CAT_SET,         "Window (frame + glass) 1.2 x 1.4 m", "پنجره",            {1.20f, 0.10f, 1.40f} },
    { "door",             BB3D_CAT_SET,         "Door with frame 0.9 x 2.1 m", "در",                  {1.00f, 0.10f, 2.15f} },
    { "wall_panel",       BB3D_CAT_SET,         "Wall panel / cladding 1 x 1 m", "پنل دیواری",         {1.00f, 0.05f, 1.00f} },
    { "box_generic",      BB3D_CAT_PROP,        "Rounded block 1 m (generic volume)", "حجم عمومی",     {1.00f, 1.00f, 1.00f} },
    { "pendant_cone",     BB3D_CAT_PROP,        "Pendant lamp, cone shade",   "چراغ آویز مخروطی",       {0.36f, 0.36f, 1.10f} },
    { "pendant_linear",   BB3D_CAT_PROP,        "Pendant lamp, linear 1.2 m", "چراغ آویز خطی",          {1.20f, 0.06f, 1.25f} },
    { "track_light",      BB3D_CAT_PROP,        "Ceiling track spots",        "چراغ ریلی",             {1.20f, 0.12f, 0.25f} },
    { "bar_stool",        BB3D_CAT_FURNITURE,   "Bar stool with back, pedestal", "صندلی بار",          {0.40f, 0.42f, 0.95f} },
    { "cafe_table",       BB3D_CAT_FURNITURE,   "Cafe table, pedestal 60x60", "میز کافه",               {0.60f, 0.60f, 0.72f} },
    { "bentwood_chair",   BB3D_CAT_FURNITURE,   "Bentwood cafe chair",        "صندلی کافه",            {0.42f, 0.48f, 0.88f} },
    { "banquette",        BB3D_CAT_FURNITURE,   "Upholstered banquette 1.6 m", "نیمکت پشتی‌دار",        {1.60f, 0.60f, 0.95f} },
    { "wall_cabinet",     BB3D_CAT_FURNITURE,   "Wall cabinet, louvred doors", "کابینت دیواری",        {1.00f, 0.35f, 0.70f} },
    { "picture_frame",    BB3D_CAT_PROP,        "Framed picture / poster",    "قاب عکس",               {0.60f, 0.03f, 0.80f} },
    { "vase_flowers",     BB3D_CAT_PROP,        "Vase with flowers",          "گلدان گل",              {0.40f, 0.40f, 0.75f} },
    { "clothing_rack",    BB3D_CAT_FURNITURE,   "Clothing rail with garments 1.5 m", "رگال لباس",       {1.50f, 0.50f, 1.65f} },
    { "mirror_round",     BB3D_CAT_SET,         "Round mirror 1.4 m",         "آینه گرد",              {1.40f, 0.08f, 1.40f} },
    { "display_table",    BB3D_CAT_FURNITURE,   "Stone display table",        "میز نمایش سنگی",         {1.20f, 0.60f, 0.45f} },
    { "rock",             BB3D_CAT_PROP,        "Decorative rock",            "سنگ تزئینی",            {0.45f, 0.35f, 0.35f} },
    { "plant_large",      BB3D_CAT_PROP,        "Large leafy plant in planter", "گیاه بزرگ",            {0.80f, 0.80f, 1.90f} },
    { "rug",              BB3D_CAT_PROP,        "Rug 2 x 1.4 m",              "فرش",                  {2.00f, 1.40f, 0.02f} },
    { "ac_unit",          BB3D_CAT_PROP,        "Floor-standing AC unit",     "کولر ایستاده",           {0.50f, 0.30f, 1.70f} },
};

int bb3d_asset_count(void) { return (int)(sizeof ASSETS / sizeof ASSETS[0]); }
const bb3d_asset_info *bb3d_asset_at(int i) { return i >= 0 && i < bb3d_asset_count() ? &ASSETS[i] : NULL; }
const bb3d_asset_info *bb3d_asset_find(const char *id) {
    int i; for (i = 0; i < bb3d_asset_count(); i++) if (!strcmp(ASSETS[i].id, id)) return &ASSETS[i];
    return NULL;
}
const char *bb3d_category_name(bb3d_category c) {
    static const char *n[] = { "people", "device", "support", "light", "audio", "furniture", "set", "environment", "prop" };
    return (unsigned)c < 9 ? n[c] : "?";
}

/* clay palette */
static const float C_BLACK[3] = {0.13f, 0.13f, 0.14f}, C_DARK[3] = {0.22f, 0.22f, 0.24f}, C_METAL[3] = {0.62f, 0.63f, 0.65f};
static const float C_WOOD[3] = {0.62f, 0.45f, 0.30f}, C_WHITE[3] = {0.93f, 0.93f, 0.90f}, C_EMIT[3] = {1.0f, 0.97f, 0.88f};
static const float C_SKIN[3] = {0.84f, 0.74f, 0.64f}, C_GREEN[3] = {0.40f, 0.60f, 0.38f}, C_POT[3] = {0.74f, 0.48f, 0.36f};
static const float C_GLASS[3] = {0.24f, 0.32f, 0.42f}, C_LENS[3] = {0.10f, 0.12f, 0.16f};
#define V(x, y, z) v3make((x), (y), (z))
#define C(def) (color ? color : (def))
static void shade(const float *c, float k, float out[3]) { out[0] = bb3d_clampf(c[0] * k, 0, 1); out[1] = bb3d_clampf(c[1] * k, 0, 1); out[2] = bb3d_clampf(c[2] * k, 0, 1); }
/* deterministic hash -> [0,1) */
static float hrand(unsigned i) { i = (i ^ 61u) ^ (i >> 16); i *= 9u; i ^= i >> 4; i *= 0x27d4eb2du; i ^= i >> 15; return (float)(i & 0xffffu) / 65536.0f; }
/* lathe around the local +Y axis (lenses, light heads pointing forward) */
static void lathe_y(bb3d_mesh *m, m4 xf, v3 at, const float *rz, int n, int segs, const float rgb[3], int emissive) {
    bb3d_lathe(m, m4mul(xf, m4mul(m4translate(at), m4rotx(-90))), rz, n, segs, rgb, emissive);
}

void bb3d_stand_build(bb3d_mesh *m, float h) {
    m4 I = m4identity(); int i; float hub = 0.42f;
    if (h < 0.1f) return;
    bb3d_cyl(m, I, V(0, 0, hub - 0.06f), 0.019f, 0.019f, (h - hub) * 0.55f, 10, C_BLACK);                    /* lower tube */
    bb3d_cyl(m, I, V(0, 0, hub - 0.06f + (h - hub) * 0.55f - 0.02f), 0.013f, 0.013f, (h - hub) * 0.45f + 0.08f, 10, C_DARK); /* riser */
    bb3d_cyl(m, I, V(0, 0, hub - 0.01f), 0.028f, 0.028f, 0.06f, 12, C_BLACK);                                  /* leg hub */
    bb3d_sphere(m, I, V(0.03f, 0, hub + 0.32f), 0.014f, 4, 8, C_DARK);                                        /* lock knob */
    for (i = 0; i < 3; i++) {
        float a = BB3D_DEG2RAD(90.0f + 120.0f * (float)i); v3 foot = V(0.34f * cosf(a), 0.34f * sinf(a), 0.012f);
        bb3d_capsule(m, I, V(0, 0, hub), foot, 0.011f, 0.009f, 6, C_BLACK);
        bb3d_capsule(m, I, V(0, 0, hub - 0.17f), v3scale(foot, 0.55f), 0.006f, 0.006f, 5, C_DARK);            /* brace */
    }
}
void bb3d_tripod_build(bb3d_mesh *m, float h) {
    m4 I = m4identity(); int i; float hub = h * 0.70f;
    bb3d_cyl(m, I, V(0, 0, hub - 0.06f), 0.038f, 0.034f, 0.07f, 14, C_DARK);                                     /* spider */
    bb3d_cyl(m, I, V(0, 0, hub - 0.15f), 0.012f, 0.012f, h - hub + 0.12f, 10, C_METAL);                          /* centre column */
    bb3d_cyl(m, I, V(0, 0, h - 0.04f), 0.032f, 0.026f, 0.04f, 14, C_DARK);                                        /* pan head */
    bb3d_capsule(m, I, V(0, -0.02f, h - 0.02f), V(0, -0.24f, h - 0.10f), 0.008f, 0.007f, 6, C_DARK);              /* pan handle */
    for (i = 0; i < 3; i++) {
        float a = BB3D_DEG2RAD(90.0f + 120.0f * (float)i); v3 top = V(0.03f * cosf(a), 0.03f * sinf(a), hub - 0.03f);
        v3 foot = V(0.34f * cosf(a), 0.34f * sinf(a), 0.015f), mid = v3lerp(top, foot, 0.5f);
        bb3d_capsule(m, I, top, mid, 0.014f, 0.012f, 7, C_DARK);       /* upper section */
        bb3d_capsule(m, I, mid, foot, 0.009f, 0.008f, 6, C_METAL);     /* lower section */
        bb3d_sphere(m, I, foot, 0.016f, 4, 8, C_BLACK);                /* rubber foot */
    }
}
void bb3d_camera_body_build(bb3d_mesh *m, const char *body) {
    m4 I = m4identity();
    if (body && !strcmp(body, "phone_on_tripod")) {
        static const float ring[] = { 0.0f, 0.0f, 0.009f, 0.0f, 0.009f, 0.004f, 0.0f, 0.004f };
        bb3d_rbox(m, I, V(0, 0, 0), V(0.075f, 0.009f, 0.16f), 0.004f, 2, C_BLACK);                 /* portrait phone, back faces +Y */
        bb3d_rbox(m, I, V(0.018f, 0.0055f, 0.055f), V(0.03f, 0.004f, 0.036f), 0.0015f, 1, C_DARK); /* camera bump */
        lathe_y(m, I, V(0.012f, 0.007f, 0.064f), ring, 4, 10, C_LENS, 0);
        lathe_y(m, I, V(0.012f, 0.007f, 0.047f), ring, 4, 10, C_LENS, 0);
        bb3d_rbox(m, I, V(0, -0.009f, 0), V(0.095f, 0.012f, 0.028f), 0.004f, 1, C_DARK);          /* clamp */
        bb3d_cyl(m, I, V(0, -0.009f, -0.09f), 0.008f, 0.008f, 0.08f, 8, C_DARK);                   /* clamp stem */
    } else {
        static const float lens[] = { 0.030f, 0.0f, 0.034f, 0.008f, 0.034f, 0.055f, 0.038f, 0.060f, 0.038f, 0.085f, 0.0f, 0.085f };
        static const float glass[] = { 0.028f, 0.0f, 0.0f, 0.002f };
        bb3d_rbox(m, I, V(0, 0, 0), V(0.13f, 0.065f, 0.085f), 0.012f, 2, C_BLACK);                  /* body */
        bb3d_rbox(m, I, V(0.048f, 0.022f, -0.004f), V(0.038f, 0.035f, 0.076f), 0.012f, 2, C_DARK);    /* grip */
        bb3d_rbox(m, I, V(-0.01f, 0.0f, 0.052f), V(0.05f, 0.045f, 0.03f), 0.008f, 1, C_BLACK);       /* viewfinder hump */
        bb3d_cyl(m, I, V(0.04f, 0.0f, 0.0425f), 0.011f, 0.011f, 0.008f, 12, C_DARK);                  /* dial */
        lathe_y(m, I, V(-0.008f, 0.03f, -0.002f), lens, 6, 16, C_DARK, 0);                           /* lens barrel */
        lathe_y(m, I, V(-0.008f, 0.1155f, -0.002f), glass, 2, 16, C_LENS, 0);                        /* front element */
        bb3d_rbox(m, I, V(0, -0.034f, 0.0f), V(0.08f, 0.004f, 0.055f), 0.002f, 1, C_GLASS);         /* rear screen */
    }
}
void bb3d_light_fixture_build(bb3d_mesh *m, const bb3d_light *l, int lit) {
    m4 I = m4identity(); const float *e = lit ? C_EMIT : C_WHITE;
    switch (l->type) {
    case BB3D_LIGHT_RING: {
        float R = l->size[0] > 0.05f ? l->size[0] * 0.5f : 0.23f;
        bb3d_torus(m, I, V(0, 0, 0), R, 0.03f, 40, 10, V(0, 1, 0), e, lit);
        bb3d_torus(m, I, V(0, -0.012f, 0), R, 0.033f, 40, 8, V(0, 1, 0), C_BLACK, 0);              /* housing behind the diffuser */
        bb3d_rbox(m, I, V(0, -0.03f, -R - 0.03f), V(0.06f, 0.05f, 0.08f), 0.01f, 1, C_BLACK);        /* yoke */
        bb3d_capsule(m, I, V(0, -0.02f, -R + 0.02f), V(0, -0.02f, -0.05f), 0.007f, 0.007f, 6, C_DARK);/* phone arm */
        bb3d_rbox(m, I, V(0, -0.012f, 0), V(0.07f, 0.008f, 0.145f), 0.004f, 2, C_BLACK);             /* phone in the holder */
        break; }
    case BB3D_LIGHT_SOFTBOX: {
        float w = l->size[0] > 0.05f ? l->size[0] : 0.6f, h = l->size[1] > 0.05f ? l->size[1] : 0.9f, d = 0.38f, rim = 0.025f;
        /* fabric body: from the speed ring (behind) to the front opening (+Y), slightly bulged by a mid ring */
        v3 b0 = V(-0.08f, -d, -0.08f), b1 = V(0.08f, -d, -0.08f), b2 = V(0.08f, -d, 0.08f), b3 = V(-0.08f, -d, 0.08f);
        v3 m0 = V(-w * 0.36f, -d * 0.45f, -h * 0.36f), m1 = V(w * 0.36f, -d * 0.45f, -h * 0.36f), m2 = V(w * 0.36f, -d * 0.45f, h * 0.36f), m3 = V(-w * 0.36f, -d * 0.45f, h * 0.36f);
        v3 f0 = V(-w / 2, 0, -h / 2), f1 = V(w / 2, 0, -h / 2), f2 = V(w / 2, 0, h / 2), f3 = V(-w / 2, 0, h / 2);
        bb3d_quad(m, I, b0, b1, m1, m0, C_BLACK, 0); bb3d_quad(m, I, b1, b2, m2, m1, C_BLACK, 0); bb3d_quad(m, I, b2, b3, m3, m2, C_BLACK, 0); bb3d_quad(m, I, b3, b0, m0, m3, C_BLACK, 0);
        bb3d_quad(m, I, m0, m1, f1, f0, C_BLACK, 0); bb3d_quad(m, I, m1, m2, f2, f1, C_BLACK, 0); bb3d_quad(m, I, m2, m3, f3, f2, C_BLACK, 0); bb3d_quad(m, I, m3, m0, f0, f3, C_BLACK, 0);
        /* rim frame around the front + recessed diffuser */
        bb3d_rbox(m, I, V(0, 0, h / 2), V(w + rim, 0.03f, rim), 0.008f, 1, C_DARK); bb3d_rbox(m, I, V(0, 0, -h / 2), V(w + rim, 0.03f, rim), 0.008f, 1, C_DARK);
        bb3d_rbox(m, I, V(w / 2, 0, 0), V(rim, 0.03f, h + rim), 0.008f, 1, C_DARK); bb3d_rbox(m, I, V(-w / 2, 0, 0), V(rim, 0.03f, h + rim), 0.008f, 1, C_DARK);
        bb3d_quad(m, I, V(-w / 2 + rim * 0.5f, -0.01f, -h / 2 + rim * 0.5f), V(w / 2 - rim * 0.5f, -0.01f, -h / 2 + rim * 0.5f), V(w / 2 - rim * 0.5f, -0.01f, h / 2 - rim * 0.5f), V(-w / 2 + rim * 0.5f, -0.01f, h / 2 - rim * 0.5f), e, lit);
        bb3d_cyl_between(m, I, V(0, -d - 0.06f, 0), V(0, -d + 0.005f, 0), 0.075f, 14, C_DARK);       /* speed ring / mount */
        bb3d_rbox(m, I, V(0, -d - 0.05f, -0.07f), V(0.05f, 0.06f, 0.1f), 0.01f, 1, C_BLACK);          /* bracket */
        break; }
    case BB3D_LIGHT_PANEL: {
        float w = l->size[0] > 0.05f ? l->size[0] : 0.3f, h = l->size[1] > 0.05f ? l->size[1] : 0.4f;
        bb3d_rbox(m, I, V(0, -0.025f, 0), V(w, 0.04f, h), 0.012f, 2, C_DARK);
        bb3d_quad(m, I, V(-w * 0.45f, 0.0f, -h * 0.45f), V(w * 0.45f, 0.0f, -h * 0.45f), V(w * 0.45f, 0.0f, h * 0.45f), V(-w * 0.45f, 0.0f, h * 0.45f), e, lit);
        bb3d_capsule(m, I, V(-w * 0.5f, -0.03f, 0), V(-w * 0.5f - 0.03f, -0.05f, -h * 0.5f - 0.05f), 0.008f, 0.008f, 6, C_BLACK);
        bb3d_capsule(m, I, V(w * 0.5f, -0.03f, 0), V(w * 0.5f + 0.03f, -0.05f, -h * 0.5f - 0.05f), 0.008f, 0.008f, 6, C_BLACK);
        break; }
    case BB3D_LIGHT_SPOT: {
        static const float head[] = { 0.05f, -0.20f, 0.085f, -0.17f, 0.095f, 0.0f, 0.0f, 0.0f };
        static const float lensd[] = { 0.0f, 0.0f, 0.082f, 0.0f, 0.082f, 0.012f, 0.0f, 0.012f };
        lathe_y(m, I, V(0, 0, 0), head, 4, 16, C_BLACK, 0);
        lathe_y(m, I, V(0, 0.0f, 0), lensd, 4, 16, e, lit);
        break; }
    case BB3D_LIGHT_POINT:
        bb3d_sphere(m, I, V(0, 0, 0), 0.07f, 6, 12, e);
        break;
    default: break;
    }
}
void bb3d_mannequin_build(bb3d_mesh *m, bb3d_pose pose, float height, float phase, const float *clothing) {
    m4 S = m4scale(v3make(height / 1.75f, height / 1.75f, height / 1.75f));
    const float *cloth = clothing ? clothing : C_GLASS; float pants[3], shoes[3];
    float hip_z = 0.92f, leg_a[2] = {0, 0}, knee[2] = {0, 0}, arm_f[2] = {5, 5}, arm_b[2] = {8, 8}, elbow[2] = {8, 8}, lean = 0;
    static const float LEGS[2] = {-0.095f, 0.095f}, SH[2] = {-0.195f, 0.195f};
    int i;
    shade(cloth, 0.62f, pants); shade(C_DARK, 1.0f, shoes);
    switch (pose) {
    case BB3D_POSE_SITTING: hip_z = 0.50f; leg_a[0] = leg_a[1] = 88; knee[0] = knee[1] = 88; arm_f[0] = arm_f[1] = 35; elbow[0] = elbow[1] = 45; lean = -4; break;
    case BB3D_POSE_TALKING: arm_f[1] = 25; elbow[1] = 75; arm_f[0] = 15; elbow[0] = 55; arm_b[1] = 12; break;
    case BB3D_POSE_POINTING: arm_f[1] = 85; arm_b[1] = 20; elbow[1] = 5; break;
    case BB3D_POSE_WALKING: {
        float s = sinf(2 * BB3D_PI * phase);
        leg_a[0] = 22 * s; leg_a[1] = -22 * s; knee[0] = s < 0 ? -25 * s : 5; knee[1] = s > 0 ? 25 * s : 5;
        arm_f[0] = -18 * s; arm_f[1] = 18 * s; elbow[0] = elbow[1] = 20; break; }
    default: break;
    }
    /* legs: capsule thigh + shin, rounded shoe */
    for (i = 0; i < 2; i++) {
        float a = BB3D_DEG2RAD(leg_a[i]), k = BB3D_DEG2RAD(leg_a[i] - knee[i]);
        v3 hip = V(LEGS[i], 0, hip_z), kn = v3add(hip, V(0, 0.44f * sinf(a), -0.44f * cosf(a)));
        v3 an = v3add(kn, V(0, 0.42f * sinf(k), -0.42f * cosf(k)));
        if (pose != BB3D_POSE_SITTING && pose != BB3D_POSE_WALKING) an.z = 0.08f;
        bb3d_capsule(m, S, hip, kn, 0.072f, 0.056f, 12, pants);
        bb3d_capsule(m, S, kn, an, 0.052f, 0.040f, 12, pants);
        bb3d_rbox(m, S, v3add(an, V(0, 0.055f, -0.045f)), V(0.095f, 0.25f, 0.075f), 0.035f, 2, shoes);
    }
    /* pelvis, lofted torso, neck, head (lean rotates the upper body about the hip axis) */
    {
        m4 L = m4mul(S, m4mul(m4translate(V(0, 0, hip_z)), m4mul(m4rotx(lean), m4translate(V(0, 0, -hip_z)))));
        float top = hip_z + 0.53f;
        static const float torso[6][4] = { {0.00f, 0.165f, 0.105f, 0.0f}, {0.12f, 0.150f, 0.095f, 0.0f}, {0.27f, 0.175f, 0.110f, 0.005f},
                                           {0.40f, 0.195f, 0.112f, 0.0f}, {0.49f, 0.175f, 0.095f, -0.005f}, {0.545f, 0.07f, 0.06f, -0.005f} };
        bb3d_ellipsoid(m, S, V(0, 0, hip_z + 0.01f), V(0.17f, 0.11f, 0.10f), 6, 14, pants);
        bb3d_loft(m, m4mul(L, m4translate(V(0, 0, hip_z - 0.01f))), torso, 6, 16, cloth);
        bb3d_cyl(m, L, V(0, -0.005f, top - 0.03f), 0.045f, 0.042f, 0.10f, 12, C_SKIN);
        bb3d_ellipsoid(m, L, V(0, 0.005f, top + 0.16f), V(0.083f, 0.095f, 0.112f), 8, 16, C_SKIN);
        bb3d_ellipsoid(m, L, V(0, 0.085f, top + 0.15f), V(0.016f, 0.022f, 0.026f), 4, 8, C_SKIN);     /* nose: shows facing (+Y) */
        { float hair[3]; shade(C_DARK, 1.15f, hair); bb3d_ellipsoid(m, L, V(0, -0.012f, top + 0.19f), V(0.088f, 0.094f, 0.092f), 6, 14, hair); }
        for (i = 0; i < 2; i++) {
            float f = BB3D_DEG2RAD(arm_f[i]), b = BB3D_DEG2RAD(arm_b[i]) * (i ? 1.0f : -1.0f), fe = BB3D_DEG2RAD(arm_f[i] + elbow[i]);
            v3 sh = V(SH[i], 0, top - 0.07f);
            v3 el = v3add(sh, v3scale(v3norm(V(sinf(b), sinf(f) * cosf(b), -cosf(f) * cosf(b))), 0.29f));
            v3 wr = v3add(el, v3scale(v3norm(V(sinf(b) * 0.5f, sinf(fe), -cosf(fe))), 0.26f));
            v3 hd = v3add(wr, v3scale(v3norm(v3sub(wr, el)), 0.06f));
            bb3d_sphere(m, L, sh, 0.058f, 6, 12, cloth);
            bb3d_capsule(m, L, sh, el, 0.050f, 0.042f, 12, cloth);
            bb3d_capsule(m, L, el, wr, 0.038f, 0.031f, 12, C_SKIN);
            bb3d_ellipsoid(m, L, hd, V(0.032f, 0.026f, 0.05f), 5, 10, C_SKIN);
        }
    }
}

/* ---------------------------------------------------------------- furniture / decor helpers */
static void books_row(bb3d_mesh *m, m4 I, float x0, float x1, float z, float maxh, float depth, unsigned seed) {
    static const float PAL[10][3] = { {0.80f,0.30f,0.28f}, {0.25f,0.42f,0.70f}, {0.93f,0.88f,0.78f}, {0.85f,0.70f,0.30f}, {0.30f,0.55f,0.40f},
                                      {0.60f,0.25f,0.30f}, {0.20f,0.22f,0.26f}, {0.95f,0.95f,0.92f}, {0.45f,0.62f,0.80f}, {0.90f,0.55f,0.25f} };
    float x = x0 + 0.004f; unsigned k = seed;
    while (x < x1 - 0.02f) {
        float t = 0.018f + 0.03f * hrand(k * 3 + 1), h = maxh * (0.68f + 0.3f * hrand(k * 3 + 2)); int ci = (int)(hrand(k * 3 + 3) * 10) % 10;
        if (x + t > x1 - 0.004f) t = x1 - 0.004f - x;
        if (t < 0.008f) break;
        if (hrand(k * 7 + 5) < 0.08f) { x += t + 0.01f; k++; continue; }   /* occasional gap */
        bb3d_box(m, I, V(x + t * 0.5f, 0.01f, z + h * 0.5f), V(t * 0.94f, depth * 0.8f, h), PAL[ci]);
        x += t; k++;
    }
}
static void garment(bb3d_mesh *m, m4 I, v3 hook, float len, float wid, const float rgb[3], int trousers) {
    /* hanger + a garment hanging below it; like real clothes on a rail its flat face is across the rail (local Y) */
    float rings[4][4]; int k;
    static const float TOP[2][4][2] = { { {0.48f, 0.05f}, {0.44f, 0.06f}, {0.50f, 0.055f}, {0.42f, 0.04f} },     /* jacket / dress */
                                        { {0.32f, 0.03f}, {0.36f, 0.035f}, {0.38f, 0.04f}, {0.36f, 0.035f} } };  /* trousers */
    static const float ZF[4] = { 0.0f, 0.45f, 0.88f, 1.0f };
    bb3d_capsule(m, I, v3add(hook, V(0, -wid * 0.42f, -0.06f)), v3add(hook, V(0, wid * 0.42f, -0.06f)), 0.006f, 0.006f, 5, C_WOOD);
    bb3d_capsule(m, I, hook, v3add(hook, V(0, 0, -0.06f)), 0.004f, 0.004f, 4, C_METAL);
    for (k = 0; k < 4; k++) { rings[k][0] = len * ZF[k]; rings[k][1] = TOP[trousers][k][1]; rings[k][2] = wid * TOP[trousers][k][0]; rings[k][3] = 0; }
    {   /* loft builds along +Z: build upside down below the hook */
        m4 T = m4mul(I, m4mul(m4translate(v3add(hook, V(0, 0, -0.07f))), m4rotx(180)));
        bb3d_loft(m, T, (const float (*)[4])rings, 4, 10, rgb);
    }
}
static void pendant(bb3d_mesh *m, m4 I, float cord, const float *shade_c, int cone) {
    static const float SH_CONE[] = { 0.03f, 0.30f, 0.05f, 0.29f, 0.17f, 0.06f, 0.18f, 0.03f, 0.165f, 0.035f, 0.02f, 0.20f };
    static const float BULB[] = { 0.0f, 0.0f, 0.04f, 0.03f, 0.03f, 0.08f, 0.0f, 0.09f };
    bb3d_cyl(m, I, V(0, 0, 0.30f), 0.004f, 0.004f, cord, 5, C_DARK);
    bb3d_cyl(m, I, V(0, 0, 0.30f + cord - 0.02f), 0.04f, 0.04f, 0.02f, 12, C_DARK);    /* ceiling rose */
    if (cone) bb3d_lathe(m, I, SH_CONE, 6, 18, shade_c, 0);
    bb3d_lathe(m, I, BULB, 4, 10, C_EMIT, 1);
}

int bb3d_asset_build(const char *id, bb3d_mesh *m, const float *color) {
    m4 I = m4identity(); int i;
    if (!strcmp(id, "mannequin")) { bb3d_mannequin_build(m, BB3D_POSE_STANDING, 1.75f, 0, color); return 0; }
    if (!strcmp(id, "smartphone")) { bb3d_rbox(m, I, V(0, 0, 0.08f), V(0.075f, 0.009f, 0.16f), 0.004f, 2, C(C_BLACK)); return 0; }
    if (!strcmp(id, "camera")) { m4 T = m4translate(V(0, 0, 0.045f)); bb3d_mesh t; bb3d_mesh_init(&t); bb3d_camera_body_build(&t, "camera"); bb3d_mesh_append(m, &t, T); bb3d_mesh_free(&t); return 0; }
    if (!strcmp(id, "laptop")) {
        m4 R = m4mul(m4translate(V(0, 0.105f, 0.018f)), m4rotx(-15));
        bb3d_rbox(m, I, V(0, 0, 0.009f), V(0.32f, 0.22f, 0.016f), 0.006f, 2, C(C_METAL));
        bb3d_rbox(m, R, V(0, 0, 0.105f), V(0.32f, 0.008f, 0.21f), 0.004f, 1, C(C_METAL));
        bb3d_quad(m, R, V(-0.15f, -0.0045f, 0.01f), V(0.15f, -0.0045f, 0.01f), V(0.15f, -0.0045f, 0.2f), V(-0.15f, -0.0045f, 0.2f), C_GLASS, 0);
        return 0;
    }
    if (!strcmp(id, "monitor")) {
        bb3d_rbox(m, I, V(0, 0, 0.33f), V(0.62f, 0.025f, 0.37f), 0.008f, 2, C(C_BLACK));
        bb3d_rbox(m, I, V(0, 0.08f, 0.19f), V(0.05f, 0.025f, 0.30f), 0.008f, 1, C_DARK);
        bb3d_rbox(m, I, V(0, 0.07f, 0.008f), V(0.24f, 0.18f, 0.014f), 0.006f, 1, C_DARK);
        return 0;
    }
    if (!strcmp(id, "tripod")) { bb3d_tripod_build(m, 1.4f); return 0; }
    if (!strcmp(id, "phone_on_tripod") || !strcmp(id, "camera_on_tripod")) {
        float h = 1.45f; bb3d_mesh t; bb3d_mesh_init(&t);
        bb3d_tripod_build(m, h); bb3d_camera_body_build(&t, id);
        /* the camera body is centred on its origin (0.085 m tall): seat it on the pan head; the phone's clamp stem reaches down 0.09 m */
        bb3d_mesh_append(m, &t, m4translate(V(0, 0, h + (strcmp(id, "camera_on_tripod") ? 0.08f : 0.044f)))); bb3d_mesh_free(&t);
        return 0;
    }
    if (!strcmp(id, "light_stand")) { bb3d_stand_build(m, 1.8f); return 0; }
    if (!strcmp(id, "ring_light") || !strcmp(id, "softbox") || !strcmp(id, "led_panel")) {
        bb3d_light l; bb3d_mesh t; float h = !strcmp(id, "ring_light") ? 1.45f : 1.6f;
        memset(&l, 0, sizeof l);
        l.type = !strcmp(id, "ring_light") ? BB3D_LIGHT_RING : !strcmp(id, "softbox") ? BB3D_LIGHT_SOFTBOX : BB3D_LIGHT_PANEL;
        bb3d_stand_build(m, h); bb3d_mesh_init(&t); bb3d_light_fixture_build(&t, &l, 0);
        bb3d_mesh_append(m, &t, m4translate(V(0, 0, h))); bb3d_mesh_free(&t);
        return 0;
    }
    if (!strcmp(id, "microphone")) {
        static const float base[] = { 0.07f, 0.0f, 0.07f, 0.01f, 0.05f, 0.02f, 0.0f, 0.02f };
        bb3d_lathe(m, I, base, 4, 16, C_BLACK, 0);
        bb3d_capsule(m, I, V(0, 0, 0.015f), V(0, 0.05f, 0.22f), 0.007f, 0.007f, 6, C_BLACK);
        bb3d_capsule(m, I, V(0, 0.035f, 0.22f), V(0, 0.085f, 0.31f), 0.03f, 0.032f, 12, C(C_DARK));
        return 0;
    }
    if (!strcmp(id, "boom_mic")) {
        bb3d_stand_build(m, 1.9f);
        bb3d_capsule(m, I, V(0, -0.3f, 1.9f), V(0, 0.9f, 2.0f), 0.011f, 0.009f, 6, C_METAL);
        bb3d_capsule(m, I, V(0, 0.86f, 1.96f), V(0, 0.93f, 1.80f), 0.022f, 0.022f, 10, C(C_DARK));
        return 0;
    }
    if (!strcmp(id, "table") || !strcmp(id, "counter")) {
        int ctr = !strcmp(id, "counter"); float w = ctr ? 1.6f : 1.2f, d = ctr ? 0.6f : 0.7f, h = ctr ? 1.0f : 0.75f;
        bb3d_rbox(m, I, V(0, 0, h - 0.025f), V(w, d, 0.05f), 0.015f, 2, C(C_WOOD));
        if (ctr) {
            float plinth[3], body[3]; if (color) shade(color, 0.78f, body); else memcpy(body, C_WHITE, sizeof body); shade(body, 0.7f, plinth);
            bb3d_rbox(m, I, V(0, 0.02f, (h - 0.05f) / 2 + 0.04f), V(w - 0.06f, d - 0.08f, h - 0.13f), 0.02f, 2, body);
            bb3d_rbox(m, I, V(0, 0.04f, 0.04f), V(w - 0.1f, d - 0.14f, 0.08f), 0.01f, 1, plinth);
        } else for (i = 0; i < 4; i++) bb3d_cyl(m, I, V((i & 1 ? 1 : -1) * (w / 2 - 0.07f), (i & 2 ? 1 : -1) * (d / 2 - 0.07f), 0), 0.022f, 0.028f, h - 0.05f, 10, C_DARK);
        return 0;
    }
    if (!strcmp(id, "desk")) {
        /* thin white top with a visible edge band, steel trestle legs (two A-frames + cross bar) */
        float w = 1.6f, d = 0.8f, h = 0.74f, edge[3];
        shade(C(C_WHITE), 0.85f, edge);
        bb3d_rbox(m, I, V(0, 0, h - 0.012f), V(w, d, 0.024f), 0.006f, 1, C(C_WHITE));
        bb3d_box(m, I, V(0, 0, h - 0.026f), V(w - 0.01f, d - 0.01f, 0.006f), edge);
        for (i = 0; i < 2; i++) {
            float x = (i ? 1 : -1) * (w * 0.5f - 0.18f);
            bb3d_capsule(m, I, V(x - 0.12f, -d * 0.42f, h - 0.03f), V(x - 0.02f, -d * 0.40f, 0.01f), 0.008f, 0.008f, 6, C_METAL);
            bb3d_capsule(m, I, V(x + 0.12f, -d * 0.42f, h - 0.03f), V(x + 0.02f, -d * 0.40f, 0.01f), 0.008f, 0.008f, 6, C_METAL);
            bb3d_capsule(m, I, V(x - 0.12f, d * 0.42f, h - 0.03f), V(x - 0.02f, d * 0.40f, 0.01f), 0.008f, 0.008f, 6, C_METAL);
            bb3d_capsule(m, I, V(x + 0.12f, d * 0.42f, h - 0.03f), V(x + 0.02f, d * 0.40f, 0.01f), 0.008f, 0.008f, 6, C_METAL);
            bb3d_capsule(m, I, V(x, -d * 0.41f, 0.25f), V(x, d * 0.41f, 0.25f), 0.007f, 0.007f, 6, C_METAL);
            bb3d_capsule(m, I, V(x - 0.1f, -d * 0.41f, 0.5f), V(x + 0.1f, d * 0.41f, 0.12f), 0.005f, 0.005f, 5, C_METAL);
        }
        bb3d_capsule(m, I, V(-w * 0.5f + 0.18f, 0, 0.25f), V(w * 0.5f - 0.18f, 0, 0.25f), 0.007f, 0.007f, 6, C_METAL);
        return 0;
    }
    if (!strcmp(id, "chair") || !strcmp(id, "stool")) {
        int st = !strcmp(id, "stool"); float sh = st ? 0.72f : 0.45f;
        bb3d_rbox(m, I, V(0, 0, sh), V(st ? 0.38f : 0.45f, st ? 0.38f : 0.45f, 0.045f), 0.018f, 2, C(C_WOOD));
        for (i = 0; i < 4; i++) bb3d_cyl(m, I, V((i & 1 ? 1 : -1) * 0.17f, (i & 2 ? 1 : -1) * 0.17f, 0), 0.016f, 0.02f, sh - 0.02f, 8, C_DARK);
        if (!st) {   /* backrest behind the sitter (sitter faces +Y) */
            bb3d_cyl(m, I, V(-0.17f, -0.19f, sh), 0.016f, 0.016f, 0.36f, 8, C_DARK); bb3d_cyl(m, I, V(0.17f, -0.19f, sh), 0.016f, 0.016f, 0.36f, 8, C_DARK);
            bb3d_rbox(m, I, V(0, -0.2f, sh + 0.30f), V(0.44f, 0.035f, 0.2f), 0.014f, 2, C(C_WOOD));
        } else bb3d_torus(m, I, V(0, 0, 0.25f), 0.2f, 0.01f, 16, 5, V(0, 0, 1), C_DARK, 0);
        return 0;
    }
    if (!strcmp(id, "office_chair")) {
        const float *c = C(C_BLACK); float al[3]; shade(C_METAL, 1.0f, al);
        for (i = 0; i < 5; i++) {
            float a = BB3D_DEG2RAD(90.0f + 72.0f * (float)i); v3 tip = V(0.30f * cosf(a), 0.30f * sinf(a), 0.07f);
            bb3d_capsule(m, I, V(0, 0, 0.10f), tip, 0.022f, 0.016f, 8, al);
            bb3d_ellipsoid(m, I, v3add(tip, V(0, 0, -0.035f)), V(0.03f, 0.022f, 0.03f), 4, 8, C_BLACK);  /* caster */
        }
        bb3d_cyl(m, I, V(0, 0, 0.09f), 0.03f, 0.022f, 0.36f, 12, C_DARK);                                 /* gas lift */
        bb3d_rbox(m, I, V(0, 0.02f, 0.47f), V(0.50f, 0.48f, 0.08f), 0.035f, 2, c);                     /* seat */
        bb3d_rbox(m, I, V(0, -0.24f, 0.78f), V(0.46f, 0.05f, 0.50f), 0.05f, 2, c);                     /* mesh back */
        bb3d_capsule(m, I, V(0, -0.20f, 0.47f), V(0, -0.24f, 0.56f), 0.025f, 0.025f, 8, C_DARK);          /* back spine */
        for (i = 0; i < 2; i++) {
            float x = i ? 0.27f : -0.27f;
            bb3d_capsule(m, I, V(x, -0.05f, 0.47f), V(x, -0.02f, 0.66f), 0.014f, 0.014f, 6, C_DARK);
            bb3d_rbox(m, I, V(x, 0.03f, 0.67f), V(0.06f, 0.24f, 0.035f), 0.015f, 1, c);
        }
        return 0;
    }
    if (!strcmp(id, "bar_stool")) {
        static const float seat[] = { 0.0f, 0.0f, 0.18f, 0.0f, 0.195f, 0.03f, 0.185f, 0.065f, 0.0f, 0.075f };
        static const float base[] = { 0.0f, 0.0f, 0.20f, 0.0f, 0.20f, 0.012f, 0.06f, 0.03f, 0.0f, 0.035f };
        bb3d_lathe(m, I, base, 5, 18, C_BLACK, 0);
        bb3d_cyl(m, I, V(0, 0, 0.03f), 0.025f, 0.025f, 0.62f, 10, C_BLACK);
        bb3d_torus(m, I, V(0, 0, 0.32f), 0.15f, 0.009f, 16, 5, V(0, 0, 1), C_DARK, 0);
        bb3d_lathe(m, m4translate(V(0, 0, 0.64f)), seat, 5, 18, C(C_WOOD), 0);
        bb3d_rbox(m, I, V(0, -0.17f, 0.90f), V(0.30f, 0.05f, 0.18f), 0.03f, 2, C(C_WOOD));            /* low back */
        bb3d_capsule(m, I, V(0, -0.12f, 0.70f), V(0, -0.17f, 0.82f), 0.012f, 0.012f, 6, C_BLACK);
        return 0;
    }
    if (!strcmp(id, "cafe_table")) {
        float edge[3]; shade(C(C_WHITE), 0.82f, edge);
        bb3d_rbox(m, I, V(0, 0, 0.705f), V(0.6f, 0.6f, 0.03f), 0.01f, 2, C(C_WHITE));
        bb3d_box(m, I, V(0, 0, 0.684f), V(0.58f, 0.58f, 0.012f), edge);
        bb3d_cyl(m, I, V(0, 0, 0.02f), 0.025f, 0.025f, 0.67f, 10, C_METAL);
        bb3d_capsule(m, I, V(-0.22f, -0.22f, 0.015f), V(0.22f, 0.22f, 0.015f), 0.014f, 0.014f, 6, C_METAL);
        bb3d_capsule(m, I, V(-0.22f, 0.22f, 0.015f), V(0.22f, -0.22f, 0.015f), 0.014f, 0.014f, 6, C_METAL);
        return 0;
    }
    if (!strcmp(id, "bentwood_chair")) {
        static const float seat[] = { 0.0f, 0.0f, 0.2f, 0.0f, 0.21f, 0.025f, 0.2f, 0.05f, 0.0f, 0.055f };
        const float *wd = C(C_WOOD); float cush[3]; shade(C_DARK, 1.2f, cush);
        bb3d_lathe(m, m4translate(V(0, 0, 0.42f)), seat, 5, 18, cush, 0);
        for (i = 0; i < 4; i++) { float sx = (i & 1) ? 1.0f : -1.0f, sy = (i & 2) ? 1.0f : -1.0f;
            bb3d_capsule(m, I, V(sx * 0.15f, sy * 0.15f, 0.44f), V(sx * 0.19f, sy * 0.19f, 0.01f), 0.014f, 0.012f, 6, wd); }
        bb3d_torus(m, I, V(0, 0, 0.22f), 0.17f, 0.008f, 18, 5, V(0, 0, 1), wd, 0);
        /* bent back: two posts and an arched rail */
        bb3d_capsule(m, I, V(-0.15f, -0.17f, 0.44f), V(-0.17f, -0.22f, 0.86f), 0.014f, 0.013f, 6, wd);
        bb3d_capsule(m, I, V(0.15f, -0.17f, 0.44f), V(0.17f, -0.22f, 0.86f), 0.014f, 0.013f, 6, wd);
        for (i = 0; i < 6; i++) {
            float a0 = BB3D_PI * (float)i / 6.0f, a1 = BB3D_PI * (float)(i + 1) / 6.0f;
            bb3d_capsule(m, I, V(-0.17f * cosf(a0), -0.22f, 0.86f + 0.04f * sinf(a0)), V(-0.17f * cosf(a1), -0.22f, 0.86f + 0.04f * sinf(a1)), 0.016f, 0.016f, 6, wd);
        }
        bb3d_capsule(m, I, V(-0.16f, -0.20f, 0.66f), V(0.16f, -0.20f, 0.66f), 0.012f, 0.012f, 6, wd);
        return 0;
    }
    if (!strcmp(id, "banquette")) {
        const float *c = C(C_WOOD); float base[3]; shade(c, 0.65f, base);
        bb3d_rbox(m, I, V(0, 0.05f, 0.19f), V(1.6f, 0.5f, 0.36f), 0.03f, 2, base);
        bb3d_rbox(m, I, V(0, 0.06f, 0.42f), V(1.58f, 0.5f, 0.12f), 0.05f, 2, c);                         /* seat cushion */
        bb3d_rbox(m, I, V(0, -0.22f, 0.70f), V(1.58f, 0.16f, 0.50f), 0.06f, 2, c);                       /* back cushion */
        return 0;
    }
    if (!strcmp(id, "wall_cabinet")) {
        const float *c = C(C_WOOD); float dk[3]; shade(c, 0.7f, dk);
        bb3d_rbox(m, I, V(0, 0, 0.35f), V(1.0f, 0.35f, 0.70f), 0.012f, 1, c);
        for (i = 0; i < 2; i++) { float x = i ? 0.25f : -0.25f; int k;
            for (k = 0; k < 7; k++) bb3d_box(m, I, V(x, 0.177f, 0.10f + 0.08f * (float)k), V(0.42f, 0.006f, 0.02f), dk); }
        return 0;
    }
    if (!strcmp(id, "shelf")) {
        for (i = 0; i < 5; i++) bb3d_rbox(m, I, V(0, 0, 0.02f + 0.43f * (float)i), V(1.2f, 0.35f, 0.03f), 0.008f, 1, C(C_WOOD));
        bb3d_rbox(m, I, V(-0.6f, 0, 0.9f), V(0.03f, 0.35f, 1.8f), 0.008f, 1, C(C_WOOD));
        bb3d_rbox(m, I, V(0.6f, 0, 0.9f), V(0.03f, 0.35f, 1.8f), 0.008f, 1, C(C_WOOD));
        return 0;
    }
    if (!strcmp(id, "bookshelf")) {
        /* carcass 1.2 x 0.32 x 2.2 with 6 shelves; book spines face +Y (into the room) */
        const float *c = C(C_WOOD); float back[3]; int k; shade(c, 0.85f, back);
        bb3d_box(m, I, V(0, -0.15f, 1.1f), V(1.2f, 0.02f, 2.2f), back);
        bb3d_rbox(m, I, V(-0.59f, 0, 1.1f), V(0.022f, 0.32f, 2.2f), 0.005f, 1, c);
        bb3d_rbox(m, I, V(0.59f, 0, 1.1f), V(0.022f, 0.32f, 2.2f), 0.005f, 1, c);
        bb3d_rbox(m, I, V(0.0f, 0, 1.1f), V(0.02f, 0.32f, 2.2f), 0.005f, 1, c);
        for (k = 0; k <= 6; k++) {
            float z = 0.02f + (2.16f / 6.0f) * (float)k;
            bb3d_rbox(m, I, V(0, 0, z), V(1.2f, 0.32f, 0.022f), 0.005f, 1, c);
            if (k < 6) { books_row(m, I, -0.58f, -0.01f, z + 0.011f, 0.30f, 0.26f, (unsigned)k * 97u + 11u); books_row(m, I, 0.01f, 0.58f, z + 0.011f, 0.30f, 0.26f, (unsigned)k * 131u + 7u); }
        }
        return 0;
    }
    if (!strcmp(id, "backdrop")) {
        static const float paper[3] = {0.80f, 0.82f, 0.86f};
        const float *pc = C(paper);
        { bb3d_mesh t; bb3d_mesh_init(&t); bb3d_stand_build(&t, 2.4f);
          bb3d_mesh_append(m, &t, m4translate(V(-1.35f, 0, 0))); bb3d_mesh_clear(&t); bb3d_stand_build(&t, 2.4f);
          bb3d_mesh_append(m, &t, m4translate(V(1.35f, 0, 0))); bb3d_mesh_free(&t); }
        bb3d_cyl_between(m, I, V(-1.4f, 0, 2.38f), V(1.4f, 0, 2.38f), 0.045f, 16, pc);
        /* sweep: vertical sheet then a smooth curve onto the floor toward +Y */
        bb3d_grid_quad(m, I, V(-1.3f, 0.03f, 0.35f), V(1.3f, 0.03f, 0.35f), V(1.3f, 0.03f, 2.36f), V(-1.3f, 0.03f, 2.36f), 6, 4, pc, 0);
        for (i = 0; i < 8; i++) {
            float a0 = BB3D_PI * 0.5f * (float)i / 8, a1 = BB3D_PI * 0.5f * (float)(i + 1) / 8, r = 0.35f;
            float y0 = 0.03f + r * (1 - cosf(a0)), z0 = r * (1 - sinf(a0)), y1 = 0.03f + r * (1 - cosf(a1)), z1 = r * (1 - sinf(a1));
            bb3d_grid_quad(m, I, V(-1.3f, y0, z0 + 0.002f), V(1.3f, y0, z0 + 0.002f), V(1.3f, y1, z1 + 0.002f), V(-1.3f, y1, z1 + 0.002f), 6, 1, pc, 0);
        }
        bb3d_grid_quad(m, I, V(-1.3f, 0.38f, 0.002f), V(1.3f, 0.38f, 0.002f), V(1.3f, 0.95f, 0.002f), V(-1.3f, 0.95f, 0.002f), 6, 2, pc, 0);
        return 0;
    }
    if (!strcmp(id, "plant")) {
        static const float pot[] = { 0.0f, 0.0f, 0.13f, 0.0f, 0.17f, 0.28f, 0.185f, 0.30f, 0.185f, 0.33f, 0.16f, 0.33f, 0.0f, 0.31f };
        bb3d_lathe(m, I, pot, 7, 16, C_POT, 0);
        bb3d_ellipsoid(m, I, V(0, 0, 0.66f), V(0.27f, 0.27f, 0.30f), 8, 14, C(C_GREEN));
        for (i = 0; i < 4; i++) { float a = BB3D_DEG2RAD(45.0f + 90.0f * (float)i);
            bb3d_ellipsoid(m, I, V(0.17f * cosf(a), 0.17f * sinf(a), 0.55f + 0.12f * hrand((unsigned)i)), V(0.17f, 0.17f, 0.2f), 6, 12, C(C_GREEN)); }
        return 0;
    }
    if (!strcmp(id, "plant_large")) {
        const float *g = C(C_GREEN); float g2[3]; shade(g, 0.8f, g2);
        bb3d_rbox(m, I, V(0, 0, 0.22f), V(0.42f, 0.42f, 0.44f), 0.03f, 2, C_POT);
        for (i = 0; i < 11; i++) {
            float a = BB3D_DEG2RAD(33.0f * (float)i + 17.0f * hrand((unsigned)i + 3u)), el = 0.35f + 0.9f * hrand((unsigned)i * 5u + 1u), len = 0.55f + 0.35f * hrand((unsigned)i * 7u + 2u);
            v3 base = V(0, 0, 0.42f), tip = V(len * 0.55f * cosf(a), len * 0.55f * sinf(a), 0.42f + el + 0.2f);
            v3 mid = v3lerp(base, tip, 0.55f);
            bb3d_capsule(m, I, base, mid, 0.008f, 0.006f, 5, g2);
            {   /* leaf blade: flattened ellipsoid oriented along the stem */
                v3 d = v3norm(v3sub(tip, mid)); float yaw = BB3D_RAD2DEG(atan2f(-d.x, d.y)), pitch = BB3D_RAD2DEG(asinf(bb3d_clampf(d.z, -1, 1)));
                m4 T = m4mul(I, m4trs(v3lerp(mid, tip, 0.5f), V(yaw, pitch, 0), V(1, 1, 1)));
                bb3d_ellipsoid(m, T, V(0, 0, 0), V(0.09f, v3len(v3sub(tip, mid)) * 0.6f, 0.012f), 4, 10, (i & 1) ? g : g2);
            }
        }
        return 0;
    }
    if (!strcmp(id, "vase_flowers")) {
        static const float vase[] = { 0.0f, 0.0f, 0.06f, 0.0f, 0.09f, 0.10f, 0.06f, 0.22f, 0.045f, 0.26f, 0.05f, 0.28f, 0.0f, 0.27f };
        static const float FL[4][3] = { {0.90f,0.55f,0.30f}, {0.80f,0.40f,0.35f}, {0.95f,0.85f,0.55f}, {0.70f,0.55f,0.80f} };
        float glass[3] = {0.78f, 0.82f, 0.80f};
        bb3d_lathe(m, I, vase, 7, 14, C(glass), 0);
        for (i = 0; i < 9; i++) {
            float a = BB3D_DEG2RAD(40.0f * (float)i), r = 0.08f + 0.12f * hrand((unsigned)i + 9u); v3 top = V(r * cosf(a), r * sinf(a), 0.48f + 0.25f * hrand((unsigned)i * 3u));
            bb3d_capsule(m, I, V(0, 0, 0.25f), top, 0.004f, 0.004f, 4, C_GREEN);
            bb3d_sphere(m, I, top, 0.035f + 0.02f * hrand((unsigned)i * 11u), 4, 8, FL[i % 4]);
        }
        return 0;
    }
    if (!strcmp(id, "product_box")) { static const float c[3] = {0.85f, 0.35f, 0.25f}; bb3d_rbox(m, I, V(0, 0, 0.14f), V(0.2f, 0.12f, 0.28f), 0.006f, 1, C(c)); return 0; }
    if (!strcmp(id, "coffee_cup")) {
        static const float cup[] = { 0.0f, 0.0f, 0.032f, 0.0f, 0.036f, 0.01f, 0.045f, 0.095f, 0.046f, 0.10f, 0.0f, 0.098f };
        bb3d_lathe(m, I, cup, 6, 16, C(C_WHITE), 0);
        bb3d_torus(m, m4translate(V(0.05f, 0, 0.055f)), V(0, 0, 0), 0.022f, 0.006f, 12, 5, V(0, 1, 0), C(C_WHITE), 0);
        return 0;
    }
    if (!strcmp(id, "tree")) {
        static const float trunk[] = { 0.0f, 0.0f, 0.2f, 0.0f, 0.16f, 0.3f, 0.12f, 2.3f, 0.0f, 2.4f };
        static const float bark[3] = {0.45f, 0.33f, 0.24f};
        float g2[3]; shade(C(C_GREEN), 0.85f, g2);
        bb3d_lathe(m, I, trunk, 5, 10, bark, 0);
        bb3d_ellipsoid(m, I, V(0, 0, 3.0f), V(1.15f, 1.15f, 1.05f), 8, 14, C(C_GREEN));
        bb3d_ellipsoid(m, I, V(0.55f, 0.3f, 2.55f), V(0.8f, 0.8f, 0.7f), 7, 12, g2);
        bb3d_ellipsoid(m, I, V(-0.5f, -0.35f, 2.7f), V(0.7f, 0.7f, 0.65f), 7, 12, g2);
        bb3d_ellipsoid(m, I, V(-0.1f, 0.5f, 3.55f), V(0.6f, 0.6f, 0.55f), 7, 12, C(C_GREEN));
        return 0;
    }
    if (!strcmp(id, "bench")) {
        for (i = 0; i < 3; i++) bb3d_rbox(m, I, V(0, -0.15f + 0.15f * (float)i, 0.45f), V(1.6f, 0.12f, 0.045f), 0.015f, 2, C(C_WOOD));
        for (i = 0; i < 2; i++) bb3d_rbox(m, I, V(0, -0.24f, 0.62f + 0.14f * (float)i), V(1.6f, 0.04f, 0.11f), 0.015f, 2, C(C_WOOD));
        for (i = 0; i < 2; i++) { float x = i ? 0.7f : -0.7f;
            bb3d_rbox(m, I, V(x, 0, 0.21f), V(0.06f, 0.45f, 0.42f), 0.02f, 1, C_DARK);
            bb3d_capsule(m, I, V(x, -0.2f, 0.42f), V(x, -0.26f, 0.85f), 0.02f, 0.02f, 6, C_DARK); }
        return 0;
    }
    if (!strcmp(id, "building_block")) {
        static const float wall[3] = {0.74f, 0.66f, 0.56f};
        bb3d_rbox(m, I, V(0, 0, 3.5f), V(6.0f, 4.0f, 7.0f), 0.05f, 1, C(wall));
        for (i = 0; i < 6; i++) { float x = -2.0f + 2.0f * (float)(i % 3), z = 1.8f + 3.0f * (float)(i / 3);
            bb3d_rbox(m, I, V(x, 2.0f, z), V(1.1f, 0.06f, 1.5f), 0.01f, 1, C_WHITE);
            bb3d_quad(m, I, V(x - 0.48f, 2.035f, z - 0.68f), V(x + 0.48f, 2.035f, z - 0.68f), V(x + 0.48f, 2.035f, z + 0.68f), V(x - 0.48f, 2.035f, z + 0.68f), C_GLASS, 0); }
        return 0;
    }
    if (!strcmp(id, "wall_segment")) { static const float wall[3] = {0.85f, 0.83f, 0.78f}; bb3d_rbox(m, I, V(0, 0, 1.35f), V(2.0f, 0.15f, 2.7f), 0.015f, 1, C(wall)); return 0; }
    if (!strcmp(id, "wall_panel")) { static const float c[3] = {0.70f, 0.70f, 0.68f}; bb3d_rbox(m, I, V(0, 0, 0.5f), V(1.0f, 0.05f, 1.0f), 0.008f, 1, C(c)); return 0; }
    if (!strcmp(id, "box_generic")) { static const float c[3] = {0.75f, 0.74f, 0.70f}; bb3d_rbox(m, I, V(0, 0, 0.5f), V(1.0f, 1.0f, 1.0f), 0.03f, 2, C(c)); return 0; }
    if (!strcmp(id, "rug")) { static const float c[3] = {0.80f, 0.74f, 0.66f}; bb3d_rbox(m, I, V(0, 0, 0.006f), V(2.0f, 1.4f, 0.012f), 0.005f, 1, C(c)); return 0; }
    if (!strcmp(id, "street_lamp")) {
        static const float pole[] = { 0.0f, 0.0f, 0.12f, 0.0f, 0.12f, 0.08f, 0.07f, 0.25f, 0.05f, 3.8f, 0.0f, 3.82f };
        bb3d_lathe(m, I, pole, 6, 10, C_DARK, 0);
        bb3d_capsule(m, I, V(0, 0, 3.78f), V(0, 0.32f, 3.86f), 0.03f, 0.03f, 8, C_DARK);
        bb3d_rbox(m, I, V(0, 0.38f, 3.84f), V(0.22f, 0.34f, 0.1f), 0.03f, 2, C_DARK);
        bb3d_quad(m, I, V(-0.09f, 0.25f, 3.789f), V(0.09f, 0.25f, 3.789f), V(0.09f, 0.52f, 3.789f), V(-0.09f, 0.52f, 3.789f), C_EMIT, 1);
        return 0;
    }
    if (!strcmp(id, "window")) {
        /* frame 1.2 x 1.4, origin at the sill centre, glass seen from +Y (room side); glass is drawn unlit (daylight) */
        static const float sky[3] = {0.80f, 0.88f, 0.95f}; const float *fr = C(C_WHITE); float w = 1.2f, h = 1.4f, t = 0.06f;
        bb3d_rbox(m, I, V(0, 0, t * 0.5f), V(w, 0.10f, t), 0.01f, 1, fr);
        bb3d_rbox(m, I, V(0, 0, h - t * 0.5f), V(w, 0.10f, t), 0.01f, 1, fr);
        bb3d_rbox(m, I, V(-w * 0.5f + t * 0.5f, 0, h * 0.5f), V(t, 0.10f, h), 0.01f, 1, fr);
        bb3d_rbox(m, I, V(w * 0.5f - t * 0.5f, 0, h * 0.5f), V(t, 0.10f, h), 0.01f, 1, fr);
        bb3d_rbox(m, I, V(0, 0, h * 0.5f), V(0.04f, 0.08f, h - t), 0.008f, 1, fr);
        bb3d_rbox(m, I, V(0, 0.06f, 0.0f), V(w + 0.06f, 0.14f, 0.03f), 0.008f, 1, fr);                 /* sill */
        bb3d_quad(m, I, V(-w * 0.5f + t, -0.01f, t), V(w * 0.5f - t, -0.01f, t), V(w * 0.5f - t, -0.01f, h - t), V(-w * 0.5f + t, -0.01f, h - t), sky, 1);
        return 0;
    }
    if (!strcmp(id, "door")) {
        const float *c = C(C_WOOD); float fr[3]; shade(c, 0.9f, fr);
        bb3d_rbox(m, I, V(0, 0, 1.05f), V(0.9f, 0.04f, 2.1f), 0.01f, 1, c);
        bb3d_rbox(m, I, V(-0.475f, 0, 1.075f), V(0.05f, 0.08f, 2.15f), 0.008f, 1, fr);
        bb3d_rbox(m, I, V(0.475f, 0, 1.075f), V(0.05f, 0.08f, 2.15f), 0.008f, 1, fr);
        bb3d_rbox(m, I, V(0, 0, 2.125f), V(1.0f, 0.08f, 0.05f), 0.008f, 1, fr);
        bb3d_capsule(m, I, V(0.34f, 0.04f, 1.0f), V(0.24f, 0.05f, 1.0f), 0.009f, 0.009f, 6, C_METAL);
        return 0;
    }
    if (!strcmp(id, "picture_frame")) {
        static const float canvas[3] = {0.55f, 0.78f, 0.80f}; float fr[3] = {0.88f, 0.87f, 0.84f};
        bb3d_rbox(m, I, V(0, 0, 0.4f), V(0.6f, 0.03f, 0.8f), 0.006f, 1, fr);
        bb3d_quad(m, I, V(-0.26f, 0.016f, 0.06f), V(0.26f, 0.016f, 0.06f), V(0.26f, 0.016f, 0.74f), V(-0.26f, 0.016f, 0.74f), C(canvas), 0);
        return 0;
    }
    if (!strcmp(id, "ac_unit")) {
        float g[3]; shade(C(C_WHITE), 0.8f, g);
        bb3d_rbox(m, I, V(0, 0, 0.85f), V(0.5f, 0.3f, 1.7f), 0.02f, 2, C(C_WHITE));
        for (i = 0; i < 12; i++) bb3d_box(m, I, V(0, 0.151f, 0.25f + 0.06f * (float)i), V(0.42f, 0.004f, 0.018f), g);
        return 0;
    }
    if (!strcmp(id, "pendant_cone")) {
        /* origin at the bottom rim of the shade; cord rises 0.8 m to the ceiling rose */
        static const float shadec[3] = {0.72f, 0.56f, 0.36f};
        pendant(m, I, 0.8f, C(shadec), 1);
        return 0;
    }
    if (!strcmp(id, "pendant_linear")) {
        bb3d_rbox(m, I, V(0, 0, 0.02f), V(1.2f, 0.06f, 0.035f), 0.012f, 2, C(C_WHITE));
        bb3d_quad(m, I, V(-0.58f, -0.025f, 0.001f), V(0.58f, -0.025f, 0.001f), V(0.58f, 0.025f, 0.001f), V(-0.58f, 0.025f, 0.001f), C_EMIT, 1);
        bb3d_cyl(m, I, V(-0.5f, 0, 0.04f), 0.003f, 0.003f, 1.2f, 4, C_DARK);
        bb3d_cyl(m, I, V(0.5f, 0, 0.04f), 0.003f, 0.003f, 1.2f, 4, C_DARK);
        return 0;
    }
    if (!strcmp(id, "track_light")) {
        static const float can[] = { 0.0f, 0.0f, 0.035f, 0.0f, 0.04f, 0.14f, 0.0f, 0.14f };
        bb3d_rbox(m, I, V(0, 0, 0.22f), V(1.2f, 0.035f, 0.03f), 0.01f, 1, C(C_BLACK));
        for (i = 0; i < 3; i++) {
            float x = -0.4f + 0.4f * (float)i; m4 T = m4mul(m4translate(V(x, 0, 0.21f)), m4mul(m4rotz(30.0f * (float)(i - 1)), m4rotx(-125)));
            bb3d_capsule(m, I, V(x, 0, 0.21f), V(x, 0, 0.16f), 0.008f, 0.008f, 5, C(C_BLACK));
            bb3d_lathe(m, m4mul(T, m4translate(V(0, 0, 0.05f))), can, 4, 12, C(C_BLACK), 0);
        }
        return 0;
    }
    if (!strcmp(id, "clothing_rack")) {
        /* free-standing rail with garments; colour (if given) tints the garments, otherwise a neutral boutique palette */
        static const float PAL[6][3] = { {0.18f,0.18f,0.20f}, {0.56f,0.52f,0.40f}, {0.80f,0.76f,0.66f}, {0.62f,0.54f,0.44f}, {0.85f,0.84f,0.80f}, {0.42f,0.46f,0.34f} };
        bb3d_capsule(m, I, V(-0.72f, 0, 0.0f), V(-0.72f, 0, 1.62f), 0.013f, 0.013f, 8, C_METAL);
        bb3d_capsule(m, I, V(0.72f, 0, 0.0f), V(0.72f, 0, 1.62f), 0.013f, 0.013f, 8, C_METAL);
        bb3d_capsule(m, I, V(-0.75f, 0, 1.60f), V(0.75f, 0, 1.60f), 0.012f, 0.012f, 8, C_METAL);
        bb3d_rbox(m, I, V(-0.72f, 0, 0.01f), V(0.08f, 0.42f, 0.02f), 0.008f, 1, C_METAL);
        bb3d_rbox(m, I, V(0.72f, 0, 0.01f), V(0.08f, 0.42f, 0.02f), 0.008f, 1, C_METAL);
        for (i = 0; i < 11; i++) {
            float x = -0.62f + 1.24f * (float)i / 10.0f, len = 0.75f + 0.45f * hrand((unsigned)i * 13u + 1u); float col[3];
            int tr = hrand((unsigned)i * 17u + 5u) < 0.3f;
            if (color) shade(color, 0.8f + 0.4f * hrand((unsigned)i * 19u), col); else memcpy(col, PAL[i % 6], sizeof col);
            garment(m, I, V(x, 0, 1.62f), len, 0.42f, col, tr);
        }
        return 0;
    }
    if (!strcmp(id, "mirror_round")) {
        /* round mirror leaning/fixed on a wall, origin at the bottom; reflective face is a pale unlit disc */
        static const float glass[3] = {0.80f, 0.82f, 0.84f}, frame[3] = {0.90f, 0.86f, 0.78f};
        bb3d_torus(m, m4translate(V(0, 0, 0.70f)), V(0, 0, 0), 0.66f, 0.04f, 48, 8, V(0, 1, 0), C(frame), 0);
        {   float disc[] = { 0.0f, 0.0f, 0.64f, 0.0f };
            bb3d_lathe(m, m4mul(m4translate(V(0, -0.01f, 0.70f)), m4rotx(-90)), disc, 2, 48, glass, 1); }
        return 0;
    }
    if (!strcmp(id, "display_table")) {
        static const float stone[3] = {0.82f, 0.72f, 0.58f}; const float *c = C(stone); float leg[3]; shade(c, 0.92f, leg);
        bb3d_rbox(m, I, V(0, 0, 0.40f), V(1.2f, 0.6f, 0.10f), 0.025f, 2, c);
        bb3d_rbox(m, I, V(-0.38f, 0, 0.18f), V(0.2f, 0.3f, 0.36f), 0.02f, 2, leg);
        bb3d_rbox(m, I, V(0.38f, 0, 0.18f), V(0.2f, 0.3f, 0.36f), 0.02f, 2, leg);
        return 0;
    }
    if (!strcmp(id, "rock")) {
        /* deterministic lumpy ellipsoid */
        static const float stone[3] = {0.42f, 0.40f, 0.37f}; int r0 = m->nv, k;
        bb3d_ellipsoid(m, I, V(0, 0, 0.16f), V(0.22f, 0.17f, 0.17f), 6, 10, C(stone));
        for (k = r0; k < m->nv; k++) { v3 p = m->v[k]; float f = 0.86f + 0.28f * hrand((unsigned)(k - r0) * 31u + 7u); m->v[k] = V(p.x * f, p.y * f, p.z < 0.02f ? 0.0f : 0.16f + (p.z - 0.16f) * f); }
        return 0;
    }
    return -1;
}
