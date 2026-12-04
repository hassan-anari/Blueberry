/* See bb_media.h. FFmpeg >= 7.1 API (tested against n8.1.4). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_media.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/avutil.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/sha.h>
#include <libavutil/channel_layout.h>
#include <libavutil/audio_fifo.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/statvfs.h>
#include <unistd.h>
#endif

#define US AV_TIME_BASE_Q
#define CUI_MAX64(a, b) ((a) > (b) ? (a) : (b))

static void set_err(char *err, size_t cap, const char *fmt, int averr, const char *what) {
    if (!err || !cap) return;
    char e[AV_ERROR_MAX_STRING_SIZE] = "";
    if (averr) av_strerror(averr, e, sizeof e);
    snprintf(err, cap, fmt, what ? what : "", e);
}
#define JOB_ERR(job, ...) do { if (job) snprintf((job)->error, sizeof (job)->error, __VA_ARGS__); } while (0)

const char *bb_err_name(int c) {
    switch (c) {
    case BB_OK: return "OK"; case BB_ERR_IO: return "IO"; case BB_ERR_FORMAT: return "FORMAT";
    case BB_ERR_CODEC: return "CODEC"; case BB_ERR_CANCELLED: return "CANCELLED";
    case BB_ERR_DISK_SPACE: return "DISK_SPACE"; case BB_ERR_DISK_FULL: return "DISK_FULL";
    case BB_ERR_VERIFY: return "VERIFY"; case BB_ERR_ARG: return "ARG"; default: return "INTERNAL";
    }
}
void bb_free(void *p) { av_free(p); }

/* ------------------------------------------------------------------ files */

