/* Brand Profile & Strategy model (PH03-W05-I01; owner: B-UI, internal). BRAND-01 and the AUTH-04 manual onboarding read
 * and write the ONE admitted brand representation of the open brand scope through the admitted native storage contract
 * (bbf_storage_sync.h 1.4.0/1.5.0): the `brand` entity (domain.v1 BrandData, read only: brand rename is not admitted,
 * OD-7) and the singleton `brand_profile` entity (domain.v1 BrandProfileData, id == brand_id) with exact-base revisions
 * (rev + sha256). No second schema, no cache that outlives a scope change, no fabricated value.
 *
 * The member shapes written inside the admitted OPEN sections (goals[], audience[], voice, visual_kit, products[],
 * constraints, extensions.identity) are this workstream's finite proposal
 * (docs/development/phase03/workstreams/W05-I01-brand-profile/ADMISSION_PROPOSAL.md); pillars[] use the admitted closed
 * shape {id, name, weight 0..100} unchanged. Every write starts from the head document the edit began from and replaces
 * ONLY the sections the user edited: every other member (equipment[], unknown sections, unknown keys inside an edited
 * object or inside an item with the same id) is kept byte-for-byte in canonical form. Main (UI) thread only. */
#ifndef BB_BRAND_H
#define BB_BRAND_H
#include "bbf/bbf_core.h"
#include "bb_content.h"
#include <stddef.h>

/* limits (code points; JSON Schema maxLength = code points) */
#define BB_BR_NAME_CP 200            /* common.v1 Name */
#define BB_BR_TEXT_CP 2000           /* common.v1 ShortText (summary is LongText; this editor accepts <= 2000) */
#define BB_BR_TRAIT_CP 40
#define BB_BR_NAME_BUF (BB_BR_NAME_CP * 4 + 8)
#define BB_BR_TEXT_BUF (BB_BR_TEXT_CP * 4 + 8)
#define BB_BR_NUM_BUF 24
#define BB_BR_GOALS_MAX 20           /* domain.v1 goals maxItems */
#define BB_BR_PERSONAS_MAX 20        /* domain.v1 audience maxItems */
#define BB_BR_PILLARS_MAX 24         /* domain.v1 pillars maxItems */
#define BB_BR_PRODUCTS_MAX 100       /* domain.v1 products maxItems */
#define BB_BR_TRAITS_MAX 12
#define BB_BR_COLORS_MAX 8
#define BB_BR_INT_MAX 999999999999999LL      /* open integer members (budget, hours, days): 15 digits, exact in a double */
#define BB_BR_REV_MAX 9007199254740991LL     /* envelope rev: 2^53 - 1 */

/* sections in BRAND-01 tab order (Overview is the page's first tab, not a section) */
enum { BB_BR_PROFILE = 0, BB_BR_AUDIENCE, BB_BR_GOALS, BB_BR_VOICE, BB_BR_VISUAL, BB_BR_PILLARS, BB_BR_OFFERS,
       BB_BR_CONSTRAINTS, BB_BR_SECTIONS };
const char *bb_br_section_key(int section);   /* "profile", "audience", ... (i18n: brand.tab.<key>) */
#define BB_BR_ALL_SECTIONS ((1u << BB_BR_SECTIONS) - 1u)

/* validation outcome of one field (BB_TEXT_* from bb_content.h, or one of these) */
enum { BB_BR_BAD_NUMBER = 10, BB_BR_BAD_DATE, BB_BR_BAD_COLOR, BB_BR_BAD_CHOICE, BB_BR_TOO_MANY, BB_BR_REQUIRED, BB_BR_BAD_IDENTITY };
/* why a stored section is unfit for this editor (shown read-only with the matching explanation; never rewritten) */
enum { BB_BR_UNFIT_NONE = 0, BB_BR_UNFIT_VALUE, BB_BR_UNFIT_NUMBER, BB_BR_UNFIT_IDENTITY };

/* PRV-R05: date members (due, valid_until) always hold the canonical Gregorian ISO "YYYY-MM-DD" or "". The editor-only
 * members *_text (what the user types, in the preferred calendar, bb_date_input.h) and *_bad (BB_DIN_* of the last
 * refused text, 0 when the text is the canonical value) are never parsed from nor written to the document. */
