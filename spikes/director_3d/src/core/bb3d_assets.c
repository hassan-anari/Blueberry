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

static const float C_BLACK[3] = {0.08f, 0.08f, 0.09f}, C_DARK[3] = {0.18f, 0.18f, 0.2f}, C_METAL[3] = {0.55f, 0.56f, 0.58f};
static const float C_WOOD[3] = {0.55f, 0.38f, 0.22f}, C_WHITE[3] = {0.93f, 0.93f, 0.9f}, C_EMIT[3] = {1.0f, 0.97f, 0.88f};
static const float C_SKIN[3] = {0.78f, 0.70f, 0.62f}, C_GREEN[3] = {0.28f, 0.55f, 0.30f}, C_POT[3] = {0.68f, 0.40f, 0.28f};
static const float C_GLASS[3] = {0.20f, 0.30f, 0.40f};
#define V(x, y, z) v3make((x), (y), (z))
#define C(def) (color ? color : (def))

void bb3d_stand_build(bb3d_mesh *m, float h) {
    m4 I = m4identity(); int i;
    if (h < 0.1f) return;
    bb3d_cyl(m, I, V(0, 0, 0.12f), 0.015f, 0.015f, h - 0.12f, 6, C_BLACK);
    for (i = 0; i < 3; i++) {
        float a = BB3D_DEG2RAD(90.0f + 120.0f * (float)i);
        bb3d_cyl_between(m, I, V(0, 0, 0.35f), V(0.32f * cosf(a), 0.32f * sinf(a), 0.0f), 0.01f, 4, C_BLACK);
    }
}
static void tripod_legs(bb3d_mesh *m, float h) {
    m4 I = m4identity(); int i;
    for (i = 0; i < 3; i++) {
        float a = BB3D_DEG2RAD(90.0f + 120.0f * (float)i);
        bb3d_cyl_between(m, I, V(0, 0, h * 0.72f), V(0.33f * cosf(a), 0.33f * sinf(a), 0.0f), 0.012f, 4, C_DARK);
    }
    bb3d_cyl(m, I, V(0, 0, h * 0.70f), 0.016f, 0.016f, h * 0.30f, 6, C_DARK);
}
void bb3d_camera_body_build(bb3d_mesh *m, const char *body) {
    m4 I = m4identity();
    if (body && !strcmp(body, "phone_on_tripod")) {
        bb3d_box(m, I, V(0, 0, 0), V(0.075f, 0.009f, 0.16f), C_BLACK);          /* portrait phone, back faces +Y */
        bb3d_box(m, I, V(0.02f, 0.006f, 0.06f), V(0.02f, 0.004f, 0.02f), C_GLASS); /* lens bump */
        bb3d_box(m, I, V(0, -0.012f, -0.0f), V(0.09f, 0.01f, 0.03f), C_DARK);    /* clamp */
    } else {
        bb3d_box(m, I, V(0, 0, 0), V(0.13f, 0.07f, 0.09f), C_BLACK);
        bb3d_cyl_between(m, I, V(0, 0.03f, 0), V(0, 0.12f, 0), 0.035f, 10, C_DARK);
        bb3d_box(m, I, V(0, -0.04f, 0.02f), V(0.07f, 0.01f, 0.05f), C_GLASS);    /* rear screen */
    }
}
void bb3d_light_fixture_build(bb3d_mesh *m, const bb3d_light *l, int lit) {
    m4 I = m4identity(); const float *e = lit ? C_EMIT : C_WHITE;
    switch (l->type) {
    case BB3D_LIGHT_RING: {
        float R = l->size[0] > 0.05f ? l->size[0] * 0.5f : 0.23f;
        bb3d_torus(m, I, V(0, 0, 0), R, 0.025f, 20, 5, V(0, 1, 0), e, lit);
        bb3d_box(m, I, V(0, -0.02f, -R - 0.03f), V(0.05f, 0.04f, 0.08f), C_BLACK);
        break; }
    case BB3D_LIGHT_SOFTBOX: {
        float w = l->size[0] > 0.05f ? l->size[0] : 0.6f, h = l->size[1] > 0.05f ? l->size[1] : 0.9f;
        /* pyramid body from the speed ring (behind) to the diffuser face (front, +Y) */
        v3 b0 = V(-0.07f, -0.35f, -0.07f), b1 = V(0.07f, -0.35f, -0.07f), b2 = V(0.07f, -0.35f, 0.07f), b3 = V(-0.07f, -0.35f, 0.07f);
        v3 f0 = V(-w / 2, 0, -h / 2), f1 = V(w / 2, 0, -h / 2), f2 = V(w / 2, 0, h / 2), f3 = V(-w / 2, 0, h / 2);
        bb3d_quad(m, I, b0, b1, f1, f0, C_BLACK, 0); bb3d_quad(m, I, b1, b2, f2, f1, C_BLACK, 0);
        bb3d_quad(m, I, b2, b3, f3, f2, C_BLACK, 0); bb3d_quad(m, I, b3, b0, f0, f3, C_BLACK, 0);
        bb3d_quad(m, I, f0, f1, f2, f3, e, lit);
        break; }
    case BB3D_LIGHT_PANEL: {
        float w = l->size[0] > 0.05f ? l->size[0] : 0.3f, h = l->size[1] > 0.05f ? l->size[1] : 0.4f;
        bb3d_box(m, I, V(0, -0.025f, 0), V(w, 0.04f, h), C_DARK);
        bb3d_quad(m, I, V(-w * 0.45f, 0.001f, -h * 0.45f), V(w * 0.45f, 0.001f, -h * 0.45f), V(w * 0.45f, 0.001f, h * 0.45f), V(-w * 0.45f, 0.001f, h * 0.45f), e, lit);
        break; }
    case BB3D_LIGHT_SPOT:
        bb3d_cyl_between(m, I, V(0, -0.18f, 0), V(0, 0.02f, 0), 0.09f, 10, C_BLACK);
        bb3d_cyl_between(m, I, V(0, 0.02f, 0), V(0, 0.03f, 0), 0.08f, 10, e);
        break;
    case BB3D_LIGHT_POINT:
        bb3d_sphere(m, I, V(0, 0, 0), 0.07f, 4, 8, e);
        break;
    default: break;
    }
}
void bb3d_mannequin_build(bb3d_mesh *m, bb3d_pose pose, float height, float phase, const float *clothing) {
    m4 S = m4scale(v3make(height / 1.75f, height / 1.75f, height / 1.75f));
    const float *cloth = clothing ? clothing : C_GLASS;
    float hip_z = 0.92f, leg_a[2] = {0, 0}, knee[2] = {0, 0}, arm_f[2] = {5, 5}, arm_b[2] = {8, 8}, elbow[2] = {8, 8}, lean = 0;
    static const float LEGS[2] = {-0.10f, 0.10f}, SH[2] = {-0.20f, 0.20f};
    int i;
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
    /* legs */
    for (i = 0; i < 2; i++) {
        float a = BB3D_DEG2RAD(leg_a[i]), k = BB3D_DEG2RAD(leg_a[i] - knee[i]);
        v3 hip = V(LEGS[i], 0, hip_z), kn = v3add(hip, V(0, 0.45f * sinf(a), -0.45f * cosf(a)));
        v3 an = v3add(kn, V(0, 0.44f * sinf(k), -0.44f * cosf(k)));
        if (pose != BB3D_POSE_SITTING && pose != BB3D_POSE_WALKING) an.z = 0.06f;
        bb3d_cyl_between(m, S, hip, kn, 0.065f, 6, cloth);
        bb3d_cyl_between(m, S, kn, an, 0.05f, 6, cloth);
        bb3d_box(m, S, v3add(an, V(0, 0.06f, -0.03f)), V(0.09f, 0.24f, 0.07f), C_DARK);
    }
    /* pelvis, torso, neck, head (lean rotates upper body about the hip axis) */
    {
        m4 L = m4mul(S, m4mul(m4translate(V(0, 0, hip_z)), m4mul(m4rotx(lean), m4translate(V(0, 0, -hip_z)))));
        float top = hip_z + 0.53f;
        bb3d_box(m, S, V(0, 0, hip_z + 0.02f), V(0.34f, 0.20f, 0.16f), cloth);
        bb3d_box(m, L, V(0, 0, hip_z + 0.30f), V(0.40f, 0.22f, 0.42f), cloth);
        bb3d_cyl(m, L, V(0, 0, top - 0.02f), 0.05f, 0.05f, 0.08f, 6, C_SKIN);
        bb3d_sphere(m, L, V(0, 0, top + 0.17f), 0.11f, 5, 8, C_SKIN);
        bb3d_box(m, L, V(0, 0.105f, top + 0.17f), V(0.03f, 0.04f, 0.04f), C_SKIN);   /* nose: shows facing (+Y) */
        for (i = 0; i < 2; i++) {
            float f = BB3D_DEG2RAD(arm_f[i]), b = BB3D_DEG2RAD(arm_b[i]) * (i ? 1.0f : -1.0f), fe = BB3D_DEG2RAD(arm_f[i] + elbow[i]);
            v3 sh = V(SH[i], 0, top - 0.06f);
            v3 el = v3add(sh, v3scale(v3norm(V(sinf(b), sinf(f) * cosf(b), -cosf(f) * cosf(b))), 0.30f));
            v3 wr = v3add(el, v3scale(v3norm(V(sinf(b) * 0.5f, sinf(fe), -cosf(fe))), 0.27f));
            bb3d_cyl_between(m, L, sh, el, 0.045f, 6, cloth);
            bb3d_cyl_between(m, L, el, wr, 0.038f, 6, C_SKIN);
            bb3d_sphere(m, L, wr, 0.045f, 3, 6, C_SKIN);
        }
    }
}

