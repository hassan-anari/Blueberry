/* Shared presentation foundation (owner: BB-UX02, UX/UI Quality Lead; P1 product-surface hygiene + P2 formatting).
 *
 * Portable (part of bb_ui_core, no CUI dependency) so every feature surface and every portable test can use it.
 * Rules this module encodes (SHARED_DESIGN_FINDINGS S-01..S-04, qa/ux01):
 *   1. Status codes are never user text. bb_status_* gives a localized title and one recovery sentence; the
 *      BBF_* name is available only through bb_status_detail() for a "Details" disclosure or SET-05.
 *   2. Identifiers are never display names. bb_display_name() returns the stored name or a localized
 *      "Untitled …" fallback and NEVER the id (ids belong in Details / Copy ID).
 *   3. Dates/times are shown in the user's local time (never "UTC"), with relative wording for recent moments.
 *   4. Digit localisation applies to UI-GENERATED numbers only (counts, dates, durations, sizes).
 *      User content (titles, file names, paths, transcripts, chat text) is never digit-shaped or reordered:
 *      bb_fmt_path / bb_fmt_user_name only add Unicode isolates (LRI/FSI … PDI) and keep every byte.
 *   5. One duration style per context: media length (BB_DUR_CLOCK "m:ss" / "h:mm:ss"),
 *      subtitle timing (BB_DUR_PRECISE "mm:ss.mmm").
 * Markdown / chat-message bidi (Agent C-03, BB-CUI-008) is owned by PR #67 and is NOT implemented here;
 * bb_text_auto_dir() is the same first-strong rule and is exposed for plain (non-Markdown) user text only. */
#ifndef BB_PRESENT_H
#define BB_PRESENT_H

#include <stddef.h>

/* ------------------------------------------------------------------ statuses (S-01) */
enum { BB_TONE_NEUTRAL = 0, BB_TONE_SUCCESS = 1, BB_TONE_WARNING = 2, BB_TONE_ERROR = 3, BB_TONE_INFO = 4 };
/* localized short title, e.g. "Interrupted", "Not available in this version" (never "BBF_…") */
const char *bb_status_text(int locale, int code);
/* localized one-sentence recovery hint ("Retry when you are ready."), "" when nothing to do (BBF_OK) */
const char *bb_status_action(int locale, int code);
int bb_status_tone(int code);
/* Latin, LTR-isolated technical detail for a Details disclosure or SET-05: "BBF_E_INTERRUPTED (-13)" */
size_t bb_status_detail(int code, char *out, size_t cap);
/* "<title>. <action>" in one string, for single-line notices */
size_t bb_status_sentence(int locale, int code, char *out, size_t cap);
/* component health row (SET-05): "Running" / "Not available" / "Problem" — never a status code */
const char *bb_health_text(int locale, int code);

/* ------------------------------------------------------------------ display names (S-02) */
enum { BB_NAME_WORKSPACE = 0, BB_NAME_BRAND, BB_NAME_CONTENT, BB_NAME_ASSET, BB_NAME_TEMPLATE, BB_NAME_OBJECT,
       BB_NAME_SCENE, BB_NAME_PROJECT, BB_NAME_CONVERSATION, BB_NAME_SCOPE, BB_NAME_KIND_COUNT };
/* name if non-empty (copied byte-exact), else the localized "Untitled …" for the kind. Never returns an id. */
size_t bb_display_name(int locale, int kind, const char *name, char *out, size_t cap);
/* fallback for catalogue keys only when no localized display_name exists: "coffee_table" -> "Coffee table".
 * Feature owners must prefer the catalogue's localized display name. ASCII keys only; others copied as-is. */
size_t bb_humanize_key(const char *key, char *out, size_t cap);
/* 1 when s looks like an identifier that must not be shown (UUID, >= 8 hex chars, "w000008", "x.y@1.0.0#hash") */
int bb_looks_like_id(const char *s);

/* ------------------------------------------------------------------ date / time (S-03) */
enum { BB_CAL_GREGORIAN = 0, BB_CAL_JALALI = 1, BB_CAL_FOLLOW_LOCALE = 2 };
enum { BB_DT_RELATIVE = 1,      /* "Just now", "5 min ago", "Today 14:05", "Yesterday 09:10", then the date */
       BB_DT_DATE_ONLY = 2,     /* "10 December 2026" / "۱۹ آذر ۱۴۰۵" */
       BB_DT_WITH_ZONE = 4 };   /* append the local offset ("UTC+03:30") — only where the zone matters */
/* ISO 8601 "YYYY-MM-DDTHH:MM[:SS][.fff](Z|±HH:MM)" -> unix seconds. 0 ok, -1 malformed. No offset = UTC. */
int bb_parse_iso(const char *iso, long long *unix_s);
/* local offset (minutes east of UTC) of the machine at that instant; platform localtime, DST aware */
int bb_local_offset_min(long long unix_s);
size_t bb_fmt_datetime(int locale, int digits_pref, int calendar, long long unix_s, long long now_s, int offset_min,
                       int flags, char *out, size_t cap);
/* convenience: ISO in, local relative text out using the machine's zone and clock; unparseable -> copied as-is */
size_t bb_fmt_when(int locale, int digits_pref, const char *iso, char *out, size_t cap);

/* ------------------------------------------------------------------ numbers and durations (S-03) */
size_t bb_fmt_number(int locale, int digits_pref, long long v, char *out, size_t cap);   /* 2,000,000 / ۲٬۰۰۰٬۰۰۰ */
size_t bb_fmt_bytes(int locale, int digits_pref, unsigned long long bytes, char *out, size_t cap); /* "1.8 GB" */
enum { BB_DUR_CLOCK = 0, BB_DUR_PRECISE = 1 };
size_t bb_fmt_duration(int locale, int digits_pref, long long ms, int style, char *out, size_t cap);

/* ------------------------------------------------------------------ user text and paths (S-04) */
/* file-system path / URL: LRI … PDI so separators and segments keep their order in any paragraph direction.
 * Bytes are preserved; digits are NOT localised. */
size_t bb_fmt_path(const char *path, char *out, size_t cap);
/* user-supplied name inside UI text (file name, title in a sentence): FSI … PDI, bytes preserved */
size_t bb_fmt_user_name(const char *name, char *out, size_t cap);
/* first-strong direction of plain user text: 1 RTL, 0 LTR, -1 no strong character (follow the UI) */
int bb_text_auto_dir(const char *utf8);

#endif
