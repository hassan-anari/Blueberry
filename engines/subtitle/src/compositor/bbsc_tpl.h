/* Internal template model shared by bbsc_template.c and bbsc_render.c.
 * Transferred from PR #8 tested source 9cceb5de spikes/subtitle_intelligence/src/tpl_internal.h (unchanged fields). */
#ifndef BBSI_TPL_INTERNAL_H
#define BBSI_TPL_INTERNAL_H
#include "bbsc_legacy.h"
#include "cJSON.h"

#define TPL_MAX_TRACKS 16
#define TPL_MAX_KEYS 8
#define TPL_MAX_PARAMS 16
#define TPL_MAX_LAYERS 4
#define TPL_MAX_FONTS 4

typedef struct { float r, g, b, a; } rgba_f;

typedef enum { TGT_PHRASE = 0, TGT_WORD, TGT_ACTIVE, TGT_HIGHLIGHT, TGT_BACKGROUND } anim_target;
typedef enum { TRG_IN = 0, TRG_OUT, TRG_ACTIVE, TRG_HIGHLIGHT, TRG_LOOP } anim_trigger;
typedef enum { PR_FADE = 0, PR_POP, PR_SCALE, PR_BOUNCE, PR_SLIDE, PR_ROTATE, PR_OPACITY, PR_COLOR, PR_STROKE, PR_SHADOW,
               PR_BG, PR_KARAOKE, PR_BLUR, PR_GLOW, PR_KEYFRAMES, PR_TRAIL, PR_COUNT } anim_prim;
typedef enum { EZ_LINEAR = 0, EZ_IN_QUAD, EZ_OUT_QUAD, EZ_INOUT_QUAD, EZ_OUT_CUBIC, EZ_INOUT_CUBIC, EZ_OUT_BACK, EZ_OUT_ELASTIC,
               EZ_OUT_BOUNCE, EZ_STEP, EZ_COUNT } easing;
typedef enum { KP_OPACITY = 0, KP_SCALE, KP_DX, KP_DY, KP_ROT, KP_COUNT } key_prop;

typedef struct { float t, v; easing ez; } keyf;
typedef struct anim_track {
    anim_target target; anim_trigger trigger; anim_prim prim; easing ez;
    float dur_ms, delay_ms, stagger_ms, release_ms;
    float from, to, amp;          /* primitive-specific scalar parameters */
    rgba_f c_from, c_to;          /* color transition */
    float dirx, diry;             /* slide direction (font-size units) */
    int persist;                  /* highlight: keep effect after word ends */
    key_prop kprop; keyf keys[TPL_MAX_KEYS]; int nkeys;
    int trail_n; float trail_step_ms;
} anim_track;

typedef struct word_style {
    rgba_f fill, fill2;   /* fill2 = gradient end (vertical) when gradient */
    int gradient;
    rgba_f stroke; float stroke_w;           /* em units */
    rgba_f shadow; float shadow_dx, shadow_dy, shadow_blur;
    rgba_f glow; float glow_r;
    float scale, opacity, dy;
    int set_mask;                            /* which fields were given (state overrides) */
} word_style;
enum { WS_FILL = 1, WS_STROKE = 2, WS_STROKEW = 4, WS_SHADOW = 8, WS_SCALE = 16, WS_OPACITY = 32, WS_GLOW = 64, WS_DY = 128, WS_FILL2 = 256 };

typedef enum { BG_NONE = 0, BG_BOX, BG_PILL, BG_WORD_PILL, BG_LINE_BOX } bg_kind;
typedef struct { bg_kind kind; rgba_f color; float pad_x, pad_y, radius; int follow_active; rgba_f active_color; } bg_spec;
typedef struct { float dx, dy; rgba_f color; } layer_spec;

typedef enum { LM_PHRASE = 0, LM_WORD, LM_STACK } layout_mode;
typedef enum { AL_CENTER = 0, AL_START, AL_END, AL_ALTERNATE } align_mode;

typedef struct tpl_param {
    char id[32], type[12], label_en[64], label_fa[128]; double min, max; char def[64], val[64];
    char choices[6][32]; int nchoices;
    char bind[4][64]; int nbind; char op[4][8];
} tpl_param;

struct bbsi_tpl {
    char id[96], version[24], name_en[128], name_fa[256], category[32], desc_en[512], desc_fa[512];
    char renderer_min[16], renderer_max[16];
    char requires[32][32]; int nreq;
    char base_dir[1024];
    char fonts[TPL_MAX_FONTS][128]; int nfonts;     /* file names; resolved in package dir then renderer font dirs */
    char *raw_json;      /* original package JSON (for hashing) */
    char *eff_json;      /* JSON after parameter application */
    char sha256[72];
    /* typography */
    float size;          /* em size as fraction of output height */
    float line_height, word_gap; int digits;  /* 0 keep 1 fa 2 latin */
    /* layout */
    layout_mode mode; align_mode align; float x, y, max_w; int max_lines, max_chars; float safe_t, safe_b, safe_l, safe_r;
    float size_by_emphasis, highlight_size; float lead_in_ms, hold_ms;
    /* styles */
    word_style base, st_upcoming, st_active, st_past, st_highlight, st_price, st_question;
    bg_spec bg, q_bg; layer_spec layers[TPL_MAX_LAYERS]; int nlayers;
    float question_y; int has_question_y;
    /* semantic rules */
    double hl_threshold, hl_ratio; int suppress_fillers; uint32_t force_classes; int price_style;
    /* animation */
    anim_track tr[TPL_MAX_TRACKS]; int ntr;
    /* effects */
    int behind_subject; int behind_highlight_only; float behind_size;
    /* params */
    tpl_param params[TPL_MAX_PARAMS]; int nparams;
    char preview_image[128], preview_video[128];
};

int tpl_rebuild(bbsi_tpl *t, bbsi_err *e);  /* re-derive struct from raw_json + param values */
float tpl_ease(easing ez, float p);
#endif
