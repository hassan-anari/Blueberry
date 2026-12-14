/* BB-PRODUCT-I01: exact content context across Planning, Director Studio, Media and Subtitle Studio (owner: B-UI).
 *
 * NAVIGATION_ROUTING.md §1: cross-module links carry the canonical content ID. A module opened from a content item
 * carries that item as the route's "?cnt=<uuid>" (bb_router_navigate_ctx); this module resolves it, EXACTLY, through
 * the Content Domain in the current workspace / brand scope and states what it found. It never substitutes another
 * item (the newest, the first, the last opened) for the one the user chose. Nothing here writes. */
#ifndef BB_NAV_H
#define BB_NAV_H

#include "bb_shell_priv.h"

enum {
    BB_NAV_NONE = 0,        /* no content context on this route */
    BB_NAV_LIVE,            /* the exact item exists in this scope and is not deleted */
    BB_NAV_INVALID,         /* not a canonical UUID (never resolved by guessing) */
    BB_NAV_NO_SERVICE,      /* no content service / no open workspace */
    BB_NAV_NOT_FOUND,       /* not in this workspace (storage NOT_FOUND) */
    BB_NAV_OTHER_SCOPE,     /* belongs to another brand: unauthorized in the current scope (storage FORBIDDEN) */
    BB_NAV_DELETED,         /* the exact item is deleted (tombstone head) */
    BB_NAV_ERROR            /* the read failed: stated, not guessed */
};

typedef struct bb_nav_item {
    int state;
    char id[37];
    char title[512];
    char stage[40];
    long long rev;
} bb_nav_item;

/* the exact item of id in the current scope (cached per id + scope generation for 1 s; force re-reads) */
int bb_nav_resolve(const char *id, int force, bb_nav_item *out);
const char *bb_nav_state_key(int state);            /* i18n key of a non-LIVE state ("" for NONE / LIVE) */

/* the content item the current location is about: the carried ?cnt, else Director's content key (DIR-03 :id) */
const char *bb_nav_origin(const bb_location *loc);

/* navigation inside a module that keeps the route's content context (the same ?cnt) */
int bb_nav_go(bb_shell *sh, const char *route_id, const char *const *params, int nparams);
/* back to the exact content item (PLAN-04 work/content/<uuid>) */
int bb_nav_to_content(bb_shell *sh, const char *id);

/* the content context strip a module draws at the top of its page when its route carries a content item: the item's
 * title, or why it cannot be used (deleted / other brand / not in this workspace), with "Back to content" (or the
 * Content Board when the item cannot be opened). Returns the resolved state (BB_NAV_NONE when no context). */
int bb_nav_context_bar(bb_shell *sh, const char *id);

/* PLAN-04 module entries: whether the module's route is in this build (router state AVAILABLE) */
int bb_nav_module_available(bb_shell *sh, const char *route_id);

#endif