#define BB_BR_DATE_TEXT 48
typedef struct bb_br_goal {
    char id[37], title[BB_BR_NAME_BUF], kpi[BB_BR_NAME_BUF], target[BB_BR_NAME_BUF], due[16];
    char due_text[BB_BR_DATE_TEXT];
    int due_bad;
} bb_br_goal;
typedef struct bb_br_persona {
    char id[37], name[BB_BR_NAME_BUF], description[BB_BR_TEXT_BUF], channel[BB_BR_NAME_BUF], objection[BB_BR_TEXT_BUF];
} bb_br_persona;
typedef struct bb_br_pillar { char id[37], name[BB_BR_NAME_BUF], weight[BB_BR_NUM_BUF]; } bb_br_pillar;
typedef struct bb_br_product {
    char id[37], kind[16], name[BB_BR_NAME_BUF], description[BB_BR_TEXT_BUF], price[BB_BR_NAME_BUF], cta[BB_BR_NAME_BUF], valid_until[16];
    char valid_text[BB_BR_DATE_TEXT];
    int valid_bad;
} bb_br_product;

typedef struct bb_brand_profile {
    int present;                     /* a live brand_profile exists (else the first save creates it) */
    long long rev;
    char sha256[65];
    int pending_ops;                 /* local.pending_ops of the head */
    int unfit[BB_BR_SECTIONS];       /* a stored member does not fit this editor: shown, never rewritten */
    int unfit_why[BB_BR_SECTIONS];   /* BB_BR_UNFIT_*: a list item without a valid, unique id (QA-F2) wins over a number
                                      * outside this editor's range (QA-F1), which wins over any other unfit value */
    /* profile */
    char summary[BB_BR_TEXT_BUF], tagline[BB_BR_NAME_BUF], industry[BB_BR_NAME_BUF], website[BB_BR_NAME_BUF];
    /* goals (rank = order) / audience */
    bb_br_goal goals[BB_BR_GOALS_MAX];
    int ngoals;
    bb_br_persona personas[BB_BR_PERSONAS_MAX];
    int npersonas;
    /* voice */
    char tone[BB_BR_NAME_BUF], traits[BB_BR_NAME_BUF] /* comma separated in the editor; an array in the document */,
         sample[BB_BR_TEXT_BUF], prohibited[BB_BR_TEXT_BUF];
    /* visual kit */
    char colors[BB_BR_NAME_BUF] /* "#RRGGBB, #RRGGBB" in the editor */, font[BB_BR_NAME_BUF], subtitle_preset[BB_BR_NAME_BUF],
         logo_note[BB_BR_NAME_BUF];
    /* pillars (admitted closed shape) */
    bb_br_pillar pillars[BB_BR_PILLARS_MAX];
    int npillars;
    /* products, services and offers */
    bb_br_product products[BB_BR_PRODUCTS_MAX];
    int nproducts;
    /* constraints */
    char filming_hours_max[BB_BR_NUM_BUF], travel_days_max[BB_BR_NUM_BUF], blocked_dates[BB_BR_TEXT_BUF],
         budget_amount[BB_BR_NUM_BUF], budget_currency[8], budget_period[12], notes[BB_BR_TEXT_BUF];
    char *data_json;                 /* owned copy of the head's data (preserved members), bbf_free */
} bb_brand_profile;

typedef struct bb_br_issue {
    int section;                     /* BB_BR_* or -1 */
    int item;                        /* index in the section's list, -1 for an object member */
    char field[32];                  /* member key */
    int why;                         /* BB_TEXT_* / BB_BR_* */
    long cps;                        /* code points of the refused text */
} bb_br_issue;

/* parse an envelope (bbf_entity_get_json of brand_profile) into p (zeroed first); 0 ok, < 0 not an envelope */
int bb_brand_parse(const char *envelope_json, bb_brand_profile *p);
void bb_brand_free(bb_brand_profile *p);
void bb_brand_copy(bb_brand_profile *dst, const bb_brand_profile *src);   /* deep copy (data_json duplicated) */
/* validate the sections in mask; 0 ok, else fills *issue (first problem) and returns its why */
int bb_brand_validate(const bb_brand_profile *p, unsigned mask, bb_br_issue *issue);
/* new data document: base (may be NULL = new profile) with ONLY the sections in mask rebuilt from p (validated first);
 * every other member kept. A masked section whose stored members are unfit for this editor (any BB_BR_UNFIT_* reason)
 * is refused, never rebuilt (QA-O4). owned, NULL on refusal (err BBF_E_ARG, *issue set) or failure */
