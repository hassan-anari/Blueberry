/* media@1 probe(): canonical blueberry.media_info.v1 (contracts/v1/schemas/native/media.v1.json#/$defs/MediaInfo).
 * Owner: G-MEDIA. Provenance: rotation and VFR packet-interval analysis follow PR #4 bb_media.c (0aa0039) bb_media_probe;
 * output is the frozen v1 schema (rational timing, nullable frame_rate exactly when VFR, no paths). */
#include "bbm_internal.h"
#include "bbm_ffint.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/pixdesc.h>
#include <libavutil/display.h>
#include <libavutil/sha.h>
#include <libavutil/mem.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

/* ------------------------------------------------------------------ small JSON builder (owned malloc buffer) */
typedef struct jb { char *p; size_t n, cap; int oom; } jb;
static void jput(jb *j, const char *fmt, ...) {
    va_list ap;
    int k;
    if (j->oom) return;
    for (;;) {
        size_t room = j->cap - j->n;
        va_start(ap, fmt);
        k = vsnprintf(j->p + j->n, room, fmt, ap);
        va_end(ap);
        if (k < 0) { j->oom = 1; return; }
        if ((size_t)k < room) { j->n += (size_t)k; return; }
        {
            size_t nc = j->cap * 2 + (size_t)k + 64;
            char *q = (char *)realloc(j->p, nc);
            if (!q) { j->oom = 1; return; }
            j->p = q; j->cap = nc;
        }
    }
}
static void jstr(jb *j, const char *s, size_t maxlen) {   /* JSON string, ASCII-safe, truncated to maxlen chars */
    size_t i;
    jput(j, "\"");
    for (i = 0; s && s[i] && i < maxlen; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') jput(j, "\\%c", c);
        else if (c < 0x20 || c >= 0x7f) jput(j, "\\u%04x", c);
        else jput(j, "%c", c);
    }
    jput(j, "\"");
}
static void jrat(jb *j, int num, int den) { jput(j, "{\"num\":%d,\"den\":%d}", num, den > 0 ? den : 1); }

/* ------------------------------------------------------------------ mappings to schema vocabularies */
const char *bbm_sample_format_name(int avfmt) {
    switch (avfmt) {
    case AV_SAMPLE_FMT_S16: case AV_SAMPLE_FMT_U8: return "s16";
    case AV_SAMPLE_FMT_S16P: case AV_SAMPLE_FMT_U8P: return "s16p";
    case AV_SAMPLE_FMT_S32: case AV_SAMPLE_FMT_S64: return "s32";
    case AV_SAMPLE_FMT_S32P: case AV_SAMPLE_FMT_S64P: return "s32p";
    case AV_SAMPLE_FMT_FLT: case AV_SAMPLE_FMT_DBL: return "f32";
    default: return "f32p";   /* FLTP, DBLP and unknown: the engine's lossless float representation */
    }
}
const char *bbm_layout_name(const AVChannelLayout *l) {
    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO, st = AV_CHANNEL_LAYOUT_STEREO, l51 = AV_CHANNEL_LAYOUT_5POINT1,
                    l51b = AV_CHANNEL_LAYOUT_5POINT1_BACK, l71 = AV_CHANNEL_LAYOUT_7POINT1;
    if (l->order == AV_CHANNEL_ORDER_UNSPEC) return l->nb_channels == 1 ? "mono" : l->nb_channels == 2 ? "stereo" : "unknown";
    if (!av_channel_layout_compare(l, &mono)) return "mono";
    if (!av_channel_layout_compare(l, &st)) return "stereo";
    if (!av_channel_layout_compare(l, &l51) || !av_channel_layout_compare(l, &l51b)) return "5.1";
    if (!av_channel_layout_compare(l, &l71)) return "7.1";
    return "unknown";
}
void bbm_color_names(int prim, int trc, int mat, int range, const char **p, const char **t, const char **m, const char **r) {
    *p = prim == AVCOL_PRI_BT709 ? "bt709" : prim == AVCOL_PRI_BT2020 ? "bt2020"
       : (prim == AVCOL_PRI_SMPTE170M || prim == AVCOL_PRI_BT470BG || prim == AVCOL_PRI_SMPTE240M) ? "bt601" : "unknown";
    *t = (trc == AVCOL_TRC_BT709 || trc == AVCOL_TRC_SMPTE170M || trc == AVCOL_TRC_BT2020_10 || trc == AVCOL_TRC_BT2020_12) ? "bt709"
       : trc == AVCOL_TRC_IEC61966_2_1 ? "srgb" : trc == AVCOL_TRC_SMPTE2084 ? "pq" : trc == AVCOL_TRC_ARIB_STD_B67 ? "hlg" : "unknown";
    *m = mat == AVCOL_SPC_BT709 ? "bt709" : (mat == AVCOL_SPC_BT470BG || mat == AVCOL_SPC_SMPTE170M) ? "bt601"
       : mat == AVCOL_SPC_BT2020_NCL ? "bt2020nc" : mat == AVCOL_SPC_RGB ? "rgb" : "unknown";
    *r = range == AVCOL_RANGE_MPEG ? "limited" : range == AVCOL_RANGE_JPEG ? "full" : "unknown";
}

