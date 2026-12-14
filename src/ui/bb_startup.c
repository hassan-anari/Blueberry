/* PRV-R01: startup host registry and the pure workspace entry decision (see bb_startup.h). Main thread only. */
#include "bb_startup.h"
#include <string.h>

static const bb_startup_host *g_host;
static uint64_t g_gen;

void bb_startup_host_publish(const bb_startup_host *h) { g_host = h; g_gen++; }
uint64_t bb_startup_host_generation(void) { return g_gen; }
const bb_startup_host *bb_startup_host_get(void) { return g_host; }

int bb_su_entry_decide(const char (*valid_ids)[37], int nvalid, const char *last_ws, int *target) {
    int i;
    if (target) *target = -1;
    if (!valid_ids || nvalid <= 0) return BB_SU_ENTRY_SETUP;
    if (nvalid == 1) {
        if (target) *target = 0;
        return BB_SU_ENTRY_OPEN_ONLY;
    }
    for (i = 0; last_ws && strlen(last_ws) == 36 && i < nvalid; i++)
        if (!strcmp(valid_ids[i], last_ws)) {
            if (target) *target = i;
            return BB_SU_ENTRY_RESTORE_LAST;
        }
    return BB_SU_ENTRY_CHOOSER;
}