char *bb_brand_build(const char *base_data_json, const bb_brand_profile *p, unsigned mask, bb_br_issue *issue, bbf_error *err);

/* pillars: the stated allocation (sum of weights; empty = 0) and whether it needs the "not 100 %" warning */
int bb_brand_pillar_total(const bb_brand_profile *p);
int bb_brand_allocation_warning(const bb_brand_profile *p);   /* 1: pillars exist and the total is not 100 */
int bb_brand_pillar_weight(const bb_br_pillar *q);             /* the weight 0..100; empty or invalid text = 0 */
const char *bb_brand_unfit_key(int unfit_why);                 /* i18n key of the read-only explanation */
/* QA-F1 checked conversions: 1 when v is finite, integral and in [lo, hi] (|lo|, |hi| <= 2^53), checked before the cast */
int bb_br_json_int(double v, long long lo, long long hi, long long *out);
/* 1 when s is 1..15 ASCII digits with value <= hi */
int bb_br_text_int(const char *s, long long hi, long long *out);
/* products: 1 when valid_until is a past date relative to today_ymd ("YYYY-MM-DD") */
int bb_brand_price_expired(const bb_br_product *pr, const char *today_ymd);
int bb_br_date_valid(const char *ymd);                         /* canonical ISO 1900..2999 (bb_date_iso_valid); "" is not valid here */
/* PRV-R05 editor date text: the *_text members of every goal / offer of p shown in `calendar` (BB_DIN_*) with UI digits */
void bb_brand_dates_to_text(bb_brand_profile *p, int calendar, int locale, int digits_pref);
/* PRV-R05: parse every goal / offer *_text in `calendar` into the canonical member; a refused text keeps the last
 * canonical value untouched and records *_bad (validation then refuses the section with BB_BR_BAD_DATE). Returns the
 * number of refused texts. A text that is empty clears the date. */
int bb_brand_dates_from_text(bb_brand_profile *p, int calendar);
/* PRV-R05: 1 when the draft's section differs from the head it started from (what a save would change), counting a
 * refused date text as a change; drives the Save / Discard / Stay decision. */
int bb_brand_section_dirty(const bb_brand_profile *head, const bb_brand_profile *draft, int section);
int bb_br_new_id(char out[37]);                                /* 0 ok */
/* goal reorder: move item i by delta (-1 up, +1 down); 1 moved */
int bb_brand_goal_move(bb_brand_profile *p, int i, int delta);

/* the brand of the open scope (BrandData) */
typedef struct bb_brand_info { int ok; char name[BB_BR_NAME_BUF], locale[8]; int archived; long long rev; } bb_brand_info;

/* storage calls on the open scope (bb_content_svc); every function returns the storage status unchanged */
int bb_brand_info_load(const bb_content_service *s, bb_brand_info *out, bbf_error *err);
/* profile head: BBF_OK with p->present = 0 when none exists yet */
int bb_brand_load(const bb_content_service *s, bb_brand_profile *p, bbf_error *err);
/* exact-base write: create when base_rev == 0 (id = brand_id), else update(base_rev, base_sha256) */
int bb_brand_save(const bb_content_service *s, long long base_rev, const char *base_sha256, const char *data_json,
                  long long *new_rev, char new_sha[65], char out_op_id[37], bbf_error *err);
char *bb_brand_history_json(const bb_content_service *s, bbf_error *err);
/* live content items of the scope per pillar id (the "plan" share of BRAND-01): counts[i] for p->pillars[i]; total =
 * every live content item; 0 ok */
int bb_brand_pillar_usage(const bb_content_service *s, const bb_brand_profile *p, int counts[BB_BR_PILLARS_MAX], int *assigned,
                          int *total, bbf_error *err);
#endif