int bbm_stream_rotation(const AVStream *st) {
    const AVPacketSideData *sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data,
                                                         AV_PKT_DATA_DISPLAYMATRIX);
    double theta;
    int r;
    if (!sd || sd->size < 9 * 4) return 0;
    theta = -av_display_rotation_get((const int32_t *)sd->data);   /* clockwise degrees */
    if (isnan(theta)) return 0;
    r = (int)lrint(theta) % 360;
    if (r < 0) r += 360;
    return ((r + 45) / 90 * 90) % 360;
}

int bbm_video_usable(const AVStream *st) {
    const AVCodecParameters *p = st->codecpar;
    return p->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC) &&
           p->width >= 1 && p->height >= 1 && p->width <= 16384 && p->height <= 16384 && avcodec_find_decoder(p->codec_id) &&
           st->time_base.num > 0 && st->time_base.den > 0;
}
int bbm_audio_usable(const AVStream *st) {
    const AVCodecParameters *p = st->codecpar;
    return p->codec_type == AVMEDIA_TYPE_AUDIO && p->sample_rate >= 8000 && p->sample_rate <= 384000 &&
           p->ch_layout.nb_channels >= 1 && p->ch_layout.nb_channels <= 16 && avcodec_find_decoder(p->codec_id) &&
           st->time_base.num > 0 && st->time_base.den > 0;
}

/* ------------------------------------------------------------------ fingerprint (streamed, bounded, cancellable) */
static int sha256_file(const char *path, int epoch, char hex[65], int64_t *size, char *err, size_t cap) {
    FILE *f;
    struct AVSHA *sha;
    unsigned char *buf, dig[32];
    size_t n;
    int64_t total = 0;
    int i, rc = BBF_OK;
#ifdef _WIN32
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 4096)) { bbm_err(err, cap, "path is not valid UTF-8"); return BBF_E_ARG; }
    f = _wfopen(w, L"rb");
#else
    f = fopen(path, "rb");
#endif
    if (!f) { bbm_err(err, cap, "fingerprint: cannot open file"); return BBF_E_IO; }
    sha = av_sha_alloc();
    buf = (unsigned char *)malloc(1 << 20);
    if (!sha || !buf) { fclose(f); av_free(sha); free(buf); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    av_sha_init(sha, 256);
    while ((n = fread(buf, 1, 1 << 20, f)) > 0) {
        av_sha_update(sha, buf, (unsigned)n);
        total += (int64_t)n;
        if (bbm_cancel_epoch() != epoch) { rc = BBF_CANCELLED; bbm_err(err, cap, "probe cancelled"); break; }
    }
    if (rc == BBF_OK && ferror(f)) { rc = BBF_E_IO; bbm_err(err, cap, "fingerprint: read error"); }
    fclose(f);
    av_sha_final(sha, dig);
    av_free(sha);
    free(buf);
    for (i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", dig[i]);
    *size = total;
    return rc;
}

/* ------------------------------------------------------------------ VFR analysis (PR #4 rule: >15% + 1 ms spread) */
#define VFR_PKTS 300
typedef struct vfr_acc { int64_t pts[VFR_PKTS]; int n; } vfr_acc;
static int cmp64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}
int bbm_vfr_decide(int64_t *pts, int n, AVRational tb) {
    double mn = 1e18, mx = 0;
    int i;
    if (n < 3) return -1;   /* undecidable */
    qsort(pts, (size_t)n, sizeof *pts, cmp64);   /* packets arrive in decode order (B-frames) */
    for (i = 1; i < n; i++) {
        double ms = (double)(pts[i] - pts[i - 1]) * tb.num * 1000.0 / tb.den;
        if (ms <= 0) continue;
        if (ms < mn) mn = ms;
        if (ms > mx) mx = ms;
    }
    if (mx <= 0) return -1;
    return (mx - mn) > 0.15 * mn + 1.0;
}

