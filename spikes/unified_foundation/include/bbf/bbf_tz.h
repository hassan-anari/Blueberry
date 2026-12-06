/* Time-zone presentation boundary (Phase 01R-E).
 *
 * Canonical storage is always UTC milliseconds (calendar_entry.start_utc_ms / end_utc_ms) plus the entry's IANA zone
 * name. Nothing below changes stored values: it converts UTC <-> wall-clock fields for DISPLAY and for interpreting
 * a user's drag/typed local time, in a zone chosen by settings ("display_tz") or by the entry.
 *
 * Zone rules come from the operating system, never from a table compiled into Blueberry:
 *   Windows : IANA id -> Windows zone key (CLDR windowsZones subset in bbf_tz.c), then the OS dynamic time-zone data
 *             (EnumDynamicTimeZoneInformation + SystemTimeToTzSpecificLocalTimeEx), which Windows Update maintains
 *             (e.g. Iran Standard Time without DST from 2023).
 *   POSIX   : the TZif file /usr/share/zoneinfo/<IANA id> (or $TZDIR).
 * An unknown zone is an explicit error (BBF_E_NOT_FOUND); callers then show UTC and say so - never a silent guess.
 * Thread-safe; no global state is modified (no TZ environment changes). */
#ifndef BBF_TZ_H
#define BBF_TZ_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct bbf_local_time {
    int year, month, day;          /* Gregorian */
    int hour, minute, second;
    int weekday;                   /* 0 = Sunday */
    int utc_offset_min;            /* offset in effect at that instant, e.g. +210 for Asia/Tehran in 2026 */
} bbf_local_time;

/* 0 or BBF_E_NOT_FOUND (zone unknown to the OS) / BBF_E_ARG */
int bbf_tz_utc_offset_min(const char *iana, int64_t utc_ms, int *offset_min);
int bbf_tz_to_local(const char *iana, int64_t utc_ms, bbf_local_time *out);
/* wall-clock fields in `iana` -> UTC ms. Ambiguous times (fall-back) resolve to the earlier instant; non-existent
 * times (spring-forward gap) move forward by the gap. */
int bbf_tz_from_local(const char *iana, int year, int month, int day, int hour, int minute, int64_t *utc_ms);
/* best-effort IANA id of the OS zone (writes "UTC" when it cannot be determined); returns buf */
const char *bbf_tz_system(char *buf, int cap);
/* which provider answered ("windows-dynamic-tz", "tzif:<path>") - for diagnostics */
const char *bbf_tz_provider(void);

#ifdef __cplusplus
}
#endif
#endif
