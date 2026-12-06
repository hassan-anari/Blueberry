/* Localisation: Persian/English UI string table (Persian-first operational content lives in user data and
 * packages; these are only shell strings). Lookup is by stable key; missing Persian falls back to English. */
#include "bbf/bbf_core.h"
#include <string.h>

typedef struct tr_row { const char *key, *en, *fa; } tr_row;
static const tr_row T[] = {
    { "app.title", "Blueberry Foundation Lab", "آزمایشگاه بنیان بلوبری" },
    { "nav.workspace", "Workspace", "فضای کار" },
    { "nav.modules", "Modules", "ماژول‌ها" },
    { "nav.packages", "Packages", "بسته‌ها" },
    { "nav.media", "Media", "رسانه" },
    { "nav.asr", "Transcription", "رونویسی" },
    { "nav.director", "Director 3D", "کارگردان سه‌بعدی" },
    { "nav.templates", "Subtitle templates", "قالب‌های زیرنویس" },
    { "nav.project", "Project & recovery", "پروژه و بازیابی" },
    { "nav.sync", "Offline & sync", "آفلاین و همگام‌سازی" },
    { "nav.gallery", "Component gallery", "گالری اجزا" },
    { "nav.diagnostics", "Diagnostics", "عیب‌یابی" },
    { "state.unavailable", "Unavailable", "در دسترس نیست" },
    { "state.installed", "Installed", "نصب‌شده" },
    { "state.loading", "Loading", "در حال بارگذاری" },
    { "state.ready", "Ready", "آماده" },
    { "state.busy", "Busy", "مشغول" },
    { "state.cancelling", "Cancelling", "در حال لغو" },
    { "state.unloading", "Unloading", "در حال تخلیه" },
    { "state.failed", "Failed", "ناموفق" },
    { "act.install", "Install", "نصب" },
    { "act.remove", "Remove", "حذف" },
    { "act.update", "Update", "به‌روزرسانی" },
    { "act.rollback", "Roll back", "بازگشت" },
    { "act.open", "Open", "باز کردن" },
    { "act.close", "Close", "بستن" },
    { "act.cancel", "Cancel", "لغو" },
    { "act.save", "Save", "ذخیره" },
    { "act.relink", "Relink", "پیوند دوباره" },
    { "act.backup", "Back up", "پشتیبان‌گیری" },
    { "act.restore", "Restore", "بازیابی" },
    { "act.transcribe", "Transcribe", "رونویسی کن" },
    { "msg.offline", "Offline: this needs a network service. Local work continues.", "آفلاین: این کار به سرویس شبکه نیاز دارد. کار محلی ادامه دارد." },
    { "msg.missing_pkg", "A required package is not installed.", "یک بستهٔ لازم نصب نیست." },
    { "msg.missing_media", "Media file is missing. Relink it to continue.", "فایل رسانه پیدا نشد. برای ادامه دوباره پیوند دهید." },
    { "lbl.language", "Language", "زبان" },
    { "lbl.theme", "Dark theme", "پوستهٔ تیره" },
    { "lbl.brand", "Brand", "برند" },
    { "lbl.project", "Project", "پروژه" },
    { "lbl.jobs", "Background operations", "کارهای پس‌زمینه" },
    { NULL, NULL, NULL }
};
static bbf_locale g_loc = BBF_LOCALE_EN;
void bbf_l10n_set(bbf_locale l) { g_loc = l; }
bbf_locale bbf_l10n_get(void) { return g_loc; }
int bbf_l10n_is_rtl(void) { return g_loc == BBF_LOCALE_FA; }
const char *bbf_tr(const char *key) {
    int i;
    for (i = 0; T[i].key; i++) if (!strcmp(T[i].key, key)) return (g_loc == BBF_LOCALE_FA && T[i].fa) ? T[i].fa : T[i].en;
    return key;
}
void bbf_digits_fa(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (; *in && o + 3 < cap; in++) {
        if (*in >= '0' && *in <= '9') { /* U+06F0..U+06F9 = DB B0..DB B9 */
            out[o++] = (char)0xDB; out[o++] = (char)(0xB0 + (*in - '0'));
        } else out[o++] = *in;
    }
    if (cap) out[o < cap ? o : cap - 1] = 0;
}