int bbm_probe(bbf_module_inst *m, const char *path, char **out_json, char *err, size_t cap) {
    bbm_interrupt irq;
    AVFormatContext *fc = NULL;
    int rc, i, nv = 0, na = 0, skipped = 0;
    int vidx[BBM_MAX_VIDEO_STREAMS];
    vfr_acc *acc = NULL;
    int64_t dur = 0, fsize = 0;
    char hex[65], skipped_names[160] = "";
    jb j;
    (void)m;
    if (!out_json) { bbm_err(err, cap, "out_json is NULL"); return BBF_E_ARG; }
    *out_json = NULL;
    irq.epoch = bbm_cancel_epoch();
    irq.extra = NULL;
    if ((rc = bbm_open_input(path, &irq, &fc, err, cap)) != BBF_OK) return rc;

    for (i = 0; i < (int)fc->nb_streams; i++) {
        AVStream *st = fc->streams[i];
        int usable = 0;
        if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            usable = bbm_video_usable(st) && nv < BBM_MAX_VIDEO_STREAMS;
            if (usable) vidx[nv++] = i;
        } else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            usable = bbm_audio_usable(st) && na < BBM_MAX_AUDIO_STREAMS;
            if (usable) na++;
        } else continue;
        if (!usable) {
            size_t l = strlen(skipped_names);
            skipped++;
            snprintf(skipped_names + l, sizeof skipped_names - l, "%s%s", l ? "," : "", avcodec_get_name(st->codecpar->codec_id));
        }
    }
    if (nv == 0 && na == 0) {
        avformat_close_input(&fc);
        if (skipped) { bbm_err(err, cap, "no supported audio/video stream (codecs: %s)", skipped_names); return BBF_E_UNSUPPORTED; }
        bbm_err(err, cap, "no audio or video streams");
        return BBF_E_FORMAT;
    }
    if (skipped) bbm_log(2, "probe: %d stream(s) not decodable by this build omitted (%s)", skipped, skipped_names);

    /* packet-interval analysis for every reported video stream */
    if (nv) {
        AVPacket *pkt = av_packet_alloc();
        int total = 0, need = nv, r = 0;
        acc = (vfr_acc *)calloc((size_t)nv, sizeof *acc);
        if (!pkt || !acc) { av_packet_free(&pkt); free(acc); avformat_close_input(&fc); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
        while (need > 0 && total < VFR_PKTS * 12 && (r = av_read_frame(fc, pkt)) >= 0) {
            total++;
            for (i = 0; i < nv; i++) {
                if (pkt->stream_index != vidx[i] || pkt->pts == AV_NOPTS_VALUE || acc[i].n >= VFR_PKTS) continue;
                acc[i].pts[acc[i].n++] = pkt->pts;
                if (acc[i].n == VFR_PKTS) need--;
            }
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
        if (r == AVERROR_EXIT) { free(acc); avformat_close_input(&fc); bbm_err(err, cap, "probe cancelled"); return BBF_CANCELLED; }
    }

    dur = fc->duration > 0 ? fc->duration : 0;
    for (i = 0; i < (int)fc->nb_streams && dur == 0; i++)
        if (fc->streams[i]->duration > 0) dur = av_rescale_q(fc->streams[i]->duration, fc->streams[i]->time_base, AV_TIME_BASE_Q);
    rc = sha256_file(path, irq.epoch, hex, &fsize, err, cap);
    if (rc != BBF_OK) { free(acc); avformat_close_input(&fc); return rc; }

    memset(&j, 0, sizeof j);
    j.cap = 4096;
    j.p = (char *)malloc(j.cap);
    if (!j.p) { free(acc); avformat_close_input(&fc); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    j.p[0] = 0;
    jput(&j, "{\"schema\":\"blueberry.media_info.v1\",\"container\":");
    jstr(&j, fc->iformat->name, 64);
    jput(&j, ",\"duration_us\":%lld,\"size\":%lld,\"fingerprint\":{\"sha256\":\"%s\",\"size\":%lld},\"video\":[",
         (long long)dur, (long long)fsize, hex, (long long)fsize);
    for (i = 0; i < nv; i++) {
        AVStream *st = fc->streams[vidx[i]];
        const AVCodecParameters *p = st->codecpar;
        const AVPixFmtDescriptor *d = av_pix_fmt_desc_get((enum AVPixelFormat)p->format);
        AVRational sar = p->sample_aspect_ratio.num > 0 && p->sample_aspect_ratio.den > 0 ? p->sample_aspect_ratio : (AVRational){ 1, 1 };
        int rot = bbm_stream_rotation(st), dw, dh, vfr, depth;
        AVRational fr = st->r_frame_rate.num > 0 && st->r_frame_rate.den > 0 ? st->r_frame_rate : st->avg_frame_rate;
        const char *cp, *ct, *cm, *cr;
        av_reduce(&sar.num, &sar.den, sar.num, sar.den, 1 << 30);
        dw = (int)av_rescale(p->width, sar.num, sar.den);
        if (dw < 1) dw = 1;
        dh = p->height;
        if (rot == 90 || rot == 270) { int t = dw; dw = dh; dh = t; }
        vfr = bbm_vfr_decide(acc[i].pts, acc[i].n, st->time_base);
        if (vfr < 0) vfr = !(fr.num > 0 && fr.den > 0);   /* too few packets: trust a declared rate, else VFR */
        if (!(fr.num > 0 && fr.den > 0)) vfr = 1;
        depth = d ? d->comp[0].depth : (p->bits_per_raw_sample > 0 ? p->bits_per_raw_sample : 8);
        if (depth < 1 || depth > 16) depth = 8;
        bbm_color_names(p->color_primaries, p->color_trc, p->color_space, p->color_range, &cp, &ct, &cm, &cr);
        jput(&j, "%s{\"index\":%d,\"codec\":", i ? "," : "", vidx[i]);
        jstr(&j, avcodec_get_name(p->codec_id), 32);
        jput(&j, ",\"width\":%d,\"height\":%d,\"sar\":", p->width, p->height);
        jrat(&j, sar.num, sar.den);
        jput(&j, ",\"rotation\":%d,\"display_width\":%d,\"display_height\":%d,\"timebase\":", rot, dw, dh);
        jrat(&j, st->time_base.num, st->time_base.den);
        jput(&j, ",\"frame_rate\":");
        if (vfr) jput(&j, "null"); else jrat(&j, fr.num, fr.den);
        jput(&j, ",\"vfr\":%s,\"start\":{\"pts\":%lld,\"timebase\":", vfr ? "true" : "false",
             (long long)(st->start_time != AV_NOPTS_VALUE ? st->start_time : 0));
        jrat(&j, st->time_base.num, st->time_base.den);
        jput(&j, "},\"frame_count\":");
        if (st->nb_frames > 0) jput(&j, "%lld", (long long)st->nb_frames); else jput(&j, "null");
        jput(&j, ",\"pixel_format\":");
        jstr(&j, d ? d->name : "unknown", 32);
        jput(&j, ",\"bit_depth\":%d,\"color\":{\"primaries\":\"%s\",\"transfer\":\"%s\",\"matrix\":\"%s\",\"range\":\"%s\"}}",
             depth, cp, ct, cm, cr);
    }
    jput(&j, "],\"audio\":[");
    na = 0;
    for (i = 0; i < (int)fc->nb_streams; i++) {
        AVStream *st = fc->streams[i];
        const AVCodecParameters *p = st->codecpar;
        if (!bbm_audio_usable(st) || na >= BBM_MAX_AUDIO_STREAMS) continue;
        jput(&j, "%s{\"index\":%d,\"codec\":", na ? "," : "", i);
        jstr(&j, avcodec_get_name(p->codec_id), 32);
        jput(&j, ",\"format\":{\"sample_rate\":%d,\"channels\":%d,\"sample_format\":\"%s\",\"layout\":\"%s\"},\"timebase\":",
             p->sample_rate, p->ch_layout.nb_channels, bbm_sample_format_name(p->format), bbm_layout_name(&p->ch_layout));
        jrat(&j, st->time_base.num, st->time_base.den);
        jput(&j, ",\"start\":{\"pts\":%lld,\"timebase\":", (long long)(st->start_time != AV_NOPTS_VALUE ? st->start_time : 0));
        jrat(&j, st->time_base.num, st->time_base.den);
        jput(&j, "}}");
        na++;
    }
    jput(&j, "],\"probe\":{\"engine\":\"ffmpeg-lgpl\",\"version\":");
    jstr(&j, av_version_info(), 64);
    jput(&j, "}}");
    avformat_close_input(&fc);
    free(acc);
    if (j.oom) { free(j.p); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    *out_json = j.p;
    return BBF_OK;
}