int bb3d_asset_build(const char *id, bb3d_mesh *m, const float *color) {
    m4 I = m4identity(); int i;
    if (!strcmp(id, "mannequin")) { bb3d_mannequin_build(m, BB3D_POSE_STANDING, 1.75f, 0, color); return 0; }
    if (!strcmp(id, "smartphone")) { bb3d_box(m, I, V(0, 0, 0.08f), V(0.075f, 0.009f, 0.16f), C(C_BLACK)); return 0; }
    if (!strcmp(id, "camera")) { m4 T = m4translate(V(0, 0, 0.045f)); bb3d_mesh t; bb3d_mesh_init(&t); bb3d_camera_body_build(&t, "camera"); bb3d_mesh_append(m, &t, T); bb3d_mesh_free(&t); return 0; }
    if (!strcmp(id, "laptop")) {
        bb3d_box(m, I, V(0, 0, 0.01f), V(0.32f, 0.22f, 0.02f), C(C_METAL));
        bb3d_quad(m, I, V(-0.16f, 0.11f, 0.02f), V(0.16f, 0.11f, 0.02f), V(0.16f, 0.16f, 0.22f), V(-0.16f, 0.16f, 0.22f), C_GLASS, 0);
        return 0;
    }
    if (!strcmp(id, "tripod")) { tripod_legs(m, 1.4f); return 0; }
    if (!strcmp(id, "phone_on_tripod") || !strcmp(id, "camera_on_tripod")) {
        float h = 1.45f; bb3d_mesh t; bb3d_mesh_init(&t);
        tripod_legs(m, h); bb3d_camera_body_build(&t, id); bb3d_mesh_append(m, &t, m4translate(V(0, 0, h + 0.08f))); bb3d_mesh_free(&t);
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
        bb3d_cyl(m, I, V(0, 0, 0), 0.07f, 0.07f, 0.015f, 10, C_BLACK);
        bb3d_cyl_between(m, I, V(0, 0, 0.015f), V(0, 0.05f, 0.22f), 0.008f, 5, C_BLACK);
        bb3d_cyl_between(m, I, V(0, 0.03f, 0.21f), V(0, 0.09f, 0.33f), 0.03f, 8, C(C_DARK));
        return 0;
    }
    if (!strcmp(id, "boom_mic")) {
        bb3d_stand_build(m, 1.9f);
        bb3d_cyl_between(m, I, V(0, -0.3f, 1.9f), V(0, 0.9f, 2.0f), 0.012f, 5, C_METAL);
        bb3d_cyl_between(m, I, V(0, 0.85f, 1.97f), V(0, 0.95f, 1.80f), 0.025f, 8, C(C_DARK));
        return 0;
    }
    if (!strcmp(id, "table") || !strcmp(id, "counter")) {
        int ctr = !strcmp(id, "counter"); float w = ctr ? 1.6f : 1.2f, d = ctr ? 0.6f : 0.7f, h = ctr ? 1.0f : 0.75f;
        bb3d_box(m, I, V(0, 0, h - 0.025f), V(w, d, 0.05f), C(C_WOOD));
        if (ctr) bb3d_box(m, I, V(0, 0.02f, (h - 0.05f) / 2), V(w - 0.06f, d - 0.08f, h - 0.05f), C_WHITE);
        else for (i = 0; i < 4; i++) bb3d_box(m, I, V((i & 1 ? 1 : -1) * (w / 2 - 0.05f), (i & 2 ? 1 : -1) * (d / 2 - 0.05f), (h - 0.05f) / 2), V(0.05f, 0.05f, h - 0.05f), C_DARK);
        return 0;
    }
    if (!strcmp(id, "chair") || !strcmp(id, "stool")) {
        int st = !strcmp(id, "stool"); float sh = st ? 0.72f : 0.45f;
        bb3d_box(m, I, V(0, 0, sh), V(st ? 0.38f : 0.45f, st ? 0.38f : 0.45f, 0.04f), C(C_WOOD));
        for (i = 0; i < 4; i++) bb3d_box(m, I, V((i & 1 ? 1 : -1) * 0.17f, (i & 2 ? 1 : -1) * 0.17f, sh / 2), V(0.035f, 0.035f, sh), C_DARK);
        if (!st) bb3d_box(m, I, V(0, -0.2f, sh + 0.24f), V(0.45f, 0.04f, 0.45f), C(C_WOOD)); /* backrest behind the sitter (sitter faces +Y) */
        return 0;
    }
    if (!strcmp(id, "shelf")) {
        for (i = 0; i < 5; i++) bb3d_box(m, I, V(0, 0, 0.02f + 0.43f * (float)i), V(1.2f, 0.35f, 0.03f), C(C_WOOD));
        bb3d_box(m, I, V(-0.6f, 0, 0.9f), V(0.03f, 0.35f, 1.8f), C(C_WOOD));
        bb3d_box(m, I, V(0.6f, 0, 0.9f), V(0.03f, 0.35f, 1.8f), C(C_WOOD));
        return 0;
    }
    if (!strcmp(id, "backdrop")) {
        static const float paper[3] = {0.80f, 0.82f, 0.86f};
        const float *pc = C(paper);
        { bb3d_mesh t; bb3d_mesh_init(&t); bb3d_stand_build(&t, 2.4f);
          bb3d_mesh_append(m, &t, m4translate(V(-1.35f, 0, 0))); bb3d_mesh_clear(&t); bb3d_stand_build(&t, 2.4f);
          bb3d_mesh_append(m, &t, m4translate(V(1.35f, 0, 0))); bb3d_mesh_free(&t); }
        bb3d_cyl_between(m, I, V(-1.4f, 0, 2.38f), V(1.4f, 0, 2.38f), 0.04f, 8, pc);
        /* sweep: vertical sheet then a curve onto the floor toward +Y */
        bb3d_quad(m, I, V(-1.3f, 0.03f, 0.35f), V(1.3f, 0.03f, 0.35f), V(1.3f, 0.03f, 2.36f), V(-1.3f, 0.03f, 2.36f), pc, 0);
        for (i = 0; i < 4; i++) {
            float a0 = BB3D_PI * 0.5f * (float)i / 4, a1 = BB3D_PI * 0.5f * (float)(i + 1) / 4, r = 0.35f;
            float y0 = 0.03f + r * (1 - cosf(a0)), z0 = r * (1 - sinf(a0)), y1 = 0.03f + r * (1 - cosf(a1)), z1 = r * (1 - sinf(a1));
            bb3d_quad(m, I, V(-1.3f, y0, z0 + 0.002f), V(1.3f, y0, z0 + 0.002f), V(1.3f, y1, z1 + 0.002f), V(-1.3f, y1, z1 + 0.002f), pc, 0);
        }
        bb3d_quad(m, I, V(-1.3f, 0.38f, 0.002f), V(1.3f, 0.38f, 0.002f), V(1.3f, 0.95f, 0.002f), V(-1.3f, 0.95f, 0.002f), pc, 0);
        return 0;
    }
    if (!strcmp(id, "plant")) {
        bb3d_cyl(m, I, V(0, 0, 0), 0.14f, 0.18f, 0.32f, 8, C_POT);
        bb3d_sphere(m, I, V(0, 0, 0.72f), 0.32f, 4, 7, C(C_GREEN));
        return 0;
    }
    if (!strcmp(id, "product_box")) { static const float c[3] = {0.85f, 0.35f, 0.25f}; bb3d_box(m, I, V(0, 0, 0.14f), V(0.2f, 0.12f, 0.28f), C(c)); return 0; }
    if (!strcmp(id, "coffee_cup")) { bb3d_cyl(m, I, V(0, 0, 0), 0.035f, 0.045f, 0.10f, 10, C(C_WHITE)); return 0; }
    if (!strcmp(id, "tree")) {
        static const float trunk[3] = {0.40f, 0.28f, 0.18f};
        bb3d_cyl(m, I, V(0, 0, 0), 0.16f, 0.12f, 2.2f, 7, trunk);
        bb3d_sphere(m, I, V(0, 0, 3.0f), 1.2f, 4, 7, C(C_GREEN));
        bb3d_sphere(m, I, V(0.5f, 0.3f, 2.5f), 0.8f, 3, 6, C(C_GREEN));
        return 0;
    }
    if (!strcmp(id, "bench")) {
        bb3d_box(m, I, V(0, 0, 0.45f), V(1.6f, 0.45f, 0.05f), C(C_WOOD));
        bb3d_box(m, I, V(0, -0.22f, 0.70f), V(1.6f, 0.04f, 0.30f), C(C_WOOD));
        for (i = 0; i < 2; i++) bb3d_box(m, I, V(i ? 0.7f : -0.7f, 0, 0.22f), V(0.06f, 0.45f, 0.45f), C_DARK);
        return 0;
    }
    if (!strcmp(id, "building_block")) {
        static const float wall[3] = {0.74f, 0.66f, 0.56f};
        bb3d_box(m, I, V(0, 0, 3.5f), V(6.0f, 4.0f, 7.0f), C(wall));
        for (i = 0; i < 6; i++) { float x = -2.0f + 2.0f * (float)(i % 3), z = 1.8f + 3.0f * (float)(i / 3);
            bb3d_quad(m, I, V(x - 0.5f, 2.005f, z - 0.7f), V(x + 0.5f, 2.005f, z - 0.7f), V(x + 0.5f, 2.005f, z + 0.7f), V(x - 0.5f, 2.005f, z + 0.7f), C_GLASS, 0); }
        return 0;
    }
    if (!strcmp(id, "wall_segment")) { static const float wall[3] = {0.85f, 0.83f, 0.78f}; bb3d_box(m, I, V(0, 0, 1.35f), V(2.0f, 0.15f, 2.7f), C(wall)); return 0; }
    if (!strcmp(id, "street_lamp")) {
        bb3d_cyl(m, I, V(0, 0, 0), 0.07f, 0.05f, 3.8f, 6, C_DARK);
        bb3d_box(m, I, V(0, 0.15f, 3.85f), V(0.25f, 0.45f, 0.12f), C_DARK);
        return 0;
    }
    return -1;
}
