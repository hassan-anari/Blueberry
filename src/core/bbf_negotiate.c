/* Module descriptor and capability table negotiation (F02, TB-003). Pure functions, thread: any.
 * Owner: A-CORE. New in Phase 02: PR #9 performed equivalent checks inline in src/core/bbf_registry.c @ e078bf7
 * (abi == host_abi, core_api range); this makes them a tested, reusable seam and adds the struct-size minimum. */
#include "bbf/bbf_module.h"
#include <string.h>

int bbf_module_negotiate(const bbf_module_desc *d, uint32_t host_abi, uint32_t core_api, bbf_error *err) {
    if (!d) return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "module refused host ABI %u", (unsigned)host_abi);
    if (d->abi != host_abi)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "module ABI %u != host ABI %u", (unsigned)d->abi, (unsigned)host_abi);
    if ((size_t)d->size < BBF_MODULE_DESC_MIN_SIZE)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "descriptor size %u < minimum %u", (unsigned)d->size,
                       (unsigned)BBF_MODULE_DESC_MIN_SIZE);
    if (d->core_api_min > d->core_api_max)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "invalid core API range %u..%u", (unsigned)d->core_api_min,
                       (unsigned)d->core_api_max);
    if (core_api < d->core_api_min || core_api > d->core_api_max)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "core API %u outside module range %u..%u", (unsigned)core_api,
                       (unsigned)d->core_api_min, (unsigned)d->core_api_max);
    if (!d->id || !*d->id || !d->version || !bbf_version_valid(d->version))
        return bbf_err(err, BBF_E_FORMAT, "host", "module id/version missing or invalid");
    if (!d->create || !d->destroy || !d->query || !d->active_work || !d->cancel_all || !d->resources)
        return bbf_err(err, BBF_E_FORMAT, "host", "module %s: required entry point missing", d->id);
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_cap_table_check(const void *table, uint32_t expected_abi, size_t min_size, bbf_error *err) {
    const bbf_struct_header *h = (const bbf_struct_header *)table;
    if (!h) return bbf_err(err, BBF_E_UNAVAILABLE, "host", "capability table missing");
    if (h->abi != expected_abi)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "table abi %u != %u", (unsigned)h->abi, (unsigned)expected_abi);
    if ((size_t)h->size < min_size)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "host", "table size %u < %u", (unsigned)h->size, (unsigned)min_size);
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_cap_list_contains(const char *list, const char *cap) {
    size_t n;
    const char *p;
    if (!list || !cap || !*cap) return 0;
    n = strlen(cap);
    p = list;
    while (*p) {
        const char *e;
        while (*p == ' ' || *p == ',') p++;
        e = p;
        while (*e && *e != ',') e++;
        {
            const char *t = e;
            while (t > p && t[-1] == ' ') t--;
            if ((size_t)(t - p) == n && memcmp(p, cap, n) == 0) return 1;
        }
        p = e;
    }
    return 0;
}
