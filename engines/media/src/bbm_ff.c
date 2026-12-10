/* Shared FFmpeg plumbing for probe and reader: safe input opening, cancellation interrupt, error mapping, sniffing.
 * Owner: G-MEDIA. */
#include "bbm_internal.h"
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

const char *bbm_ffmpeg_version(void) { return av_version_info(); }

/* av_log level is process-wide for the shared runtime; the media module only lowers verbosity (no callback is
 * installed, so nothing dangles after the module unloads). BBF_MEDIA_FFLOG=1 keeps FFmpeg's default for debugging. */
void bbm_ff_quiet(void) {
    const char *v = getenv("BBF_MEDIA_FFLOG");
    if (!(v && *v == '1')) av_log_set_level(AV_LOG_FATAL);
}

int bbm_map_averror(int averr, const char *what, char *err, size_t cap) {
    char e[AV_ERROR_MAX_STRING_SIZE] = "";
    av_strerror(averr, e, sizeof e);
    if (averr == AVERROR_EXIT) { bbm_err(err, cap, "%s: cancelled", what); return BBF_CANCELLED; }
    if (averr == AVERROR(ENOENT)) { bbm_err(err, cap, "%s: file not found", what); return BBF_E_NOT_FOUND; }
    if (averr == AVERROR(EACCES) || averr == AVERROR(EPERM)) { bbm_err(err, cap, "%s: access denied", what); return BBF_E_IO; }
    if (averr == AVERROR(ENOMEM)) { bbm_err(err, cap, "%s: out of memory", what); return BBF_E_INTERNAL; }
    if (averr == AVERROR_DECODER_NOT_FOUND || averr == AVERROR_DEMUXER_NOT_FOUND || averr == AVERROR_PATCHWELCOME ||
        averr == AVERROR(ENOSYS) || averr == AVERROR_PROTOCOL_NOT_FOUND) {
        bbm_err(err, cap, "%s: unsupported (%s)", what, e);
        return BBF_E_UNSUPPORTED;
    }
    if (averr == AVERROR(EIO)) { bbm_err(err, cap, "%s: I/O error", what); return BBF_E_IO; }
    bbm_err(err, cap, "%s: invalid or corrupt media (%s)", what, e);
    return BBF_E_FORMAT;
}

static int interrupt_cb(void *opaque) {
    const bbm_interrupt *i = (const bbm_interrupt *)opaque;
    if (!i) return 0;
    if (bbm_cancel_epoch() != i->epoch) return 1;
    if (i->extra && BBM_ALOAD(i->extra)) return 1;
    return 0;
}

int bbm_open_input(const char *path, bbm_interrupt *irq, AVFormatContext **out, char *err, size_t cap) {
    AVFormatContext *fc;
    AVDictionary *opt = NULL;
    char url[4096];
    int r;
    *out = NULL;
    if ((r = bbm_path_check(path, err, cap)) != BBF_OK) return r;
    if (strlen(path) + 6 >= sizeof url) { bbm_err(err, cap, "path too long"); return BBF_E_ARG; }
    snprintf(url, sizeof url, "file:%s", path);   /* literal file path: no protocol/concat/pipe interpretation */
    fc = avformat_alloc_context();
    if (!fc) { bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    fc->interrupt_callback.callback = interrupt_cb;
    fc->interrupt_callback.opaque = irq;
    av_dict_set(&opt, "protocol_whitelist", "file", 0);
    av_dict_set(&opt, "enable_drefs", "0", 0);              /* mov: never follow external data references */
    av_dict_set(&opt, "use_absolute_path", "0", 0);
    r = avformat_open_input(&fc, url, NULL, &opt);
    av_dict_free(&opt);
    if (r < 0) {
        char name[32];
        if (r != AVERROR(ENOENT) && r != AVERROR_EXIT && bbm_sniff_unsupported(path, name, sizeof name)) {
            bbm_err(err, cap, "container %s is not supported by this media engine build", name);
            return BBF_E_UNSUPPORTED;
        }
        return bbm_map_averror(r, "open", err, cap);
    }
    r = avformat_find_stream_info(fc, NULL);
    if (r < 0) {
        avformat_close_input(&fc);
        return bbm_map_averror(r, "stream info", err, cap);
    }
    *out = fc;
    return BBF_OK;
}

static FILE *open_utf8(const char *path) {
#ifdef _WIN32
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 4096)) return NULL;
    return _wfopen(w, L"rb");
#else
    return fopen(path, "rb");
#endif
}

int bbm_sniff_unsupported(const char *path, char *name, size_t cap) {
    unsigned char b[64];
    size_t n;
    FILE *f = open_utf8(path);
    const char *k = NULL;
    if (!f) return 0;
    n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n >= 3 && !memcmp(b, "ID3", 3)) k = "mp3";
    else if (n >= 2 && b[0] == 0xFF && (b[1] & 0xE0) == 0xE0 && (b[1] & 0x06) != 0) k = "mp3/adts";
    else if (n >= 4 && !memcmp(b, "OggS", 4)) k = "ogg";
    else if (n >= 4 && !memcmp(b, "fLaC", 4)) k = "flac";
    else if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "AVI ", 4)) k = "avi";
    else if (n >= 3 && !memcmp(b, "FLV", 3)) k = "flv";
    else if (n >= 4 && b[0] == 0x30 && b[1] == 0x26 && b[2] == 0xB2 && b[3] == 0x75) k = "asf/wmv";
    else if (n >= 4 && b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 0xBA) k = "mpeg-ps";
    else if (n >= 1 && b[0] == 0x47 && n >= 1) {
        /* MPEG-TS: sync byte every 188 bytes; only the first is visible here, so require the .ts/.mts/.m2ts name */
        const char *dot = strrchr(path, '.');
        if (dot && (!strcmp(dot, ".ts") || !strcmp(dot, ".mts") || !strcmp(dot, ".m2ts") || !strcmp(dot, ".TS") || !strcmp(dot, ".MTS")))
            k = "mpeg-ts";
    }
    else if (n >= 4 && !memcmp(b, "caff", 4)) k = "caf";
    else if (n >= 4 && !memcmp(b, "FORM", 4)) k = "aiff";
    else if (n >= 6 && !memcmp(b, "#!AMR", 5)) k = "amr";
    if (!k) return 0;
    snprintf(name, cap, "%s", k);
    return 1;
}
