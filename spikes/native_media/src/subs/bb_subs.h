/* Subtitle model + SRT/ASS writers (Phase 01A feasibility, SUB-* features).
 *
 * The model is renderer-independent: words carry integer-microsecond times,
 * cues group words, a style carries typography/animation. The ASS writer turns
 * a (model, style) pair into an .ass document that the libass-based compositor
 * (bb_media graph_spec: ass filter) renders identically for preview and export.
 * Subtitle typography is independent of the application UI fonts (bb_design).
 */
#ifndef BB_SUBS_H
#define BB_SUBS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define BB_SUB_MAX_WORDS 4096
#define BB_SUB_MAX_CUES 1024

typedef struct bb_word {
    char text[96];          /* UTF-8, may contain ZWNJ */
    int64_t start_us, end_us;
    float confidence;       /* 0..1, <0 unknown */
    bool emphasis;
} bb_word;

typedef struct bb_cue {
    int first_word, word_count;
    int64_t start_us, end_us;
} bb_cue;

typedef enum bb_anim {
    BB_ANIM_STATIC = 0,     /* whole cue, no motion */
    BB_ANIM_HIGHLIGHT,      /* active word recoloured + 110% scale (dynamic word highlighting) */
    BB_ANIM_POP,            /* words appear one by one with a scale/alpha pop */
    BB_ANIM_RISE,           /* cue rises 40 px and fades in, active word underlined by colour */
    BB_ANIM_COUNT
} bb_anim;

typedef struct bb_sub_style {
    char name[32];
    char font[64];          /* family name inside the subtitle fonts directory */
    float size;             /* px at canvas height */
    uint32_t primary, highlight, outline_color, shadow_color, box_color;   /* 0xAARRGGBB, AA=0 opaque */
    float outline, shadow;  /* px */
    bool box;               /* opaque box behind text (BorderStyle 3) */
    bool bold;
    int alignment;          /* numpad 1..9 (2 = bottom centre) */
    int margin_v, margin_h; /* px: the safe area */
    bb_anim anim;
} bb_sub_style;

typedef struct bb_subs {
    bb_word words[BB_SUB_MAX_WORDS];
    int word_count;
    bb_cue cues[BB_SUB_MAX_CUES];
    int cue_count;
    int canvas_w, canvas_h;
} bb_subs;

/* Groups words into cues of at most `max_words` words / `max_ms` duration;
 * a pause longer than `gap_ms` always breaks. Keeps word timings unchanged. */
void bb_subs_reflow(bb_subs *s, int max_words, int max_ms, int gap_ms);
/* Validates monotonic, non-overlapping word times; returns number of fixes applied. */
int bb_subs_sanitize(bb_subs *s);
/* Text of a cue (words joined by spaces) into buf. */
int bb_subs_cue_text(const bb_subs *s, int cue, char *buf, size_t cap);

int bb_subs_write_srt(const bb_subs *s, const char *path);
int bb_subs_write_ass(const bb_subs *s, const bb_sub_style *st, const char *path);
/* Built-in original presets (not derived from any competitor template). */
void bb_sub_preset(bb_anim anim, bb_sub_style *st, int canvas_w, int canvas_h);
const char *bb_anim_name(bb_anim a);

/* Loads whisper-style JSON words or a simple TSV "start_ms\tend_ms\tword". */
int bb_subs_load_tsv(bb_subs *s, const char *path);
int bb_subs_save_tsv(const bb_subs *s, const char *path);
/* Parses SRT into cues with evenly distributed word times (for round-trip tests). */
int bb_subs_load_srt(bb_subs *s, const char *path);

#endif