#ifdef _WIN32
static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = malloc(sizeof(wchar_t) * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
#endif

int bb_atomic_rename(const char *tmp, const char *dst) {
#ifdef _WIN32
    wchar_t *a = widen(tmp), *b = widen(dst);
    BOOL ok = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    free(a); free(b);
    return ok ? BB_OK : BB_ERR_IO;
#else
    return rename(tmp, dst) == 0 ? BB_OK : BB_ERR_IO;
#endif
}

static void remove_file(const char *p) {
#ifdef _WIN32
    wchar_t *w = widen(p); if (w) { DeleteFileW(w); free(w); }
#else
    remove(p);
#endif
}

static void dir_of(const char *path, char *out, size_t cap) {
    snprintf(out, cap, "%s", path);
    char *s = strrchr(out, '/');
#ifdef _WIN32
    char *b = strrchr(out, '\\'); if (b > s) s = b;
#endif
    if (s) *s = 0; else snprintf(out, cap, ".");
}

int64_t bb_disk_free_bytes(const char *dir) {
#ifdef _WIN32
    ULARGE_INTEGER avail; wchar_t *w = widen(dir);
    BOOL ok = w && GetDiskFreeSpaceExW(w, &avail, NULL, NULL);
    free(w);
    return ok ? (int64_t)avail.QuadPart : -1;
#else
    struct statvfs s;
    if (statvfs(dir, &s) != 0) return -1;
    return (int64_t)s.f_bavail * (int64_t)s.f_frsize;
#endif
}

int bb_sha256_file(const char *path, char hex[65]) {
    AVIOContext *io = NULL;
    if (avio_open(&io, path, AVIO_FLAG_READ) < 0) return BB_ERR_IO;
    struct AVSHA *sha = av_sha_alloc();
    av_sha_init(sha, 256);
    uint8_t buf[1 << 16];
    int n;
    while ((n = avio_read(io, buf, sizeof buf)) > 0) av_sha_update(sha, buf, (unsigned)n);
    uint8_t dig[32];
    av_sha_final(sha, dig);
    av_free(sha);
    avio_closep(&io);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", dig[i]);
    return BB_OK;
}

/* ------------------------------------------------------------------ probe */

static int stream_rotation(const AVStream *st) {
    const AVPacketSideData *sd = av_packet_side_data_get(st->codecpar->coded_side_data,
        st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < 9 * 4) return 0;
    double theta = -av_display_rotation_get((const int32_t *)sd->data);   /* clockwise degrees */
    if (isnan(theta)) return 0;
    int r = (int)lrint(theta) % 360;
    if (r < 0) r += 360;
    r = ((r + 45) / 90 * 90) % 360;
    return r;
}

int bb_media_probe(const char *path, bb_media_info *mi, char *err, size_t errcap) {
    memset(mi, 0, sizeof *mi);
    AVFormatContext *fc = NULL;
    int r = avformat_open_input(&fc, path, NULL, NULL);
    if (r < 0) { set_err(err, errcap, "open %s: %s", r, path); return r == AVERROR(ENOENT) ? BB_ERR_IO : BB_ERR_FORMAT; }
    r = avformat_find_stream_info(fc, NULL);
    if (r < 0) { set_err(err, errcap, "stream info %s: %s", r, path); avformat_close_input(&fc); return BB_ERR_FORMAT; }
    snprintf(mi->container, sizeof mi->container, "%s", fc->iformat->name);
    mi->duration_us = fc->duration > 0 ? fc->duration : 0;
    mi->bit_rate = fc->bit_rate;
    mi->file_size = fc->pb ? avio_size(fc->pb) : 0;
    int vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    int ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (vi >= 0 && !(fc->streams[vi]->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
        AVStream *st = fc->streams[vi];
        AVCodecParameters *p = st->codecpar;
        mi->has_video = true;
        snprintf(mi->vcodec, sizeof mi->vcodec, "%s", avcodec_get_name(p->codec_id));
        const char *prof = avcodec_profile_name(p->codec_id, p->profile);
        snprintf(mi->vprofile, sizeof mi->vprofile, "%s", prof ? prof : "unknown");
        const char *pf = av_get_pix_fmt_name((enum AVPixelFormat)p->format);
        snprintf(mi->pix_fmt, sizeof mi->pix_fmt, "%s", pf ? pf : "unknown");
        const AVPixFmtDescriptor *d = av_pix_fmt_desc_get((enum AVPixelFormat)p->format);
        mi->bit_depth = d ? d->comp[0].depth : 0;
        mi->hdr = p->color_trc == AVCOL_TRC_SMPTE2084 || p->color_trc == AVCOL_TRC_ARIB_STD_B67;
        mi->width = p->width; mi->height = p->height;
        mi->rotation = stream_rotation(st);
        AVRational sar = p->sample_aspect_ratio.num > 0 ? p->sample_aspect_ratio : (AVRational){ 1, 1 };
        int dw = (int)av_rescale(p->width, sar.num, sar.den), dh = p->height;
        if (mi->rotation == 90 || mi->rotation == 270) { int t = dw; dw = dh; dh = t; }
        mi->display_w = dw; mi->display_h = dh;
        mi->r_frame_rate = (bb_rational){ st->r_frame_rate.num, st->r_frame_rate.den };
        mi->avg_frame_rate = (bb_rational){ st->avg_frame_rate.num, st->avg_frame_rate.den };
        mi->v_time_base = (bb_rational){ st->time_base.num, st->time_base.den };
        mi->nb_frames = st->nb_frames;
        mi->video_start_us = st->start_time != AV_NOPTS_VALUE ? av_rescale_q(st->start_time, st->time_base, US) : 0;
    }
    if (ai >= 0) {
        AVStream *st = fc->streams[ai];
        mi->has_audio = true;
        snprintf(mi->acodec, sizeof mi->acodec, "%s", avcodec_get_name(st->codecpar->codec_id));
        mi->sample_rate = st->codecpar->sample_rate;
        mi->channels = st->codecpar->ch_layout.nb_channels;
        mi->audio_start_us = st->start_time != AV_NOPTS_VALUE ? av_rescale_q(st->start_time, st->time_base, US) : 0;
    }
    /* VFR analysis: presentation-time intervals of the first ~300 video packets. */
    if (mi->has_video) {
        int64_t pts[300]; int n = 0;
        AVPacket *pkt = av_packet_alloc();
        while (n < 300 && av_read_frame(fc, pkt) >= 0) {
            if (pkt->stream_index == vi && pkt->pts != AV_NOPTS_VALUE) pts[n++] = pkt->pts;
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
        /* sort (B-frames are in decode order) */
        for (int i = 1; i < n; i++) { int64_t v = pts[i]; int j = i - 1; while (j >= 0 && pts[j] > v) { pts[j + 1] = pts[j]; j--; } pts[j + 1] = v; }
        double mn = 1e18, mx = 0;
        AVRational tb = fc->streams[vi]->time_base;
        for (int i = 1; i < n; i++) {
            double ms = (double)(pts[i] - pts[i - 1]) * tb.num * 1000.0 / tb.den;
            if (ms <= 0) continue;
            if (ms < mn) mn = ms;
            if (ms > mx) mx = ms;
        }
        if (n > 2 && mx > 0) {
            mi->frame_interval_min_ms = mn; mi->frame_interval_max_ms = mx;
            mi->vfr = (mx - mn) > 0.15 * mn + 1.0;   /* >15% + 1 ms spread */
        }
    }
    avformat_close_input(&fc);
    return BB_OK;
}

int bb_media_info_json(const bb_media_info *m, char *b, size_t cap) {
    return snprintf(b, cap,
        "{\"container\":\"%s\",\"duration_us\":%lld,\"bit_rate\":%lld,\"file_size\":%lld,"
        "\"video\":%s{\"codec\":\"%s\",\"profile\":\"%s\",\"pix_fmt\":\"%s\",\"bit_depth\":%d,\"hdr\":%s,"
        "\"coded\":[%d,%d],\"rotation\":%d,\"display\":[%d,%d],\"r_frame_rate\":[%lld,%lld],"
        "\"avg_frame_rate\":[%lld,%lld],\"time_base\":[%lld,%lld],\"nb_frames\":%lld,\"vfr\":%s,"
        "\"frame_interval_ms\":[%.3f,%.3f],\"start_us\":%lld},"
        "\"audio\":%s{\"codec\":\"%s\",\"sample_rate\":%d,\"channels\":%d,\"start_us\":%lld}}",
        m->container, (long long)m->duration_us, (long long)m->bit_rate, (long long)m->file_size,
        m->has_video ? "" : "null,\"_v\":", m->vcodec, m->vprofile, m->pix_fmt, m->bit_depth, m->hdr ? "true" : "false",
        m->width, m->height, m->rotation, m->display_w, m->display_h,
        (long long)m->r_frame_rate.num, (long long)m->r_frame_rate.den, (long long)m->avg_frame_rate.num, (long long)m->avg_frame_rate.den,
        (long long)m->v_time_base.num, (long long)m->v_time_base.den, (long long)m->nb_frames, m->vfr ? "true" : "false",
        m->frame_interval_min_ms, m->frame_interval_max_ms, (long long)m->video_start_us,
        m->has_audio ? "" : "null,\"_a\":", m->acodec, m->sample_rate, m->channels, (long long)m->audio_start_us);
}

/* ------------------------------------------------------------------ hwcaps */

/* first of the encoder's pixel formats that is 8-bit 4:2:0 (yuv420p preferred, then nv12) */
static enum AVPixelFormat pick_pix_fmt(const AVCodec *c) {
    const void *cfg = NULL; int n = 0;
    if (avcodec_get_supported_config(NULL, c, AV_CODEC_CONFIG_PIX_FORMAT, 0, &cfg, &n) < 0 || !cfg || n <= 0) return AV_PIX_FMT_YUV420P;
    const enum AVPixelFormat *f = cfg;
    for (int i = 0; i < n; i++) if (f[i] == AV_PIX_FMT_YUV420P) return f[i];
    for (int i = 0; i < n; i++) if (f[i] == AV_PIX_FMT_NV12) return f[i];
    return f[0];
}

static const char *const enc_pref[] = { "h264_nvenc", "h264_amf", "h264_qsv", "h264_mf", "libopenh264", NULL };

static int try_encoder(const char *name, char *why, size_t cap) {
    const AVCodec *c = avcodec_find_encoder_by_name(name);
    if (!c) { snprintf(why, cap, "not in build"); return 0; }
    AVCodecContext *cc = avcodec_alloc_context3(c);
    cc->width = 320; cc->height = 240; cc->time_base = (AVRational){ 1, 30 }; cc->framerate = (AVRational){ 30, 1 };
    cc->pix_fmt = pick_pix_fmt(c);
    cc->bit_rate = 500000;
    int r = avcodec_open2(cc, c, NULL);
    int ok = 0;
    if (r < 0) { char e[128]; av_strerror(r, e, sizeof e); snprintf(why, cap, "open: %s", e); }
    else {
        AVFrame *f = av_frame_alloc(); f->format = cc->pix_fmt; f->width = 320; f->height = 240;
        AVPacket *p = av_packet_alloc();
        if (av_frame_get_buffer(f, 0) >= 0) {
            int got = 0, i;
            for (i = 0; i < 8 && r >= 0; i++) {
                if (av_frame_make_writable(f) < 0) break;
                for (int pl = 0; pl < 4 && f->data[pl]; pl++) memset(f->data[pl], 64 + i * 8, (size_t)f->linesize[pl] * (pl ? 120 : 240));
                f->pts = i;
                r = avcodec_send_frame(cc, f);
                while (r >= 0 && avcodec_receive_packet(cc, p) >= 0) { got++; av_packet_unref(p); }
                if (r == AVERROR(EAGAIN)) r = 0;
            }
            if (r >= 0) { avcodec_send_frame(cc, NULL); while (avcodec_receive_packet(cc, p) >= 0) { got++; av_packet_unref(p); } }
            ok = r >= 0 && got > 0;
            if (!ok) { char e[128] = "no packets"; if (r < 0) av_strerror(r, e, sizeof e); snprintf(why, cap, "encode: %s", e); }
        }
        av_packet_free(&p); av_frame_free(&f);
    }
    avcodec_free_context(&cc);
    return ok;
}

void bb_hwcaps_probe(bb_hwcaps *caps) {
    memset(caps, 0, sizeof *caps);
    enum AVHWDeviceType t = AV_HWDEVICE_TYPE_NONE;
    while ((t = av_hwdevice_iterate_types(t)) != AV_HWDEVICE_TYPE_NONE) {
        AVBufferRef *dev = NULL;
        if (av_hwdevice_ctx_create(&dev, t, NULL, NULL, 0) >= 0) {
            size_t l = strlen(caps->hw_decoders);
            snprintf(caps->hw_decoders + l, sizeof caps->hw_decoders - l, "%s%s", l ? "," : "", av_hwdevice_get_type_name(t));
            av_buffer_unref(&dev);
        }
    }
    for (int i = 0; enc_pref[i]; i++) {
        char why[128];
        if (try_encoder(enc_pref[i], why, sizeof why)) {
            size_t l = strlen(caps->encoders_ok);
            snprintf(caps->encoders_ok + l, sizeof caps->encoders_ok - l, "%s%s", l ? "," : "", enc_pref[i]);
            if (!caps->selected_encoder[0]) snprintf(caps->selected_encoder, sizeof caps->selected_encoder, "%s", enc_pref[i]);
        } else {
            size_t l = strlen(caps->encoders_failed);
            snprintf(caps->encoders_failed + l, sizeof caps->encoders_failed - l, "%s%s:%s", l ? ";" : "", enc_pref[i], why);
        }
    }
}

/* ------------------------------------------------------------------ decoder */

struct bb_decoder {
    AVFormatContext *fc;
    AVCodecContext *cc;
    AVBufferRef *hwdev;
    int vi;
    AVStream *st;
    AVPacket *pkt;
    AVFrame *frame, *sw;
    struct SwsContext *sws;
    int rotation;
    bb_decode_opts opts;
    uint8_t *rgba, *rot;
    int out_w, out_h;          /* scaled (pre-rotation) */
    int64_t index;
    int64_t seek_target;       /* us, or INT64_MIN */
    int64_t seek_backoff;      /* us: extra pre-roll when the keyframe found was after the target (open GOP / RASL) */
    bool first_after_seek;
    bool eof;
    AVFrame *pending;          /* frame held back while searching for seek target */
    char hwname[32];
    int64_t hw_frames, sw_frames;   /* frames actually delivered by the hardware path vs software */
};

static enum AVPixelFormat hw_pix_fmt = AV_PIX_FMT_NONE;   /* per-process; prototype uses one decoder at a time */
static enum AVPixelFormat get_hw_format(AVCodecContext *ctx, const enum AVPixelFormat *fmts) {
    (void)ctx;
    for (const enum AVPixelFormat *p = fmts; *p != AV_PIX_FMT_NONE; p++) if (*p == hw_pix_fmt) return *p;
    return fmts[0];   /* hardware path refused: software fallback for this stream */
}

static void try_hw(bb_decoder *d, const AVCodec *codec) {
    static const enum AVHWDeviceType order[] = {
#ifdef _WIN32
        AV_HWDEVICE_TYPE_D3D11VA, AV_HWDEVICE_TYPE_CUDA, AV_HWDEVICE_TYPE_DXVA2,
#else
        AV_HWDEVICE_TYPE_VAAPI, AV_HWDEVICE_TYPE_CUDA, AV_HWDEVICE_TYPE_VULKAN,
#endif
        AV_HWDEVICE_TYPE_NONE };
    for (int i = 0; order[i] != AV_HWDEVICE_TYPE_NONE; i++) {
        for (int k = 0;; k++) {
            const AVCodecHWConfig *cfg = avcodec_get_hw_config(codec, k);
            if (!cfg) break;
            if (!(cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) || cfg->device_type != order[i]) continue;
            if (av_hwdevice_ctx_create(&d->hwdev, order[i], NULL, NULL, 0) < 0) break;
            hw_pix_fmt = cfg->pix_fmt;
            d->cc->hw_device_ctx = av_buffer_ref(d->hwdev);
            d->cc->get_format = get_hw_format;
            snprintf(d->hwname, sizeof d->hwname, "%s", av_hwdevice_get_type_name(order[i]));
            return;
        }
    }
}

bb_decoder *bb_decoder_open(const char *path, const bb_decode_opts *o, char *err, size_t errcap) {
    bb_decoder *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    if (o) d->opts = *o;
    snprintf(d->hwname, sizeof d->hwname, "none");
    d->seek_target = INT64_MIN;
    int r = avformat_open_input(&d->fc, path, NULL, NULL);
    if (r < 0) { set_err(err, errcap, "open %s: %s", r, path); free(d); return NULL; }
    if ((r = avformat_find_stream_info(d->fc, NULL)) < 0) { set_err(err, errcap, "info %s: %s", r, path); bb_decoder_close(d); return NULL; }
    const AVCodec *codec = NULL;
    d->vi = av_find_best_stream(d->fc, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (d->vi < 0 || !codec) { set_err(err, errcap, "no video stream in %s%s", 0, path); bb_decoder_close(d); return NULL; }
    d->st = d->fc->streams[d->vi];
    d->rotation = stream_rotation(d->st);
    d->cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(d->cc, d->st->codecpar);
    d->cc->pkt_timebase = d->st->time_base;
    d->cc->thread_count = d->opts.threads;
    if (d->opts.hw == BB_HW_AUTO) try_hw(d, codec);
    if ((r = avcodec_open2(d->cc, codec, NULL)) < 0) {
        if (d->hwdev) {   /* CPU fallback */
            avcodec_free_context(&d->cc); av_buffer_unref(&d->hwdev); snprintf(d->hwname, sizeof d->hwname, "none");
            d->cc = avcodec_alloc_context3(codec); avcodec_parameters_to_context(d->cc, d->st->codecpar);
            d->cc->pkt_timebase = d->st->time_base; d->cc->thread_count = d->opts.threads;
            r = avcodec_open2(d->cc, codec, NULL);
        }
        if (r < 0) { set_err(err, errcap, "decoder %s: %s", r, codec->name); bb_decoder_close(d); return NULL; }
    }
    d->pkt = av_packet_alloc(); d->frame = av_frame_alloc(); d->sw = av_frame_alloc();
    return d;
}

const char *bb_decoder_hw(const bb_decoder *d) { return d->hwname; }
void bb_decoder_frame_paths(const bb_decoder *d, int64_t *hw, int64_t *sw) { if (hw) *hw = d->hw_frames; if (sw) *sw = d->sw_frames; }

static int seek_raw(bb_decoder *d, int64_t t_us) {
    if (t_us < 0) t_us = 0;
    int64_t ts = av_rescale_q(t_us, US, d->st->time_base);
    if (d->st->start_time != AV_NOPTS_VALUE) ts += d->st->start_time;
    int r = av_seek_frame(d->fc, d->vi, ts, AVSEEK_FLAG_BACKWARD);
    if (r < 0) return BB_ERR_FORMAT;
    avcodec_flush_buffers(d->cc);
    d->eof = false;
    d->index = 0;
    if (d->pending) av_frame_free(&d->pending);
    d->first_after_seek = true;
    return BB_OK;
}

int bb_decoder_seek(bb_decoder *d, int64_t t_us) {
    d->seek_backoff = 0;
    d->seek_target = t_us;
    return seek_raw(d, t_us);
}

static int decode_raw(bb_decoder *d, AVFrame *out) {
    for (;;) {
        int r = avcodec_receive_frame(d->cc, out);
        if (r >= 0) return 1;
        if (r == AVERROR_EOF) return 0;
        if (r != AVERROR(EAGAIN)) return BB_ERR_CODEC;
        if (d->eof) return 0;
        r = av_read_frame(d->fc, d->pkt);
        if (r < 0) { d->eof = true; avcodec_send_packet(d->cc, NULL); continue; }
        if (d->pkt->stream_index == d->vi) {
            r = avcodec_send_packet(d->cc, d->pkt);
            if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_INVALIDDATA) { av_packet_unref(d->pkt); return BB_ERR_CODEC; }
        }
        av_packet_unref(d->pkt);
    }
}

static int64_t frame_us(bb_decoder *d, const AVFrame *f) {
    int64_t p = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    if (p == AV_NOPTS_VALUE) return 0;
    if (d->st->start_time != AV_NOPTS_VALUE) p -= d->st->start_time;
    return av_rescale_q_rnd(p, d->st->time_base, US, AV_ROUND_DOWN);
}

static int convert(bb_decoder *d, AVFrame *src, bb_frame *f) {
    AVFrame *in = src;
    if (src->hw_frames_ctx) d->hw_frames++; else d->sw_frames++;
    if (src->hw_frames_ctx) {
        av_frame_unref(d->sw);
        if (av_hwframe_transfer_data(d->sw, src, 0) < 0) return BB_ERR_CODEC;
        d->sw->pts = src->pts;
        in = d->sw;
    }
    int w = in->width, h = in->height;
    int mw = d->opts.max_width, mh = d->opts.max_height;
    bool swap = d->opts.apply_rotation && (d->rotation == 90 || d->rotation == 270);
    if (swap) { int t = mw; mw = mh; mh = t; }
    int ow = w, oh = h;
    if (mw > 0 && ow > mw) { oh = (int)((int64_t)oh * mw / ow); ow = mw; }
    if (mh > 0 && oh > mh) { ow = (int)((int64_t)ow * mh / oh); oh = mh; }
    ow &= ~1; oh &= ~1; if (ow < 2) ow = 2; if (oh < 2) oh = 2;
    if (ow != d->out_w || oh != d->out_h || !d->rgba) {
        av_free(d->rgba); av_free(d->rot);
        d->rgba = av_malloc((size_t)ow * oh * 4); d->rot = av_malloc((size_t)ow * oh * 4);
        d->out_w = ow; d->out_h = oh;
    }
    d->sws = sws_getCachedContext(d->sws, w, h, (enum AVPixelFormat)in->format, ow, oh, AV_PIX_FMT_RGBA, SWS_BILINEAR, NULL, NULL, NULL);
    if (!d->sws) return BB_ERR_INTERNAL;
    uint8_t *dst[4] = { d->rgba }; int ls[4] = { ow * 4 };
    sws_scale(d->sws, (const uint8_t *const *)in->data, in->linesize, 0, h, dst, ls);
    f->rgba = d->rgba; f->width = ow; f->height = oh; f->stride = ow * 4;
    if (d->opts.apply_rotation && d->rotation) {   /* rotate RGBA for display */
        const uint32_t *s = (const uint32_t *)d->rgba; uint32_t *t = (uint32_t *)d->rot;
        int rw = swap ? oh : ow, rh = swap ? ow : oh;
        for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
            int tx, ty;
            if (d->rotation == 90) { tx = oh - 1 - y; ty = x; }
            else if (d->rotation == 270) { tx = y; ty = ow - 1 - x; }
            else { tx = ow - 1 - x; ty = oh - 1 - y; }
            t[ty * rw + tx] = s[y * ow + x];
        }
        f->rgba = d->rot; f->width = rw; f->height = rh; f->stride = rw * 4;
    }
    return BB_OK;
}

int bb_decoder_next(bb_decoder *d, bb_frame *f) {
    memset(f, 0, sizeof *f);
    for (;;) {
        AVFrame *cur;
        if (d->seek_target == INT64_MIN && d->pending) { cur = d->pending; d->pending = NULL; }
        else {
            int r = decode_raw(d, d->frame);
            if (r < 0) return r;
            if (r == 0) {
                if (d->pending) { cur = d->pending; d->pending = NULL; d->seek_target = INT64_MIN; }
                else return 0;
            } else cur = d->frame;
        }
        int64_t t = frame_us(d, cur);
        if (d->seek_target != INT64_MIN && d->first_after_seek) {
            d->first_after_seek = false;
            /* Open-GOP streams (HEVC CRA, H.264 recovery points): leading pictures of the keyframe we
             * landed on are dropped after a seek, so the first output can be later than the target.
             * Seek again further back (0.5 s, doubling, up to 16 s) until a frame at/before it appears. */
            if (t > d->seek_target && d->seek_target > 0 && d->seek_backoff < 16000000) {
                d->seek_backoff = d->seek_backoff ? d->seek_backoff * 2 : 500000;
                av_frame_unref(cur);
                if (seek_raw(d, d->seek_target - d->seek_backoff) != BB_OK) return BB_ERR_FORMAT;
                continue;
            }
        }
        if (d->seek_target != INT64_MIN) {
            /* keep the last frame with pts <= target; emit it once the next frame passes the target */
            if (t <= d->seek_target) {
                if (!d->pending) d->pending = av_frame_alloc();
                av_frame_unref(d->pending); av_frame_move_ref(d->pending, cur);
                continue;
            }
            d->seek_target = INT64_MIN;
            if (d->pending) {   /* emit pending now, keep current for the next call */
                AVFrame *next = av_frame_alloc(); av_frame_move_ref(next, cur);
                AVFrame *emit = d->pending; d->pending = next;
                int64_t et = frame_us(d, emit);
                int r = convert(d, emit, f);
                f->pts_us = et; f->duration_us = av_rescale_q(emit->duration, d->st->time_base, US); f->index = d->index++;
                av_frame_free(&emit);
                return r < 0 ? r : 1;
            }
        }
        int r = convert(d, cur, f);
        f->pts_us = t; f->duration_us = av_rescale_q(cur->duration, d->st->time_base, US); f->index = d->index++;
        if (cur != d->frame) av_frame_free(&cur); else av_frame_unref(cur);
        return r < 0 ? r : 1;
    }
}

void bb_decoder_close(bb_decoder *d) {
    if (!d) return;
    av_frame_free(&d->frame); av_frame_free(&d->sw); av_frame_free(&d->pending); av_packet_free(&d->pkt);
    avcodec_free_context(&d->cc); avformat_close_input(&d->fc); av_buffer_unref(&d->hwdev);
    sws_freeContext(d->sws); av_free(d->rgba); av_free(d->rot);
    free(d);
}

int bb_decode_frame_at(const char *path, int64_t t_us, uint8_t **rgba, int *w, int *h) {
    char e[256];
    bb_decoder *d = bb_decoder_open(path, &(bb_decode_opts){ .apply_rotation = true }, e, sizeof e);
    if (!d) return BB_ERR_IO;
    bb_frame f;
    int r = bb_decoder_seek(d, t_us);
    if (r == BB_OK) r = bb_decoder_next(d, &f);
    if (r == 1) {
        *w = f.width; *h = f.height; *rgba = av_malloc((size_t)f.width * f.height * 4);
        for (int y = 0; y < f.height; y++) memcpy(*rgba + (size_t)y * f.width * 4, f.rgba + (size_t)y * f.stride, (size_t)f.width * 4);
        r = BB_OK;
    } else if (r == 0) r = BB_ERR_FORMAT;
    bb_decoder_close(d);
    return r;
}

/* ------------------------------------------------------------------ audio */

typedef int (*audio_sink)(void *user, const float *mono, int n);

static int decode_audio(const char *src, int rate, bb_job *job, audio_sink sink, void *user, int64_t *total_samples_hint) {
    AVFormatContext *fc = NULL;
    int r = avformat_open_input(&fc, src, NULL, NULL);
    if (r < 0) { JOB_ERR(job, "open failed: %s", src); return BB_ERR_IO; }
    if (avformat_find_stream_info(fc, NULL) < 0) { avformat_close_input(&fc); return BB_ERR_FORMAT; }
    const AVCodec *codec = NULL;
    int ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (ai < 0) { JOB_ERR(job, "no audio stream"); avformat_close_input(&fc); return BB_ERR_FORMAT; }
    if (total_samples_hint) *total_samples_hint = fc->duration > 0 ? av_rescale(fc->duration, rate, AV_TIME_BASE) : 0;
    AVCodecContext *cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(cc, fc->streams[ai]->codecpar);
    if ((r = avcodec_open2(cc, codec, NULL)) < 0) { avcodec_free_context(&cc); avformat_close_input(&fc); return BB_ERR_CODEC; }
    SwrContext *swr = NULL;
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
    swr_alloc_set_opts2(&swr, &mono, AV_SAMPLE_FMT_FLT, rate, &cc->ch_layout, cc->sample_fmt, cc->sample_rate, 0, NULL);
    if (!swr || swr_init(swr) < 0) { swr_free(&swr); avcodec_free_context(&cc); avformat_close_input(&fc); return BB_ERR_INTERNAL; }
    AVPacket *pkt = av_packet_alloc(); AVFrame *fr = av_frame_alloc();
    float *buf = NULL; int bufcap = 0;
    int64_t dur = fc->duration > 0 ? fc->duration : 1;
    int ret = BB_OK; bool eof = false;
    while (ret == BB_OK) {
        if (job && job->cancel) { ret = BB_ERR_CANCELLED; break; }
        if (!eof) {
            r = av_read_frame(fc, pkt);
            if (r < 0) { eof = true; avcodec_send_packet(cc, NULL); }
            else {
                if (pkt->stream_index == ai) {
                    avcodec_send_packet(cc, pkt);   /* corrupt packets are skipped by the decoder */
                    if (job && pkt->pts != AV_NOPTS_VALUE) job->progress = (float)av_rescale_q(pkt->pts, fc->streams[ai]->time_base, US) / (float)dur;
                }
                av_packet_unref(pkt);
            }
        }
        while ((r = avcodec_receive_frame(cc, fr)) >= 0) {
            int out_n = swr_get_out_samples(swr, fr->nb_samples);
            if (out_n > bufcap) { bufcap = out_n; buf = realloc(buf, sizeof(float) * (size_t)bufcap); }
            uint8_t *o[1] = { (uint8_t *)buf };
            int got = swr_convert(swr, o, out_n, (const uint8_t **)fr->extended_data, fr->nb_samples);
            if (got > 0 && sink(user, buf, got) != BB_OK) { ret = BB_ERR_DISK_FULL; break; }
            av_frame_unref(fr);
        }
        if (r == AVERROR_EOF) break;
    }
    if (ret == BB_OK) {   /* flush resampler */
        int out_n = swr_get_out_samples(swr, 0);
        if (out_n > 0) {
            if (out_n > bufcap) { bufcap = out_n; buf = realloc(buf, sizeof(float) * (size_t)bufcap); }
            uint8_t *o[1] = { (uint8_t *)buf };
            int got = swr_convert(swr, o, out_n, NULL, 0);
            if (got > 0) sink(user, buf, got);
        }
    }
    free(buf); av_frame_free(&fr); av_packet_free(&pkt); swr_free(&swr); avcodec_free_context(&cc); avformat_close_input(&fc);
    if (job && ret == BB_OK) job->progress = 1;
    return ret;
}

typedef struct { FILE *f; int64_t samples, bytes; bb_job *job; } wav_sink;
static int wav_write(void *u, const float *s, int n) {
    wav_sink *w = u;
    int16_t tmp[4096];
    for (int i = 0; i < n;) {
        int k = n - i < 4096 ? n - i : 4096;
        for (int j = 0; j < k; j++) { float v = s[i + j]; v = v > 1 ? 1 : v < -1 ? -1 : v; tmp[j] = (int16_t)lrintf(v * 32767.0f); }
        if (w->job && w->job->out_bytes_limit > 0 && w->bytes + k * 2 > w->job->out_bytes_limit) return BB_ERR_DISK_FULL;
        if (fwrite(tmp, 2, (size_t)k, w->f) != (size_t)k) return BB_ERR_DISK_FULL;
        w->bytes += k * 2; w->samples += k; i += k;
    }
    return BB_OK;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static FILE *open_utf8(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *p = widen(path), m[8]; MultiByteToWideChar(CP_UTF8, 0, mode, -1, m, 8);
    FILE *f = p ? _wfopen(p, m) : NULL; free(p); return f;
#else
    return fopen(path, mode);
#endif
}

int bb_audio_extract_wav(const char *src, const char *dst, int rate, bb_job *job) {
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s.part", dst);
    wav_sink w = { open_utf8(tmp, "wb"), 0, 0, job };
    if (!w.f) { JOB_ERR(job, "cannot create %s", tmp); return BB_ERR_IO; }
    uint8_t hdr[44] = { 0 };
    fwrite(hdr, 1, 44, w.f);
    int r = decode_audio(src, rate, job, wav_write, &w, NULL);
    if (r == BB_OK) {
        memcpy(hdr, "RIFF", 4); put32(hdr + 4, (uint32_t)(36 + w.bytes)); memcpy(hdr + 8, "WAVEfmt ", 8);
        put32(hdr + 16, 16); hdr[20] = 1; hdr[22] = 1; put32(hdr + 24, (uint32_t)rate); put32(hdr + 28, (uint32_t)rate * 2);
        hdr[32] = 2; hdr[34] = 16; memcpy(hdr + 36, "data", 4); put32(hdr + 40, (uint32_t)w.bytes);
        fseek(w.f, 0, SEEK_SET);
        if (fwrite(hdr, 1, 44, w.f) != 44) r = BB_ERR_DISK_FULL;
    }
    if (fflush(w.f) != 0) r = r ? r : BB_ERR_DISK_FULL;
    fclose(w.f);
    if (r != BB_OK) { remove_file(tmp); if (r == BB_ERR_DISK_FULL) JOB_ERR(job, "write failed (disk full)"); return r; }
    return bb_atomic_rename(tmp, dst);
}

typedef struct { float *peaks; int count; int64_t total, pos; } wf_sink;
static int wf_write(void *u, const float *s, int n) {
    wf_sink *w = u;
    for (int i = 0; i < n; i++, w->pos++) {
        int64_t b = w->total > 0 ? w->pos * w->count / w->total : 0;
        if (b >= w->count) b = w->count - 1;
        float v = fabsf(s[i]);
        if (v > w->peaks[b]) w->peaks[b] = v;
    }
    return BB_OK;
}
int bb_audio_waveform(const char *src, float *peaks, int count, bb_job *job) {
    memset(peaks, 0, sizeof(float) * (size_t)count);
    wf_sink w = { peaks, count, 0, 0 };
    /* 8 kHz is enough for an envelope; the hint gives bucket mapping. */
    AVFormatContext *fc = NULL;
    if (avformat_open_input(&fc, src, NULL, NULL) < 0) return BB_ERR_IO;
    avformat_find_stream_info(fc, NULL);
    w.total = fc->duration > 0 ? av_rescale(fc->duration, 8000, AV_TIME_BASE) : 1;
    avformat_close_input(&fc);
    return decode_audio(src, 8000, job, wf_write, &w, NULL);
}

/* ------------------------------------------------------------------ render graph */

/* filtergraph escaping for a path inside a filter option */
static void esc_path(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (const char *p = in; *p && o + 4 < cap; p++) {
        char c = *p == '\\' ? '/' : *p;
        if (c == ':' || c == '\'' || c == ',' || c == ';' || c == '[' || c == ']') { out[o++] = '\\'; out[o++] = '\\'; }
        out[o++] = c;
    }
    out[o] = 0;
}

/* The ONE description shared by preview and export. */
static void graph_spec(const bb_render_desc *d, int rotation, int dw, int dh, char *spec, size_t cap, const char *final_fmt) {
    int W = d->out_w ? d->out_w : dw, H = d->out_h ? d->out_h : dh;
    W &= ~1; H &= ~1;
    char rot[64] = "";
    if (rotation == 90) snprintf(rot, sizeof rot, "transpose=clock,");
    else if (rotation == 270) snprintf(rot, sizeof rot, "transpose=cclock,");
    else if (rotation == 180) snprintf(rot, sizeof rot, "hflip,vflip,");
    char fit[256];
    if (d->fit_pad) snprintf(fit, sizeof fit, "scale=%d:%d:force_original_aspect_ratio=decrease:flags=bicubic,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black", W, H, W, H);
    else snprintf(fit, sizeof fit, "scale=%d:%d:force_original_aspect_ratio=increase:flags=bicubic,crop=%d:%d", W, H, W, H);
    char ass[1200] = "";
    if (d->ass_path) {
        char a[512], f[512];
        esc_path(d->ass_path, a, sizeof a);
        esc_path(d->fonts_dir ? d->fonts_dir : ".", f, sizeof f);
        snprintf(ass, sizeof ass, ",ass=filename=%s:fontsdir=%s:shaping=complex", a, f);
    }
    snprintf(spec, cap, "%s%s,setsar=1,format=yuv420p%s,format=%s", rot, fit, ass, final_fmt);
}

typedef struct graph {
    AVFilterGraph *g;
    AVFilterContext *src, *sink;
} graph;

static int graph_open(graph *gr, const char *spec, const AVCodecContext *dec, AVRational tb, AVRational sar) {
    memset(gr, 0, sizeof *gr);
    gr->g = avfilter_graph_alloc();
    char args[256];
    snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=%d/%d:pixel_aspect=%d/%d",
             dec->width, dec->height, dec->pix_fmt, tb.num, tb.den, sar.num > 0 ? sar.num : 1, sar.den > 0 ? sar.den : 1);
    int r = avfilter_graph_create_filter(&gr->src, avfilter_get_by_name("buffer"), "in", args, NULL, gr->g);
    if (r >= 0) r = avfilter_graph_create_filter(&gr->sink, avfilter_get_by_name("buffersink"), "out", NULL, NULL, gr->g);
    if (r < 0) return r;
    AVFilterInOut *outs = avfilter_inout_alloc(), *ins = avfilter_inout_alloc();
    outs->name = av_strdup("in"); outs->filter_ctx = gr->src; outs->pad_idx = 0; outs->next = NULL;
    ins->name = av_strdup("out"); ins->filter_ctx = gr->sink; ins->pad_idx = 0; ins->next = NULL;
    r = avfilter_graph_parse_ptr(gr->g, spec, &ins, &outs, NULL);
    avfilter_inout_free(&ins); avfilter_inout_free(&outs);
    if (r >= 0) r = avfilter_graph_config(gr->g, NULL);
    return r;
}
static void graph_close(graph *gr) { avfilter_graph_free(&gr->g); }

/* Minimal source opener shared by export and preview (software decode for determinism). */
typedef struct src_ctx {
    AVFormatContext *fc;
    AVCodecContext *vdec, *adec;
    int vi, ai;
    int rotation, dw, dh;
} src_ctx;

static int src_open(src_ctx *s, const char *path, bool want_audio, char *err, size_t cap) {
    memset(s, 0, sizeof *s); s->vi = s->ai = -1;
    int r = avformat_open_input(&s->fc, path, NULL, NULL);
    if (r < 0) { set_err(err, cap, "open %s: %s", r, path); return BB_ERR_IO; }
    if (avformat_find_stream_info(s->fc, NULL) < 0) { snprintf(err, cap, "stream info failed"); return BB_ERR_FORMAT; }
    const AVCodec *vc = NULL, *ac = NULL;
    s->vi = av_find_best_stream(s->fc, AVMEDIA_TYPE_VIDEO, -1, -1, &vc, 0);
    if (s->vi < 0) { snprintf(err, cap, "no video"); return BB_ERR_FORMAT; }
    s->vdec = avcodec_alloc_context3(vc);
    avcodec_parameters_to_context(s->vdec, s->fc->streams[s->vi]->codecpar);
    s->vdec->pkt_timebase = s->fc->streams[s->vi]->time_base;
    if (avcodec_open2(s->vdec, vc, NULL) < 0) { snprintf(err, cap, "no decoder"); return BB_ERR_CODEC; }
    AVStream *st = s->fc->streams[s->vi];
    s->rotation = stream_rotation(st);
    AVRational sar = st->codecpar->sample_aspect_ratio.num > 0 ? st->codecpar->sample_aspect_ratio : (AVRational){ 1, 1 };
    s->dw = (int)av_rescale(st->codecpar->width, sar.num, sar.den); s->dh = st->codecpar->height;
    if (s->rotation == 90 || s->rotation == 270) { int t = s->dw; s->dw = s->dh; s->dh = t; }
    if (want_audio) {
        s->ai = av_find_best_stream(s->fc, AVMEDIA_TYPE_AUDIO, -1, -1, &ac, 0);
        if (s->ai >= 0 && ac) {
            s->adec = avcodec_alloc_context3(ac);
            avcodec_parameters_to_context(s->adec, s->fc->streams[s->ai]->codecpar);
            s->adec->pkt_timebase = s->fc->streams[s->ai]->time_base;
            if (avcodec_open2(s->adec, ac, NULL) < 0) avcodec_free_context(&s->adec);
        }
    }
    return BB_OK;
}
static void src_close(src_ctx *s) { avcodec_free_context(&s->vdec); avcodec_free_context(&s->adec); avformat_close_input(&s->fc); }

int bb_render_preview_frame(const bb_render_desc *d, int64_t t_us, uint8_t **rgba, int *w, int *h) {
    char err[256];
    src_ctx s;
    int ret = src_open(&s, d->src, false, err, sizeof err);
    if (ret != BB_OK) { src_close(&s); return ret; }
    AVStream *st = s.fc->streams[s.vi];
    int64_t ts = av_rescale_q(t_us, US, st->time_base) + (st->start_time != AV_NOPTS_VALUE ? st->start_time : 0);
    av_seek_frame(s.fc, s.vi, ts, AVSEEK_FLAG_BACKWARD);
    avcodec_flush_buffers(s.vdec);
    char spec[2048]; graph_spec(d, s.rotation, s.dw, s.dh, spec, sizeof spec, "rgba");
    graph gr;
    if (graph_open(&gr, spec, s.vdec, st->time_base, st->codecpar->sample_aspect_ratio) < 0) { graph_close(&gr); src_close(&s); return BB_ERR_INTERNAL; }
    AVPacket *pkt = av_packet_alloc(); AVFrame *fr = av_frame_alloc(), *best = av_frame_alloc(), *out = av_frame_alloc();
    bool have = false, eof = false; ret = BB_ERR_FORMAT;
    for (;;) {
        int r = avcodec_receive_frame(s.vdec, fr);
        if (r >= 0) {
            int64_t p = fr->best_effort_timestamp - (st->start_time != AV_NOPTS_VALUE ? st->start_time : 0);
            int64_t fu = av_rescale_q_rnd(p, st->time_base, US, AV_ROUND_DOWN);
            if (fu <= t_us || !have) { av_frame_unref(best); av_frame_move_ref(best, fr); have = true; if (fu <= t_us) continue; }
            break;
        }
        if (r == AVERROR_EOF) break;
        if (eof) break;
        if (av_read_frame(s.fc, pkt) < 0) { eof = true; avcodec_send_packet(s.vdec, NULL); continue; }
        if (pkt->stream_index == s.vi) avcodec_send_packet(s.vdec, pkt);
        av_packet_unref(pkt);
    }
    if (have) {
        best->pts = best->best_effort_timestamp;
        /* The ASS renderer uses the frame's pts in the buffer time base: keep source timeline. */
        if (st->start_time != AV_NOPTS_VALUE) best->pts -= st->start_time;
        if (av_buffersrc_add_frame(gr.src, best) >= 0 && av_buffersrc_add_frame(gr.src, NULL) >= 0 &&
            av_buffersink_get_frame(gr.sink, out) >= 0) {
            *w = out->width; *h = out->height;
            *rgba = av_malloc((size_t)out->width * out->height * 4);
            for (int y = 0; y < out->height; y++) memcpy(*rgba + (size_t)y * out->width * 4, out->data[0] + (size_t)y * out->linesize[0], (size_t)out->width * 4);
            ret = BB_OK;
        } else ret = BB_ERR_INTERNAL;
    }
    av_frame_free(&fr); av_frame_free(&best); av_frame_free(&out); av_packet_free(&pkt);
    graph_close(&gr); src_close(&s);
    return ret;
}

/* ------------------------------------------------------------------ persistent preview */

struct bb_preview {
    src_ctx s;
    graph gr;
    AVPacket *pkt;
    AVFrame *held, *ahead, *out;
    int64_t held_t, ahead_t;   /* us; INT64_MIN = none */
    int64_t shown_t;           /* held_t last rendered */
    int64_t start;             /* stream start_time in stream tb */
    bool eof;
    uint8_t *rgba; int w, h;
};

bb_preview *bb_preview_open(const bb_render_desc *d, char *err, size_t cap) {
    bb_preview *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    if (src_open(&p->s, d->src, false, err, cap) != BB_OK) { src_close(&p->s); free(p); return NULL; }
    AVStream *st = p->s.fc->streams[p->s.vi];
    p->start = st->start_time != AV_NOPTS_VALUE ? st->start_time : 0;
    char spec[2048]; graph_spec(d, p->s.rotation, p->s.dw, p->s.dh, spec, sizeof spec, "rgba");
    if (graph_open(&p->gr, spec, p->s.vdec, st->time_base, st->codecpar->sample_aspect_ratio) < 0) {
        snprintf(err, cap, "filter graph failed: %s", spec); graph_close(&p->gr); src_close(&p->s); free(p); return NULL;
    }
    p->pkt = av_packet_alloc(); p->held = av_frame_alloc(); p->ahead = av_frame_alloc(); p->out = av_frame_alloc();
    p->held_t = p->ahead_t = p->shown_t = INT64_MIN;
    return p;
}

int64_t bb_preview_duration_us(const bb_preview *p) { return p->s.fc->duration > 0 ? p->s.fc->duration : 0; }

static int pv_decode(bb_preview *p, AVFrame *f) {   /* next decoded frame: 1, 0 eof */
    for (;;) {
        int r = avcodec_receive_frame(p->s.vdec, f);
        if (r >= 0) return 1;
        if (r == AVERROR_EOF || p->eof) return 0;
        if (av_read_frame(p->s.fc, p->pkt) < 0) { p->eof = true; avcodec_send_packet(p->s.vdec, NULL); continue; }
        if (p->pkt->stream_index == p->s.vi) avcodec_send_packet(p->s.vdec, p->pkt);
        av_packet_unref(p->pkt);
    }
}

int bb_preview_frame_at(bb_preview *p, int64_t t, const uint8_t **rgba, int *w, int *h) {
    AVStream *st = p->s.fc->streams[p->s.vi];
    int64_t backoff = 0;
    bool seek = p->held_t == INT64_MIN || t < p->held_t || t > p->held_t + 2000000;
    for (int attempt = 0; attempt < 8; attempt++) {
        if (seek) {
            int64_t ts = av_rescale_q(CUI_MAX64(t - backoff, 0), US, st->time_base) + p->start;
            av_seek_frame(p->s.fc, p->s.vi, ts, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(p->s.vdec);
            p->eof = false;
            av_frame_unref(p->held); av_frame_unref(p->ahead);
            p->held_t = p->ahead_t = INT64_MIN;
        }
        for (;;) {   /* advance until the look-ahead frame is past t */
            if (p->ahead_t == INT64_MIN) {
                if (pv_decode(p, p->ahead) != 1) break;
                p->ahead_t = av_rescale_q_rnd(p->ahead->best_effort_timestamp - p->start, st->time_base, US, AV_ROUND_DOWN);
            }
            if (p->ahead_t > t) break;
            av_frame_unref(p->held); av_frame_move_ref(p->held, p->ahead);
            p->held_t = p->ahead_t; p->ahead_t = INT64_MIN;
        }
        if (p->held_t != INT64_MIN) break;
        /* nothing at/before t after this keyframe (open GOP leading pictures): back off */
        backoff = backoff ? backoff * 2 : 500000;
        seek = true;
        if (t - backoff < -16000000) return BB_ERR_FORMAT;
    }
    if (p->held_t == INT64_MIN) return BB_ERR_FORMAT;
    if (p->held_t != p->shown_t || !p->rgba) {
        AVFrame *f = av_frame_clone(p->held);
        f->pts = f->best_effort_timestamp - p->start;
        int r = av_buffersrc_add_frame(p->gr.src, f);
        av_frame_free(&f);
        if (r < 0) return BB_ERR_INTERNAL;
        av_frame_unref(p->out);
        if (av_buffersink_get_frame(p->gr.sink, p->out) < 0) return BB_ERR_INTERNAL;
        if (p->out->width != p->w || p->out->height != p->h || !p->rgba) { av_free(p->rgba); p->w = p->out->width; p->h = p->out->height; p->rgba = av_malloc((size_t)p->w * p->h * 4); }
        for (int y = 0; y < p->h; y++) memcpy(p->rgba + (size_t)y * p->w * 4, p->out->data[0] + (size_t)y * p->out->linesize[0], (size_t)p->w * 4);
        p->shown_t = p->held_t;
    }
    *rgba = p->rgba; *w = p->w; *h = p->h;
    return BB_OK;
}

void bb_preview_close(bb_preview *p) {
    if (!p) return;
    av_packet_free(&p->pkt); av_frame_free(&p->ahead); av_frame_free(&p->held); av_frame_free(&p->out);
    graph_close(&p->gr); src_close(&p->s); av_free(p->rgba); free(p);
}

/* ------------------------------------------------------------------ export */

typedef struct limit_io { AVIOContext *real; int64_t written, limit; bool full; } limit_io;
static int limit_write(void *opaque, const uint8_t *buf, int size) {
    limit_io *l = opaque;
    if (l->limit > 0 && l->written + size > l->limit) { l->full = true; return AVERROR(ENOSPC); }
    avio_write(l->real, buf, size);
    if (l->real->error) { l->full = true; return l->real->error; }
    l->written += size;
    return size;
}
static int64_t limit_seek(void *opaque, int64_t off, int whence) {
    limit_io *l = opaque;
    if (whence == AVSEEK_SIZE) return avio_size(l->real);
    return avio_seek(l->real, off, whence & ~AVSEEK_FORCE);
}

static int auto_bitrate(int w, int h) {
    int64_t px = (int64_t)w * h;
    if (px >= 3840 * 2160) return 30000;
    if (px >= 1920 * 1080) return 10000;
    if (px >= 1280 * 720) return 6000;
    return 2500;
}

int bb_render_export(const bb_render_desc *d, bb_job *job, bb_render_result *res) {
    bb_job local; if (!job) { memset(&local, 0, sizeof local); job = &local; }
    if (res) memset(res, 0, sizeof *res);
    if (!d || !d->src || !d->dst) return BB_ERR_ARG;
    clock_t t0 = clock(); (void)t0;
    double wall0 = (double)time(NULL);
    char err[256] = "";
    src_ctx s;
    int ret = src_open(&s, d->src, true, err, sizeof err);
    if (ret != BB_OK) { JOB_ERR(job, "%s", err); src_close(&s); return ret; }
    AVStream *vst = s.fc->streams[s.vi];
    int W = (d->out_w ? d->out_w : s.dw) & ~1, H = (d->out_h ? d->out_h : s.dh) & ~1;
    int64_t dur = s.fc->duration > 0 ? s.fc->duration : 1;
    int64_t in_us = d->in_us > 0 ? d->in_us : 0, out_us = d->out_us > 0 ? d->out_us : dur;
    int kbps = d->bitrate_kbps > 0 ? d->bitrate_kbps : auto_bitrate(W, H);
    /* preflight disk space: video + 192 kbps audio, +25% container/safety margin */
    char dir[1024]; dir_of(d->dst, dir, sizeof dir);
    int64_t need = (int64_t)((double)(kbps + 192) * 1000 / 8 * ((double)(out_us - in_us) / 1e6) * 1.25);
    int64_t avail = bb_disk_free_bytes(dir);
    if (job->out_bytes_limit > 0 && job->out_bytes_limit < avail) avail = -2;   /* quota test: preflight passes, write fails */
    if (avail >= 0 && avail < need) {
        JOB_ERR(job, "need ~%lld bytes in %s, %lld free", (long long)need, dir, (long long)avail);
        src_close(&s); return BB_ERR_DISK_SPACE;
    }
    /* encoder */
    const char *encname = d->encoder;
    bb_hwcaps caps;
    if (!encname) { bb_hwcaps_probe(&caps); encname = caps.selected_encoder[0] ? caps.selected_encoder : NULL; }
    const AVCodec *venc = encname ? avcodec_find_encoder_by_name(encname) : NULL;
    if (!venc) { JOB_ERR(job, "no H.264 encoder available"); src_close(&s); return BB_ERR_CODEC; }
    char tmp[1024]; snprintf(tmp, sizeof tmp, "%s.part.mp4", d->dst);
    AVFormatContext *oc = NULL;
    avformat_alloc_output_context2(&oc, NULL, "mp4", tmp);
    AVCodecContext *ve = avcodec_alloc_context3(venc);
    AVRational fr = av_guess_frame_rate(s.fc, vst, NULL);
    if (fr.num <= 0) fr = (AVRational){ 30, 1 };
    ve->width = W; ve->height = H; ve->time_base = vst->time_base; ve->framerate = fr;
    ve->sample_aspect_ratio = (AVRational){ 1, 1 };
    ve->pix_fmt = pick_pix_fmt(venc);
    ve->bit_rate = (int64_t)kbps * 1000;
    ve->gop_size = fr.num / (fr.den ? fr.den : 1) * 2;
    ve->color_range = AVCOL_RANGE_MPEG; ve->colorspace = AVCOL_SPC_BT709; ve->color_primaries = AVCOL_PRI_BT709; ve->color_trc = AVCOL_TRC_BT709;
    if (oc->oformat->flags & AVFMT_GLOBALHEADER) ve->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(ve, venc, NULL) < 0) { JOB_ERR(job, "encoder %s failed to open", encname); avcodec_free_context(&ve); avformat_free_context(oc); src_close(&s); return BB_ERR_CODEC; }
    AVStream *ovs = avformat_new_stream(oc, NULL);
    avcodec_parameters_from_context(ovs->codecpar, ve);
    ovs->time_base = ve->time_base;
    /* audio: AAC re-encode (bounded trim needs sample accuracy; copy only when untrimmed) */
    AVCodecContext *ae = NULL; AVStream *oas = NULL; SwrContext *swr = NULL; AVAudioFifo *fifo = NULL;
    bool acopy = d->copy_audio && in_us == 0 && out_us >= dur && s.ai >= 0;
    if (s.ai >= 0 && acopy) {
        oas = avformat_new_stream(oc, NULL);
        avcodec_parameters_copy(oas->codecpar, s.fc->streams[s.ai]->codecpar);
        oas->codecpar->codec_tag = 0; oas->time_base = s.fc->streams[s.ai]->time_base;
    } else if (s.ai >= 0 && s.adec) {
        const AVCodec *aenc = avcodec_find_encoder(AV_CODEC_ID_AAC);
        ae = avcodec_alloc_context3(aenc);
        ae->sample_rate = 48000; av_channel_layout_default(&ae->ch_layout, 2);
        ae->sample_fmt = AV_SAMPLE_FMT_FLTP; ae->bit_rate = 160000; ae->time_base = (AVRational){ 1, 48000 };
        if (oc->oformat->flags & AVFMT_GLOBALHEADER) ae->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(ae, aenc, NULL) < 0) avcodec_free_context(&ae);
        else {
            oas = avformat_new_stream(oc, NULL);
            avcodec_parameters_from_context(oas->codecpar, ae); oas->time_base = ae->time_base;
            swr_alloc_set_opts2(&swr, &ae->ch_layout, ae->sample_fmt, 48000, &s.adec->ch_layout, s.adec->sample_fmt, s.adec->sample_rate, 0, NULL);
            swr_init(swr);
            fifo = av_audio_fifo_alloc(ae->sample_fmt, 2, 4096);
        }
    }
    /* output IO through a byte-limit shim (test hook for disk-full mid-write) */
    limit_io lim = { NULL, 0, job->out_bytes_limit, false };
    if (avio_open(&lim.real, tmp, AVIO_FLAG_WRITE) < 0) { JOB_ERR(job, "cannot create %s", tmp); ret = BB_ERR_IO; goto fail_early; }
    unsigned char *iobuf = av_malloc(1 << 16);
    oc->pb = avio_alloc_context(iobuf, 1 << 16, 1, &lim, NULL, limit_write, limit_seek);
    oc->flags |= AVFMT_FLAG_CUSTOM_IO;
    {
        AVDictionary *mo = NULL;
        av_dict_set(&mo, "movflags", "+faststart", 0);   /* second pass rewrites through the same shim */
        if (avformat_write_header(oc, &mo) < 0) { av_dict_free(&mo); ret = lim.full ? BB_ERR_DISK_FULL : BB_ERR_IO; goto fail; }
        av_dict_free(&mo);
    }
    char spec[2048]; graph_spec(d, s.rotation, s.dw, s.dh, spec, sizeof spec, av_get_pix_fmt_name(ve->pix_fmt));
    graph gr;
    if (graph_open(&gr, spec, s.vdec, vst->time_base, vst->codecpar->sample_aspect_ratio) < 0) { JOB_ERR(job, "filter graph failed: %s", spec); graph_close(&gr); ret = BB_ERR_INTERNAL; goto fail; }
    if (in_us > 0) {
        av_seek_frame(s.fc, -1, in_us, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(s.vdec); if (s.adec) avcodec_flush_buffers(s.adec);
    }
    AVPacket *pkt = av_packet_alloc(), *opkt = av_packet_alloc();
    AVFrame *df = av_frame_alloc(), *ff = av_frame_alloc(), *af = av_frame_alloc();
    int64_t vstart = vst->start_time != AV_NOPTS_VALUE ? vst->start_time : 0;
    int64_t in_ts = av_rescale_q(in_us, US, vst->time_base), out_ts = av_rescale_q(out_us, US, vst->time_base);
    int64_t apts = 0, frames = 0;
    bool eof = false, vdone = false;
    ret = BB_OK;
#define WRITE_PKT(p, ost) do { if (av_interleaved_write_frame(oc, p) < 0) { ret = lim.full ? BB_ERR_DISK_FULL : BB_ERR_IO; } } while (0)
    while (ret == BB_OK && !vdone) {
        if (job->cancel) { ret = BB_ERR_CANCELLED; break; }
        if (!eof) {
            if (av_read_frame(s.fc, pkt) < 0) { eof = true; avcodec_send_packet(s.vdec, NULL); if (s.adec && !acopy) avcodec_send_packet(s.adec, NULL); }
            else if (pkt->stream_index == s.vi) { avcodec_send_packet(s.vdec, pkt); av_packet_unref(pkt); }
            else if (pkt->stream_index == s.ai && oas) {
                if (acopy) { av_packet_rescale_ts(pkt, s.fc->streams[s.ai]->time_base, oas->time_base); pkt->stream_index = oas->index; WRITE_PKT(pkt, oas); }
                else if (ae) avcodec_send_packet(s.adec, pkt);
                av_packet_unref(pkt);
            } else av_packet_unref(pkt);
        }
        /* audio frames -> fifo -> aac */
        while (ae && avcodec_receive_frame(s.adec, af) >= 0) {
            int64_t fu = av_rescale_q(af->best_effort_timestamp, s.fc->streams[s.ai]->time_base, US);
            if (fu + av_rescale(af->nb_samples, AV_TIME_BASE, af->sample_rate) > in_us && fu < out_us) {
                uint8_t **conv = NULL; int outn = swr_get_out_samples(swr, af->nb_samples);
                av_samples_alloc_array_and_samples(&conv, NULL, 2, outn, ae->sample_fmt, 0);
                int got = swr_convert(swr, conv, outn, (const uint8_t **)af->extended_data, af->nb_samples);
                if (got > 0) av_audio_fifo_write(fifo, (void **)conv, got);
                av_freep(&conv[0]); av_freep(&conv);
            }
            av_frame_unref(af);
            while (av_audio_fifo_size(fifo) >= ae->frame_size && ret == BB_OK) {
                AVFrame *o = av_frame_alloc(); o->nb_samples = ae->frame_size; o->format = ae->sample_fmt; o->sample_rate = 48000;
                av_channel_layout_copy(&o->ch_layout, &ae->ch_layout); av_frame_get_buffer(o, 0);
                av_audio_fifo_read(fifo, (void **)o->data, ae->frame_size);
                o->pts = apts; apts += ae->frame_size;
                avcodec_send_frame(ae, o); av_frame_free(&o);
                while (avcodec_receive_packet(ae, opkt) >= 0) { av_packet_rescale_ts(opkt, ae->time_base, oas->time_base); opkt->stream_index = oas->index; WRITE_PKT(opkt, oas); av_packet_unref(opkt); }
            }
        }
        int r;
        while (ret == BB_OK && (r = avcodec_receive_frame(s.vdec, df)) >= 0) {
            int64_t p = df->best_effort_timestamp - vstart;
            if (p < in_ts) { av_frame_unref(df); continue; }
            if (p >= out_ts) { av_frame_unref(df); vdone = true; break; }
            df->pts = p;   /* source timeline (ASS events are in source time) */
            if (av_buffersrc_add_frame_flags(gr.src, df, AV_BUFFERSRC_FLAG_KEEP_REF) < 0) { ret = BB_ERR_INTERNAL; break; }
            av_frame_unref(df);
            while (av_buffersink_get_frame(gr.sink, ff) >= 0) {
                ff->pts -= in_ts;   /* output starts at 0 */
                ff->pict_type = AV_PICTURE_TYPE_NONE;
                avcodec_send_frame(ve, ff); av_frame_unref(ff); frames++;
                while (avcodec_receive_packet(ve, opkt) >= 0) { av_packet_rescale_ts(opkt, ve->time_base, ovs->time_base); opkt->stream_index = ovs->index; WRITE_PKT(opkt, ovs); av_packet_unref(opkt); }
            }
            job->progress = (float)av_rescale_q(p, vst->time_base, US) / (float)(out_us > in_us ? out_us - in_us : 1);
        }
        if (eof && r == AVERROR_EOF) vdone = true;
    }
    if (ret == BB_OK) {   /* flush video and audio encoders */
        av_buffersrc_add_frame(gr.src, NULL);
        while (av_buffersink_get_frame(gr.sink, ff) >= 0) { ff->pts -= in_ts; avcodec_send_frame(ve, ff); av_frame_unref(ff); frames++; }
        avcodec_send_frame(ve, NULL);
        while (ret == BB_OK && avcodec_receive_packet(ve, opkt) >= 0) { av_packet_rescale_ts(opkt, ve->time_base, ovs->time_base); opkt->stream_index = ovs->index; WRITE_PKT(opkt, ovs); av_packet_unref(opkt); }
        if (ae && ret == BB_OK) {
            int left = av_audio_fifo_size(fifo);
            if (left > 0) {
                AVFrame *o = av_frame_alloc(); o->nb_samples = left; o->format = ae->sample_fmt; o->sample_rate = 48000;
                av_channel_layout_copy(&o->ch_layout, &ae->ch_layout); av_frame_get_buffer(o, 0);
                av_audio_fifo_read(fifo, (void **)o->data, left); o->pts = apts; avcodec_send_frame(ae, o); av_frame_free(&o);
            }
            avcodec_send_frame(ae, NULL);
            while (ret == BB_OK && avcodec_receive_packet(ae, opkt) >= 0) { av_packet_rescale_ts(opkt, ae->time_base, oas->time_base); opkt->stream_index = oas->index; WRITE_PKT(opkt, oas); av_packet_unref(opkt); }
        }
        if (ret == BB_OK && av_write_trailer(oc) < 0) ret = lim.full ? BB_ERR_DISK_FULL : BB_ERR_IO;
    }
    av_frame_free(&df); av_frame_free(&ff); av_frame_free(&af); av_packet_free(&pkt); av_packet_free(&opkt);
    graph_close(&gr);
fail:
    if (oc && oc->pb) { avio_flush(oc->pb); av_freep(&oc->pb->buffer); avio_context_free(&oc->pb); }
    if (lim.real) { avio_flush(lim.real); if (lim.real->error && ret == BB_OK) ret = BB_ERR_DISK_FULL; avio_closep(&lim.real); }
fail_early:
    avformat_free_context(oc);
    avcodec_free_context(&ve); avcodec_free_context(&ae); swr_free(&swr); if (fifo) av_audio_fifo_free(fifo);
    src_close(&s);
    if (ret == BB_ERR_DISK_FULL) JOB_ERR(job, "output write failed: disk full after %lld bytes", (long long)lim.written);
    if (ret == BB_ERR_CANCELLED) JOB_ERR(job, "cancelled");
    if (ret == BB_OK && !d->skip_verify) {   /* verify by decode before publishing the file */
        bb_media_info mi; char e2[256];
        if (bb_media_probe(tmp, &mi, e2, sizeof e2) != BB_OK || !mi.has_video || mi.display_w != W || mi.display_h != H) { JOB_ERR(job, "verify failed: %s", e2); ret = BB_ERR_VERIFY; }
        else {
            uint8_t *px = NULL; int pw, ph;
            if (bb_decode_frame_at(tmp, (out_us - in_us) / 2, &px, &pw, &ph) != BB_OK) { JOB_ERR(job, "verify decode failed"); ret = BB_ERR_VERIFY; }
            av_free(px);
        }
    }
    if (ret != BB_OK) { remove_file(tmp); return ret; }
    ret = bb_atomic_rename(tmp, d->dst);
    if (res) {
        snprintf(res->encoder, sizeof res->encoder, "%s", encname);
        res->frames = frames; res->out_bytes = lim.written;
        res->seconds = (double)time(NULL) - wall0;
        char src_sha[65] = "", out_sha[65] = "";
        bb_sha256_file(d->src, src_sha); bb_sha256_file(d->dst, out_sha);
        snprintf(res->manifest_json, sizeof res->manifest_json,
            "{\"schema\":\"bb.render_manifest.v0\",\"source\":{\"sha256\":\"%s\"},\"overlay\":\"%s\","
            "\"graph\":\"%s\",\"encoder\":\"%s\",\"bitrate_kbps\":%d,\"size\":[%d,%d],\"trim_us\":[%lld,%lld],"
            "\"frames\":%lld,\"output\":{\"sha256\":\"%s\",\"bytes\":%lld},\"ffmpeg\":\"%s\"}",
            src_sha, d->ass_path ? "ass" : "none", "see bb_media.c graph_spec", encname, kbps, W, H,
            (long long)in_us, (long long)out_us, (long long)frames, out_sha, (long long)lim.written, av_version_info());
    }
    return ret;
}

double bb_psnr_rgba(const uint8_t *a, const uint8_t *b, int w, int h, int x0, int y0, int x1, int y1) {
    if (x1 <= x0 || y1 <= y0) { x0 = 0; y0 = 0; x1 = w; y1 = h; }
    double se = 0; int64_t n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) for (int c = 0; c < 3; c++) {
        double dd = (double)a[((size_t)y * w + x) * 4 + c] - b[((size_t)y * w + x) * 4 + c];
        se += dd * dd; n++;
    }
    if (se == 0) return 99.0;
    return 10.0 * log10(255.0 * 255.0 / (se / (double)n));
}

int bb_write_png_rgba(const char *path, const uint8_t *rgba, int w, int h) {
    const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_PNG);
    if (!c) return BB_ERR_CODEC;
    AVCodecContext *cc = avcodec_alloc_context3(c);
    cc->width = w; cc->height = h; cc->pix_fmt = AV_PIX_FMT_RGBA; cc->time_base = (AVRational){ 1, 1 };
    int ret = BB_ERR_CODEC;
    if (avcodec_open2(cc, c, NULL) >= 0) {
        AVFrame *f = av_frame_alloc(); f->format = AV_PIX_FMT_RGBA; f->width = w; f->height = h;
        av_frame_get_buffer(f, 0);
        for (int y = 0; y < h; y++) memcpy(f->data[0] + (size_t)y * f->linesize[0], rgba + (size_t)y * w * 4, (size_t)w * 4);
        AVPacket *p = av_packet_alloc();
        if (avcodec_send_frame(cc, f) >= 0 && avcodec_receive_packet(cc, p) >= 0) {
            FILE *o = open_utf8(path, "wb");
            if (o) { fwrite(p->data, 1, (size_t)p->size, o); fclose(o); ret = BB_OK; } else ret = BB_ERR_IO;
        }
        av_packet_free(&p); av_frame_free(&f);
    }
    avcodec_free_context(&cc);
    return ret;
}
