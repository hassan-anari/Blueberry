/* Locale-aware semantic icon direction resolver (owner: B-UI, internal).
 *
 * One place decides which way a directional icon points. Callers name what the icon MEANS (collapse the sidebar,
 * go back, next page, breadcrumb separator), never "left" or "right"; the resolver answers with the physical glyph
 * for the current reading direction. Owner decision 2026-12-08:
 *   EN (LTR): sidebar on the left  -> collapse points left,  expand points right.
 *   FA (RTL): sidebar on the right -> collapse points right, expand points left.
 * Only semantic navigation icons mirror. Playback (play, skip, rewind), logos, charts, timeline/time axes and other
 * icons with a natural direction never do: they resolve to BB_ICON_DIR_FIXED and keep their drawn orientation.
 * Portable (no CUI): the glyph shapes are mapped to the icon font in the shell. */
#ifndef BB_ICON_DIR_H
#define BB_ICON_DIR_H

typedef enum bb_sem_icon {
    BB_SEM_SIDEBAR_COLLAPSE = 0,   /* points towards the edge the sidebar sits on */
    BB_SEM_SIDEBAR_EXPAND,         /* points away from that edge */
    BB_SEM_NAV_BACK,               /* history back */
    BB_SEM_NAV_FORWARD,            /* history forward */
    BB_SEM_PREVIOUS,               /* previous page / month / item */
    BB_SEM_NEXT,                   /* next page / month / item */
    BB_SEM_BREADCRUMB_SEP,         /* separator after a breadcrumb, points into the deeper level */
    BB_SEM_DISCLOSURE_CLOSED,      /* collapsed tree/row: points in the reading direction */
    BB_SEM_GO,                     /* "continue / open" call to action arrow */
    /* natural direction: never mirrored */
    BB_SEM_PLAY,
    BB_SEM_SKIP_FORWARD,
    BB_SEM_SKIP_BACK,
    BB_SEM_TIMELINE_FORWARD,       /* time axis: later is always to the right in the media timeline */
    BB_SEM_COUNT
} bb_sem_icon;

typedef enum bb_icon_shape { BB_SHAPE_CHEVRON = 0, BB_SHAPE_CHEVRONS, BB_SHAPE_ARROW, BB_SHAPE_PLAY, BB_SHAPE_SKIP_FORWARD,
                             BB_SHAPE_SKIP_BACK } bb_icon_shape;
typedef enum bb_icon_side { BB_ICON_LEFT = 0, BB_ICON_RIGHT = 1, BB_ICON_DIR_FIXED = 2 } bb_icon_side;

typedef struct bb_icon_resolved {
    bb_icon_shape shape;
    int side;            /* BB_ICON_LEFT / BB_ICON_RIGHT: where the glyph physically points; FIXED: natural glyph */
    int mirrored;        /* 1 when the RTL answer differs from the LTR answer */
    const char *glyph;   /* physical glyph name in the icon manifest, e.g. "chevrons-left", "arrow-right", "play" */
} bb_icon_resolved;

/* rtl: 1 for a right-to-left UI (FA). Unknown ids resolve to a fixed "play"-free placeholder ({0}). */
bb_icon_resolved bb_icon_resolve(bb_sem_icon sem, int rtl);
int bb_icon_sem_mirrors(bb_sem_icon sem);    /* 1 for semantic navigation icons, 0 for natural-direction icons */
const char *bb_icon_sem_name(bb_sem_icon sem);
#endif
