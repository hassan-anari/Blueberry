/* Media Engine module entry: descriptor, lifecycle, capability table (media@1), shared helpers.
 * Owner: G-MEDIA. Contract: include/bbf/bbf_module.h (module ABI 1), contracts/v1/native/bbf_interop_v1.h (media@1). */
#include "bbm_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

bbm_counters g_bbm;
bbf_module_inst *g_bbm_inst;

void bbm_log(int level, const char *fmt, ...) {
    char msg[768];
    va_list ap;
    bbf_module_inst *m = BBM_ALOAD(&g_bbm_inst);
    if (!m || !m->host || !m->host->log) return;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    m->host->log(level, BBM_MODULE_ID, msg);
}

void bbm_err(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || !cap) return;
    va_start(ap, fmt);
    vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

int bbm_cancel_epoch(void) {
    bbf_module_inst *m = BBM_ALOAD(&g_bbm_inst);
    return m ? BBM_ALOAD(&m->cancel_epoch) : 0;
}

int bbm_path_check(const char *p, char *err, size_t cap) {
    size_t i, n;
    if (!p || !*p) { bbm_err(err, cap, "empty path"); return BBF_E_ARG; }
    n = strlen(p);
    for (i = 0; i < n; i++) if ((unsigned char)p[i] < 0x20) { bbm_err(err, cap, "control character in path"); return BBF_E_ARG; }
    if ((p[0] == '\\' || p[0] == '/') && (p[1] == '\\' || p[1] == '/')) {
        bbm_err(err, cap, "UNC/device paths are not local media paths"); return BBF_E_FORBIDDEN;
    }
    /* "scheme:..." (other than a drive letter "C:") would select an FFmpeg protocol */
    for (i = 0; i < n && p[i] != '/' && p[i] != '\\'; i++) {
        if (p[i] == ':' && i != 1) { bbm_err(err, cap, "protocol/URL prefixes are not local media paths"); return BBF_E_FORBIDDEN; }
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ table + descriptor */
static void table_free(void *p) { bbm_free_mem(p); }

static int t_probe(bbf_module_inst *m, const char *path, char **out_json, char *err, size_t el) {
    int rc;
    BBM_AINC(&g_bbm.calls);
    rc = bbm_probe(m, path, out_json, err, el);
    BBM_ADEC(&g_bbm.calls);
    return rc;
}
static int t_open(bbf_module_inst *m, const char *path, int32_t rot, bbf_media_reader **out, char *err, size_t el) {
    int rc;
    BBM_AINC(&g_bbm.calls);
    rc = bbm_open(m, path, rot, out, err, el);
    BBM_ADEC(&g_bbm.calls);
    return rc;
}
static int t_seek(bbf_media_reader *r, bbf_time t) {
    int rc;
    BBM_AINC(&g_bbm.calls);
    rc = bbm_seek(r, t);
    BBM_ADEC(&g_bbm.calls);
    return rc;
}
static int t_read_audio(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out) {
    int rc;
    BBM_AINC(&g_bbm.calls);
    rc = bbm_read_audio(r, want, max_frames, out);
    BBM_ADEC(&g_bbm.calls);
    return rc;
}
static int t_read_video(bbf_media_reader *r, int32_t fmt, bbf_video_frame *out) {
    int rc;
    BBM_AINC(&g_bbm.calls);
    rc = bbm_read_video(r, fmt, out);
    BBM_ADEC(&g_bbm.calls);
    return rc;
}
static void t_close(bbf_media_reader *r) {
    BBM_AINC(&g_bbm.calls);
    bbm_close(r);
    BBM_ADEC(&g_bbm.calls);
}

/* not counted in g_bbm.calls: a store only, callable while the owner thread is inside a call (contract: thread any) */
static int t_cancel(bbf_media_reader *r) { return bbm_cancel(r); }

/* media@1 minor 1: size BBF_MEDIA_V1_1_SIZE (72 on x64) with `cancel`; the signed engine manifest declares
 * table_min_size 72 + feature reader_cancel (both or neither: the package manager refuses a mismatch) */
static const bbf_media_v1 k_media = {
    BBF_INTEROP_ABI, (uint32_t)BBF_MEDIA_V1_1_SIZE,
    t_probe, t_open, t_seek, t_read_audio, t_read_video, t_close, table_free, t_cancel
};

static int hw_mode_from_env(void) {
    char buf[32] = "";
    const char *v = buf;
#ifdef _WIN32
    if (!GetEnvironmentVariableA("BBF_MEDIA_HWDEC", buf, sizeof buf)) buf[0] = 0;
#else
    v = getenv("BBF_MEDIA_HWDEC");
#endif
    if (!v || !*v || !strcmp(v, "auto")) return BBM_HW_AUTO;
    if (!strcmp(v, "off") || !strcmp(v, "0") || !strcmp(v, "none")) return BBM_HW_OFF;
    if (!strcmp(v, "require")) return BBM_HW_REQUIRE;
    return BBM_HW_AUTO;
}

static int m_create(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t el) {
    bbf_module_inst *m;
    (void)package_dir;
    if (!out) return BBF_E_ARG;
    *out = NULL;
    if (!host || host->abi != BBF_MODULE_ABI || host->size < offsetof(bbf_host_api, log) + sizeof(void (*)(void))) {
        bbm_err(err, el, "host ABI mismatch");
        return BBF_E_INCOMPATIBLE;
    }
    if (host->core_api != 1) { bbm_err(err, el, "core API %u unsupported (need 1)", host->core_api); return BBF_E_INCOMPATIBLE; }
    if (BBM_ALOAD(&g_bbm_inst)) { bbm_err(err, el, "media module already instantiated in this process"); return BBF_E_STATE; }
    m = (bbf_module_inst *)calloc(1, sizeof *m);
    if (!m) { bbm_err(err, el, "out of memory"); return BBF_E_INTERNAL; }
    m->host = host;
    m->hw_mode = hw_mode_from_env();
    bbm_ff_quiet();   /* FFmpeg console logging off: diagnostics travel as status + err text and host log lines */
    BBM_ASTORE(&g_bbm_inst, m);
    bbm_log(1, "media@1 ready: bb.media %s, FFmpeg %s, hwdec=%s", BBM_VERSION, bbm_ffmpeg_version(),
            m->hw_mode == BBM_HW_OFF ? "off" : m->hw_mode == BBM_HW_REQUIRE ? "require" : "auto");
    *out = m;
    return BBF_OK;
}

static int m_active_work(bbf_module_inst *m) {
    (void)m;
    return BBM_ALOAD(&g_bbm.readers) + BBM_ALOAD(&g_bbm.audio_buffers) + BBM_ALOAD(&g_bbm.video_frames) +
           BBM_ALOAD(&g_bbm.calls);
}

static void m_destroy(bbf_module_inst *m) {
    if (!m) return;
    if (m_active_work(m) != 0) {
        /* contract violation by the host (destroy only at active_work()==0): keep state, never free under live work */
        bbm_log(3, "destroy() with active work %d: refused, instance kept", m_active_work(m));
        return;
    }
    if (BBM_ALOAD(&g_bbm_inst) == m) BBM_ASTORE(&g_bbm_inst, (bbf_module_inst *)NULL);
    free(m);
}

static const void *m_query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (cap && !strcmp(cap, BBF_CAP_MEDIA_V1)) return &k_media;
    return NULL;
}

static void m_cancel_all(bbf_module_inst *m) {
    if (m) BBM_AINC(&m->cancel_epoch);
}

static void m_resources(bbf_module_inst *m, bbf_mod_resources *r) {
    (void)m;
    if (!r || r->size < sizeof(bbf_mod_resources)) return;
    r->worker_threads = 0;   /* the module starts no threads of its own (FFmpeg decoder threads live inside calls) */
    r->open_handles = BBM_ALOAD(&g_bbm.readers) + BBM_ALOAD(&g_bbm.audio_buffers) + BBM_ALOAD(&g_bbm.video_frames);
    r->bytes_reserved = (uint64_t)BBM_ALOAD(&g_bbm.buffer_bytes);
    r->rendering = 0;
}

static const bbf_module_desc k_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BBM_MODULE_ID, BBM_VERSION, 1, 1,
    BBF_CAP_MEDIA_V1, "", m_create, m_destroy, m_query, m_active_work, m_cancel_all, m_resources
};

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi) {
    return host_abi == BBF_MODULE_ABI ? &k_desc : NULL;
}
