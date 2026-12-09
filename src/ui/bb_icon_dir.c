/* Locale-aware semantic icon direction resolver (owner: B-UI). See bb_icon_dir.h. */
#include "bb_icon_dir.h"
#include <stddef.h>

typedef struct sem_def {
    const char *name;
    bb_icon_shape shape;
    int ltr_side;      /* physical side in LTR, or BB_ICON_DIR_FIXED */
} sem_def;

/* LTR answers; RTL is the mirror for every entry that is not FIXED */
static const sem_def defs[BB_SEM_COUNT] = {
    { "sidebar-collapse", BB_SHAPE_CHEVRONS, BB_ICON_LEFT },
    { "sidebar-expand", BB_SHAPE_CHEVRONS, BB_ICON_RIGHT },
    { "nav-back", BB_SHAPE_ARROW, BB_ICON_LEFT },
    { "nav-forward", BB_SHAPE_ARROW, BB_ICON_RIGHT },
    { "previous", BB_SHAPE_CHEVRON, BB_ICON_LEFT },
    { "next", BB_SHAPE_CHEVRON, BB_ICON_RIGHT },
    { "breadcrumb-separator", BB_SHAPE_CHEVRON, BB_ICON_RIGHT },
    { "disclosure-closed", BB_SHAPE_CHEVRON, BB_ICON_RIGHT },
    { "go", BB_SHAPE_ARROW, BB_ICON_RIGHT },
    { "play", BB_SHAPE_PLAY, BB_ICON_DIR_FIXED },
    { "skip-forward", BB_SHAPE_SKIP_FORWARD, BB_ICON_DIR_FIXED },
    { "skip-back", BB_SHAPE_SKIP_BACK, BB_ICON_DIR_FIXED },
    { "timeline-forward", BB_SHAPE_ARROW, BB_ICON_DIR_FIXED },
};

static const char *glyph(bb_icon_shape shape, int side) {
    switch (shape) {
    case BB_SHAPE_CHEVRON: return side == BB_ICON_LEFT ? "chevron-left" : "chevron-right";
    case BB_SHAPE_CHEVRONS: return side == BB_ICON_LEFT ? "chevrons-left" : "chevrons-right";
    case BB_SHAPE_ARROW: return side == BB_ICON_LEFT ? "arrow-left" : "arrow-right";
    case BB_SHAPE_PLAY: return "play";
    case BB_SHAPE_SKIP_FORWARD: return "skip-forward";
    case BB_SHAPE_SKIP_BACK: return "skip-back";
    }
    return "chevron-right";
}

bb_icon_resolved bb_icon_resolve(bb_sem_icon sem, int rtl) {
    bb_icon_resolved r;
    const sem_def *d;
    r.shape = BB_SHAPE_CHEVRON;
    r.side = BB_ICON_DIR_FIXED;
    r.mirrored = 0;
    r.glyph = NULL;
    if ((int)sem < 0 || sem >= BB_SEM_COUNT) return r;
    d = &defs[sem];
    r.shape = d->shape;
    if (d->ltr_side == BB_ICON_DIR_FIXED) {
        r.side = BB_ICON_DIR_FIXED;
        /* a fixed axis arrow keeps pointing right (later) in every locale */
        r.glyph = d->shape == BB_SHAPE_ARROW ? "arrow-right" : glyph(d->shape, BB_ICON_RIGHT);
        return r;
    }
    r.side = rtl ? 1 - d->ltr_side : d->ltr_side;
    r.mirrored = rtl != 0;
    r.glyph = glyph(d->shape, r.side);
    return r;
}

int bb_icon_sem_mirrors(bb_sem_icon sem) {
    return (int)sem >= 0 && sem < BB_SEM_COUNT && defs[sem].ltr_side != BB_ICON_DIR_FIXED;
}

const char *bb_icon_sem_name(bb_sem_icon sem) {
    return (int)sem >= 0 && sem < BB_SEM_COUNT ? defs[sem].name : "";
}
