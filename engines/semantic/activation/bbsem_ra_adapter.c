/* PH06-SEM-ACT03 — Semantic activation <-> shared Resource Admission adapter. See bbsem_ra_adapter.h. */
#include "bbsem_ra_adapter.h"
#include "bbf_admission.h"   /* src/core (internal; RA-owned) */
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbsem_ra_adapter {
    bbf_host *host;
    char module[128];
    bbf_adm_ticket *pending;      /* reserved, not yet submitted (main thread only) */
    bbsem_act *act;
    bbsem_ra_adapter_stats st;
};

static int ad_admit(void *u, const char *owner, const char *klass, int64_t mib, uint64_t *res, char *msg, size_t cap) {
    bbsem_ra_adapter *ad = (bbsem_ra_adapter *)u; bbf_adm_request rq; bbf_adm_ticket *t = NULL; bbf_error e; int why = 0, rc;
    (void)owner;
    memset(&rq, 0, sizeof rq); memset(&e, 0, sizeof e);
    rq.abi = 1; rq.size = (uint32_t)sizeof rq; rq.klass = klass; rq.mem_mib = mib; rq.uses_gpu = 0;
    rq.retain_module = ad->module; rq.retain_key = BBSEM_RA_RETAIN_KEY; rq.retain_mib = BBSEM_RA_RETAIN_MIB;
    rq.refusal_title = BBSEM_ACT_JOB_TITLE;
    if (ad->pending) { bbf_adm_ticket_drop(ad->pending); ad->pending = NULL; ad->st.drops++; }   /* never two pending */
    rc = bbf_adm_reserve(ad->host, ad->module, &rq, &t, &why, &e);
    if (rc != BBF_OK || !t) {
        ad->st.refusals++;
        snprintf(msg, cap, "%s", e.message[0] ? e.message : "resource admission refused the Semantic model");
        return rc != BBF_OK ? rc : BBF_E_INTERNAL;
    }
    ad->st.reserves++;
    ad->pending = t; *res = bbf_adm_ticket_id(t);
    return BBF_OK;
}

static void ad_release(void *u, uint64_t res) {
    bbsem_ra_adapter *ad = (bbsem_ra_adapter *)u; int rc;
    ad->st.release_calls++;
    if (ad->pending && bbf_adm_ticket_id(ad->pending) == res) { bbf_adm_ticket_drop(ad->pending); ad->pending = NULL; ad->st.drops++; ad->st.release_ok++; return; }
    rc = bbf_adm_release_id(ad->host, res);
    if (rc == BBF_OK) ad->st.release_ok++; else ad->st.release_noop++;   /* BBF_E_NOT_FOUND / BBF_E_STATE: already ended */
}

static bbf_job *ad_submit(void *u, uint64_t res, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    bbsem_ra_adapter *ad = (bbsem_ra_adapter *)u; bbf_adm_ticket *t;
    ad->st.submits++;
    if (!res) return bbf_host_submit(ad->host, ad->module, title, fn, arg, err);   /* resident session reused: light */
    if (!ad->pending || bbf_adm_ticket_id(ad->pending) != res) {
        if (err) { memset(err, 0, sizeof *err); err->code = BBF_E_STATE; snprintf(err->message, sizeof err->message, "no admitted reservation %llu to submit", (unsigned long long)res); }
        return NULL;
    }
    t = ad->pending; ad->pending = NULL;
    return bbf_host_submit_admitted(ad->host, &t, title, fn, arg, err);   /* consumes the ticket in every case */
}

static int ad_held(void *u, uint64_t res) {
    bbsem_ra_adapter *ad = (bbsem_ra_adapter *)u;
    return bbf_adm_reservation_state(ad->host, res) != BBF_ADM_RES_ENDED;
}

static void ad_listener(void *u, const char *module_id, const char *key, uint64_t res, int why) {
    bbsem_ra_adapter *ad = (bbsem_ra_adapter *)u;
    if (!ad || !module_id || strcmp(module_id, ad->module) || !key || strcmp(key, BBSEM_RA_RETAIN_KEY)) return;
    ad->st.listener_calls++;
    (void)why;
    if (ad->act) bbsem_act_session_ended(ad->act, res);
}

bbsem_ra_adapter *bbsem_ra_adapter_new(bbf_host *host, const char *module_id) {
    bbsem_ra_adapter *ad;
    if (!host) return NULL;
    ad = (bbsem_ra_adapter *)calloc(1, sizeof *ad);
    if (!ad) return NULL;
    ad->host = host;
    snprintf(ad->module, sizeof ad->module, "%s", module_id && module_id[0] ? module_id : BBSEM_RA_MODULE);
    bbf_adm_set_end_listener(host, ad_listener, ad);
    return ad;
}

void bbsem_ra_adapter_bind(bbsem_ra_adapter *ad, bbsem_act_config *cfg) {
    if (!ad || !cfg) return;
    cfg->admission.user = ad; cfg->admission.admit = ad_admit; cfg->admission.release = ad_release;
    cfg->admission.submit = ad_submit; cfg->admission.held = ad_held;
}

void bbsem_ra_adapter_attach(bbsem_ra_adapter *ad, bbsem_act *act) { if (ad) ad->act = act; }

void bbsem_ra_adapter_free(bbsem_ra_adapter *ad) {
    if (!ad) return;
    bbf_adm_set_end_listener(ad->host, NULL, NULL);
    if (ad->pending) { bbf_adm_ticket_drop(ad->pending); ad->pending = NULL; }
    free(ad);
}

void bbsem_ra_adapter_stats_get(bbsem_ra_adapter *ad, bbsem_ra_adapter_stats *out) { if (ad && out) *out = ad->st; }
