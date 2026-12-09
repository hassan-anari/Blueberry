/* PH03-INT01 INT4: composition-internal registry recovery controller (owner: A-CORE). NOT a public contract: this
 * header lives under src/app and is not installed. Exposing it to the UI (bbf_ui_context.recovery_ops) and the public
 * bbf_app_packages_resume are owner decision OD-9 (docs/development/phase03/integration/CONTRACT_1_4_ADOPTION.md).
 *
 * Rules (CR-D123 "UI integration requirements", QA #41 ΔO1/ΔO8):
 *  - nothing here runs on its own: every change needs an offer the user was shown AND user_confirmed == 1;
 *  - every offer comes from a FRESH read-only diagnosis (never the startup copy): a live registry can transiently
 *    diagnose unknown/incomplete (ΔO1), so execution re-diagnoses again and refuses with BBF_E_CONFLICT when the token
 *    no longer matches the one shown — nothing changes, the caller re-diagnoses and shows again;
 *  - BBF_E_BUSY (another holder of packages.lock, or a held init lock, ΔO8) = retry later, then re-diagnose;
 *    BBF_E_CONFLICT = re-diagnose and show again; BBF_E_STATE = no recovery applies to this state (nothing changed);
 *  - an interrupted set-aside is offered only as explicit Complete or Roll back, bound to recovery.confirmation;
 *  - recovery never deletes: files are renamed beside RECOVERY.json; originals and evidence stay. */
#ifndef BBF_APP_RECOVERY_H
#define BBF_APP_RECOVERY_H
#include "bbf/bbf_app.h"
#include "bbf/bbf_pkg.h"

typedef enum bb_rec_kind {
    BB_REC_NONE = 0,          /* nothing to offer (fresh/current/older_supported/newer_unsupported/stale_binding, or not resumable) */
    BB_REC_SET_ASIDE = 1,     /* foreign_prototype / corrupt / unknown / incomplete with a confirmation */
    BB_REC_RESUME = 2         /* interrupted_recovery with recovery.resume_allowed and recovery.confirmation */
} bb_rec_kind;

#define BB_REC_ACT_SET_ASIDE 0
#define BB_REC_ACT_COMPLETE BBF_PKG_RESUME_COMPLETE
#define BB_REC_ACT_ROLLBACK BBF_PKG_RESUME_ROLLBACK

typedef enum bb_rec_next {
    BB_REC_NEXT_DONE = 0,                 /* BBF_OK */
    BB_REC_NEXT_RETRY_THEN_REDIAGNOSE,    /* BBF_E_BUSY: close other windows / wait, then diagnose again */
    BB_REC_NEXT_REDIAGNOSE,               /* BBF_E_CONFLICT: the state changed since it was shown */
    BB_REC_NEXT_NOT_APPLICABLE,           /* BBF_E_STATE: no recovery for this state; nothing changed */
    BB_REC_NEXT_NEEDS_CONFIRMATION,       /* BBF_E_ARG: no explicit confirmation / action does not fit the offer */
    BB_REC_NEXT_FAILED                    /* anything else: reported, nothing assumed */
} bb_rec_next;

typedef struct bb_rec_offer {
    char classification[40];
    int blocks_open, set_aside_allowed, resume_allowed;
    bb_rec_kind kind;
    char confirmation[160];   /* bound to diagnosis_json */
    char *diagnosis_json;     /* owned (bbf_free via bb_rec_offer_clear): the exact diagnosis the offer comes from */
} bb_rec_offer;

/* pure: builds an offer from a diagnosis JSON (blueberry.pkg_diagnosis.v1); takes ownership of json */
int bb_rec_offer_from_json(char *json, bb_rec_offer *out, bbf_error *err);
void bb_rec_offer_clear(bb_rec_offer *o);
bb_rec_next bb_rec_next_step(int status);
/* pure: BBF_OK when `action` fits the offer and the user confirmed it, else BBF_E_ARG / BBF_E_STATE with nothing done */
int bb_rec_check_request(const bb_rec_offer *shown, int action, int user_confirmed, bbf_error *err);

/* composition (src/app/bbf_app.c) */
int bbf_app__recovery_diagnose(bbf_app *a, bb_rec_offer *out, bbf_error *err);
int bbf_app__recovery_execute(bbf_app *a, const bb_rec_offer *shown, int action, int user_confirmed, char **report_json,
                              bbf_error *err);
#endif
