/* Blueberry settings and theme persistence (SET-01, THEME_AND_BRANDING).
 *
 * Interface owner: A-CORE (this header). Implementation: C-STORAGE (persistence, src/storage/). Key schema and theme
 * validation rules: B-UI (src/ui/) via PH02-CR. Contract v1.0.0. Conventions: bbf_contract.h.
 * Provenance: PR #9 bbf_app.h settings (small atomic JSON in user/settings.json) generalised to a versioned schema.
 * G0 status: BBF_E_NOT_IMPLEMENTED (seed stub in src/storage/).
 *
 * Rules: versioned schema; unknown/corrupt values fall back to safe defaults without overwriting the user's file
 * until they save; updates never overwrite user settings; appearance never changes app ID, data paths, package IDs,
 * trust keys or update source. Default theme mode: System, fallback Dark. Dark and Light palettes are independent.
 * Thread: main.
 */
#ifndef BBF_SETTINGS_H
#define BBF_SETTINGS_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

#define BBF_SETTINGS_SCHEMA 1

typedef struct bbf_settings bbf_settings;

typedef enum bbf_theme_mode { BBF_THEME_SYSTEM = 0, BBF_THEME_DARK = 1, BBF_THEME_LIGHT = 2 } bbf_theme_mode;

/* Editable palette roles (THEME_AND_BRANDING: background, surface, elevated, border, accent, primary/secondary text).
 * Colours are "#RRGGBB". Derived states (hover, focus, muted, disabled) are computed by B's resolver. */
typedef struct bbf_palette {
    uint32_t abi, size;        /* abi = 1 */
    char preset[32];           /* "default" | "custom" */
    char background[8], surface[8], elevated[8], border[8], accent[8], text_primary[8], text_secondary[8];
} bbf_palette;

typedef struct bbf_appearance {
    uint32_t abi, size;        /* abi = 1 */
    int mode;                  /* bbf_theme_mode */
    int locale;                /* bbf_locale */
    bbf_palette dark, light;
} bbf_appearance;

BBF_API bbf_settings *bbf_settings_open(const char *user_root, bbf_error *err);
BBF_API void bbf_settings_close(bbf_settings *s);
/* fills defaults when missing/corrupt and reports that through *fell_back (1) */
BBF_API int bbf_settings_get_appearance(bbf_settings *s, bbf_appearance *out, int *fell_back, bbf_error *err);
/* validated by the caller (B) before commit; atomic write */
BBF_API int bbf_settings_set_appearance(bbf_settings *s, const bbf_appearance *in, bbf_error *err);
/* generic keys ("update.check_daily" ...): UTF-8 values, owned result (bbf_free) */
BBF_API char *bbf_settings_get(bbf_settings *s, const char *key, const char *def);
BBF_API int bbf_settings_set(bbf_settings *s, const char *key, const char *value, bbf_error *err);

BBF_EXTERN_C_END
#endif
