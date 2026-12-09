/* media@1 reader: open / seek / read_audio / read_video / close and producer-owned buffers.
 * Owner: G-MEDIA. Contract: contracts/v1/native/bbf_interop_v1.h (bbf_media_v1, bbf_audio_buffer, bbf_video_frame).
 *
 * Design (MEDIA_ENGINE.md):
 *  - Audio and video each have their own demuxer context, opened lazily on first use, with every other stream
 *    discarded. Reading only audio never queues video packets (bounded memory, no fully resident recording).
 *  - Accurate seek: key-frame seek at or before t, then decode forward; video delivers the frame displayed at t (last
 *    frame with pts <= t), audio trims to the exact output sample at t.
 *  - Audio: decode -> swresample (rate, channel count, sample format; stereo->mono averages, rematrix_maxval 1) ->
 *    bounded FIFO (<= max_frames + one decoded frame). Output time = sample index at the output rate; timestamp gaps up
 *    to 10 s are filled with silence so PCM time stays continuous for ASR.
 *  - Video: decode (D3D11VA/DXVA2 when available, per-stream software fallback; PR #4 policy) -> swscale colour
 *    conversion into the requested bbf_pixel_format -> optional rotation. Formats equal to the decoded layout are
 *    delivered zero-copy (refcounted AVFrame).
 *  - Buffers are refcounted payloads independent of the reader: they stay valid after close() and keep the module's
 *    active_work() above zero until released.
 */
#include "bbm_internal.h"
#include "bbm_ffint.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/cpu.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PAYLOAD_MAGIC_A 0x41424D42u   /* "BMBA" */
#define PAYLOAD_MAGIC_V 0x56424D42u   /* "BMBV" */

/* ------------------------------------------------------------------ hardware decode state (PR #4 hw_attach policy) */
typedef struct hw_state {
    AVBufferRef *dev;
    enum AVPixelFormat pix;
    char name[32];              /* device type in use, "none" otherwise */
    char why[192];              /* why frames are (or may be) software */
    int64_t hw_frames, sw_frames;
    int refused;
} hw_state;

typedef struct strm {
    AVFormatContext *fc;
    int idx;
    AVStream *st;
    AVCodecContext *dec;
    AVPacket *pkt;
    int demux_eof, dec_eof, errors, frames_ok;
    int seek_pending;           /* apply seek_us when the context opens */
    int64_t seek_us;
    int at_end;                 /* seek beyond the end: reads report end of stream */
    hw_state hw;
    int force_sw;
} strm;

struct bbf_media_reader {
    uint32_t magic;
    bbf_module_inst *m;
    char *path;
    bbm_interrupt irq;
    int apply_rotation, rotation;
    int vindex, aindex;
    int64_t duration_us;
    strm a, v;
    AVFrame *af, *vf, *tmp;
    /* audio conversion */
    SwrContext *swr;
    AVChannelLayout swr_in_layout;
    int swr_in_fmt, swr_in_rate;
    bbf_audio_format cur;
    int cur_valid;
    AVAudioFifo *fifo;
    int64_t a_pos;              /* output-rate sample index of the FIFO head; valid when a_pos_valid */
    int a_pos_valid;
    int64_t a_trim;             /* drop output samples before this index (accurate seek), INT64_MIN none */
    int64_t a_target_us;        /* last seek target (for format reconfiguration) */
    int a_flushed;
    /* video */
    AVFrame *v_ahead;           /* decoded look-ahead frame (owned) */
    int v_target_valid;
    int64_t v_target_pts;       /* stream time base */
    AVRational v_tb;
    struct SwsContext *sws;
};

#define READER_MAGIC 0x52424D42u

static int epoch_cancelled(const bbf_media_reader *r) { return bbm_cancel_epoch() != r->irq.epoch; }

static enum AVSampleFormat to_av_sample_fmt(int f) {
    switch (f) {
    case BBF_SAMPLE_S16: return AV_SAMPLE_FMT_S16;
    case BBF_SAMPLE_S32: return AV_SAMPLE_FMT_S32;
    case BBF_SAMPLE_F32: return AV_SAMPLE_FMT_FLT;
    case BBF_SAMPLE_S16P: return AV_SAMPLE_FMT_S16P;
    case BBF_SAMPLE_S32P: return AV_SAMPLE_FMT_S32P;
    case BBF_SAMPLE_F32P: return AV_SAMPLE_FMT_FLTP;
    default: return AV_SAMPLE_FMT_NONE;
    }
}
static enum AVPixelFormat to_av_pix_fmt(int f) {
    switch (f) {
    case BBF_PIX_BGRA8_PREMUL: return AV_PIX_FMT_BGRA;   /* video is opaque: premultiplied == straight alpha (255) */
    case BBF_PIX_RGBA8_PREMUL: return AV_PIX_FMT_RGBA;
    case BBF_PIX_RGBA8: return AV_PIX_FMT_RGBA;
    case BBF_PIX_NV12: return AV_PIX_FMT_NV12;
    case BBF_PIX_I420: return AV_PIX_FMT_YUV420P;
    case BBF_PIX_P010: return AV_PIX_FMT_P010LE;
    default: return AV_PIX_FMT_NONE;
    }
}

/* ------------------------------------------------------------------ hardware decode */
static enum AVPixelFormat get_hw_format(AVCodecContext *ctx, const enum AVPixelFormat *fmts) {
    hw_state *h = (hw_state *)ctx->opaque;
    const enum AVPixelFormat *p;
    for (p = fmts; *p != AV_PIX_FMT_NONE; p++) if (h && *p == h->pix) return *p;
    if (h && !h->refused) {
        h->refused = 1;
        snprintf(h->why, sizeof h->why, "decoder did not offer %s for this stream (profile/format unsupported by the "
                 "driver): software fallback", av_get_pix_fmt_name(h->pix));
    }
    return avcodec_default_get_format(ctx, fmts);
}

static void hw_attach(hw_state *h, AVCodecContext *cc, const AVCodec *codec) {
    static const enum AVHWDeviceType order[] = {
#ifdef _WIN32
        AV_HWDEVICE_TYPE_D3D11VA, AV_HWDEVICE_TYPE_DXVA2,
#endif
        AV_HWDEVICE_TYPE_NONE };
    char tried[128] = "";
    int i, k;
    snprintf(h->name, sizeof h->name, "none");
    for (i = 0; order[i] != AV_HWDEVICE_TYPE_NONE; i++) {
        for (k = 0;; k++) {
            const AVCodecHWConfig *cfg = avcodec_get_hw_config(codec, k);
            int r;
            if (!cfg) break;
            if (!(cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) || cfg->device_type != order[i]) continue;
            r = av_hwdevice_ctx_create(&h->dev, order[i], NULL, NULL, 0);
            if (r < 0) {
                char e[64];
                size_t l = strlen(tried);
                av_strerror(r, e, sizeof e);
                snprintf(tried + l, sizeof tried - l, "%s%s:%s", l ? "," : "", av_hwdevice_get_type_name(order[i]), e);
                break;
            }
            h->pix = cfg->pix_fmt;
            cc->hw_device_ctx = av_buffer_ref(h->dev);
            cc->opaque = h;
            cc->get_format = get_hw_format;
            snprintf(h->name, sizeof h->name, "%s", av_hwdevice_get_type_name(order[i]));
            h->why[0] = 0;
            return;
        }
    }
    if (tried[0]) snprintf(h->why, sizeof h->why, "hardware device creation failed (%s)", tried);
    else snprintf(h->why, sizeof h->why, "no hardware decode path for %s in this build/platform", codec->name);
}

/* ------------------------------------------------------------------ stream open / close / seek */
static void strm_close_decoder(strm *s) {
    avcodec_free_context(&s->dec);
    av_buffer_unref(&s->hw.dev);
}
static void strm_close(strm *s) {
    strm_close_decoder(s);
    av_packet_free(&s->pkt);
    avformat_close_input(&s->fc);
    s->st = NULL;
}

static int strm_open_decoder(bbf_media_reader *r, strm *s, int video, char *err, size_t cap) {
    const AVCodec *codec = avcodec_find_decoder(s->st->codecpar->codec_id);
    int ret, hwmode = r->m ? r->m->hw_mode : BBM_HW_AUTO;
    if (!codec) { bbm_err(err, cap, "no decoder for %s", avcodec_get_name(s->st->codecpar->codec_id)); return BBF_E_UNSUPPORTED; }
    s->dec = avcodec_alloc_context3(codec);
    if (!s->dec) { bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    if ((ret = avcodec_parameters_to_context(s->dec, s->st->codecpar)) < 0) return bbm_map_averror(ret, "decoder parameters", err, cap);
    s->dec->pkt_timebase = s->st->time_base;
    memset(&s->hw, 0, sizeof s->hw);
    snprintf(s->hw.name, sizeof s->hw.name, "none");
    if (video) {
        if (hwmode != BBM_HW_OFF && !s->force_sw) hw_attach(&s->hw, s->dec, codec);
        else snprintf(s->hw.why, sizeof s->hw.why, s->force_sw ? "software after hardware decode errors" : "hardware decode disabled (BBF_MEDIA_HWDEC=off)");
        if (hwmode == BBM_HW_REQUIRE && !s->hw.dev) {
            bbm_err(err, cap, "hardware decode required but unavailable: %s", s->hw.why);
            return BBF_E_UNSUPPORTED;
        }
        if (s->hw.dev) s->dec->thread_count = 1;
        else {
            int n = av_cpu_count();
            s->dec->thread_count = n < 1 ? 1 : n > BBM_MAX_VIDEO_THREADS ? BBM_MAX_VIDEO_THREADS : n;
            s->dec->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        }
    } else {
        s->dec->thread_count = 1;
    }
    if ((ret = avcodec_open2(s->dec, codec, NULL)) < 0) return bbm_map_averror(ret, "decoder open", err, cap);
    s->dec_eof = s->demux_eof = 0;
    s->errors = 0;
    s->frames_ok = 0;
    return BBF_OK;
}

static int strm_seek_now(bbf_media_reader *r, strm *s, int64_t t_us) {
    int64_t ts;
    int ret;
    (void)r;
    if (r->duration_us > 0 && t_us >= r->duration_us) { s->at_end = 1; return BBF_OK; }
    s->at_end = 0;
    /* audio: pre-roll so decoder priming (AAC, Opus) lands before the target; exact trim happens on output samples */
    if (s->st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) t_us = t_us > BBM_AUDIO_PREROLL_US ? t_us - BBM_AUDIO_PREROLL_US : 0;
    ts = av_rescale_q(t_us, AV_TIME_BASE_Q, s->st->time_base);
    if (s->st->start_time != AV_NOPTS_VALUE && ts < s->st->start_time) ts = s->st->start_time;
    ret = av_seek_frame(s->fc, s->idx, ts, AVSEEK_FLAG_BACKWARD);
    if (ret < 0) ret = avformat_seek_file(s->fc, -1, INT64_MIN, t_us, t_us, 0);
    if (ret < 0) ret = avformat_seek_file(s->fc, -1, INT64_MIN, 0, 0, AVSEEK_FLAG_BYTE);   /* last resort: rewind */
    if (ret == AVERROR_EXIT) return BBF_CANCELLED;
    if (ret < 0) return BBF_E_FORMAT;
    if (s->dec) avcodec_flush_buffers(s->dec);
    s->demux_eof = s->dec_eof = 0;
    s->errors = 0;
    return BBF_OK;
}

/* opens the per-type demuxer + decoder on first use; *s may already hold the discovery context */
static int strm_ensure(bbf_media_reader *r, strm *s, int video, char *err, size_t cap) {
    int i, rc;
    if (s->dec) return BBF_OK;
    if (!s->fc) {
        if ((rc = bbm_open_input(r->path, &r->irq, &s->fc, err, cap)) != BBF_OK) return rc;
        if (s->idx >= (int)s->fc->nb_streams) { bbm_err(err, cap, "stream layout changed"); return BBF_E_STATE; }
    }
    for (i = 0; i < (int)s->fc->nb_streams; i++) s->fc->streams[i]->discard = i == s->idx ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
    s->st = s->fc->streams[s->idx];
    if (!s->pkt && !(s->pkt = av_packet_alloc())) { bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    if ((rc = strm_open_decoder(r, s, video, err, cap)) != BBF_OK) { strm_close_decoder(s); return rc; }
    if (s->seek_pending) {
        s->seek_pending = 0;
        if ((rc = strm_seek_now(r, s, s->seek_us)) != BBF_OK) { bbm_err(err, cap, "seek failed"); return rc; }
    }
    return BBF_OK;
}

/* one decoded frame: 1 frame, 0 end of stream, < 0 bbf_status */
static int strm_decode(bbf_media_reader *r, strm *s, AVFrame *f) {
    int ret;
    for (;;) {
        if (epoch_cancelled(r)) return BBF_CANCELLED;
        ret = avcodec_receive_frame(s->dec, f);
        if (ret >= 0) {
            s->errors = 0;
            s->frames_ok++;
            if (f->hw_frames_ctx) {
                int t;
                av_frame_unref(r->tmp);
                t = av_hwframe_transfer_data(r->tmp, f, 0);
                if (t < 0) { av_frame_unref(f); return BBF_E_INTERNAL; }
                av_frame_copy_props(r->tmp, f);
                av_frame_unref(f);
                av_frame_move_ref(f, r->tmp);
                s->hw.hw_frames++;
            } else if (s->dec->codec_type == AVMEDIA_TYPE_VIDEO) {
                s->hw.sw_frames++;
                if (r->m && r->m->hw_mode == BBM_HW_REQUIRE) { av_frame_unref(f); return BBF_E_UNSUPPORTED; }
            }
            return 1;
        }
        if (ret == AVERROR_EOF) { s->dec_eof = 1; return 0; }
        if (ret != AVERROR(EAGAIN)) {
            if (++s->errors > BBM_MAX_DECODE_ERRORS) return BBF_E_FORMAT;
            continue;
        }
        if (s->demux_eof) { s->dec_eof = 1; return 0; }   /* drained */
        ret = av_read_frame(s->fc, s->pkt);
        /* an interrupted read may still hand back a partial packet: never decode it */
        if (ret == AVERROR_EXIT || epoch_cancelled(r)) { av_packet_unref(s->pkt); return BBF_CANCELLED; }
        if (ret < 0) {
            if (ret == AVERROR(EIO) && s->fc->pb && !s->fc->pb->eof_reached) return BBF_E_IO;
            s->demux_eof = 1;
            avcodec_send_packet(s->dec, NULL);   /* flush (truncated files end here too) */
            continue;
        }
        if (s->pkt->stream_index != s->idx) { av_packet_unref(s->pkt); continue; }
        ret = avcodec_send_packet(s->dec, s->pkt);
        av_packet_unref(s->pkt);
        if (ret < 0 && ret != AVERROR(EAGAIN) && ret != AVERROR_EOF) {
            /* hardware path failing before the first frame: reopen this stream in software (PR #4 fallback) */
            if (s->hw.dev && s->frames_ok == 0 && s->errors >= 2 && r->m && r->m->hw_mode != BBM_HW_REQUIRE) {
                char e[160];
                int64_t ts = s->seek_us;
                s->force_sw = 1;
                strm_close_decoder(s);
                if (strm_open_decoder(r, s, 1, e, sizeof e) != BBF_OK) return BBF_E_FORMAT;
                snprintf(s->hw.why, sizeof s->hw.why, "hardware decode failed on the first packets: software fallback");
                if (strm_seek_now(r, s, ts) != BBF_OK) return BBF_E_FORMAT;
                continue;
            }
            if (++s->errors > BBM_MAX_DECODE_ERRORS) return BBF_E_FORMAT;
        }
    }
}

/* ------------------------------------------------------------------ open / close */
int bbm_open(bbf_module_inst *m, const char *path, int32_t apply_rotation, bbf_media_reader **out, char *err, size_t cap) {
    bbf_media_reader *r;
    AVFormatContext *fc = NULL;
    int rc, i;
    if (!out) { bbm_err(err, cap, "out is NULL"); return BBF_E_ARG; }
    *out = NULL;
    if ((rc = bbm_path_check(path, err, cap)) != BBF_OK) return rc;
    r = (bbf_media_reader *)calloc(1, sizeof *r);
    if (!r) { bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    r->magic = READER_MAGIC;
    r->m = m;
    r->irq.epoch = bbm_cancel_epoch();
    r->path = (char *)malloc(strlen(path) + 1);
    if (!r->path) { free(r); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    strcpy(r->path, path);
    r->apply_rotation = apply_rotation ? 1 : 0;
    r->vindex = r->aindex = -1;
    r->a_trim = INT64_MIN;
    if ((rc = bbm_open_input(path, &r->irq, &fc, err, cap)) != BBF_OK) { free(r->path); free(r); return rc; }
    {   /* best usable streams (same selection rules as probe) */
        int best_v = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
        int best_a = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
        if (best_v >= 0 && !bbm_video_usable(fc->streams[best_v])) best_v = -1;
        if (best_a >= 0 && !bbm_audio_usable(fc->streams[best_a])) best_a = -1;
        for (i = 0; best_v < 0 && i < (int)fc->nb_streams; i++) if (bbm_video_usable(fc->streams[i])) best_v = i;
        for (i = 0; best_a < 0 && i < (int)fc->nb_streams; i++) if (bbm_audio_usable(fc->streams[i])) best_a = i;
        r->vindex = best_v;
        r->aindex = best_a;
    }
    if (r->vindex < 0 && r->aindex < 0) {
        int any = 0;
        for (i = 0; i < (int)fc->nb_streams; i++)
            any |= fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO || fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO;
        avformat_close_input(&fc);
        free(r->path); free(r);
        bbm_err(err, cap, any ? "no supported audio/video stream" : "no audio or video streams");
        return any ? BBF_E_UNSUPPORTED : BBF_E_FORMAT;
    }
    r->duration_us = fc->duration > 0 ? fc->duration : 0;
    if (r->vindex >= 0) { r->rotation = bbm_stream_rotation(fc->streams[r->vindex]); r->v_tb = fc->streams[r->vindex]->time_base; }
    r->v.idx = r->vindex;
    r->a.idx = r->aindex;
    if (r->vindex >= 0) r->v.fc = fc; else r->a.fc = fc;   /* reuse the discovery context */
    BBM_AINC(&g_bbm.readers);          /* from here on bbm_close() releases (and decrements) */
    BBM_AINC(&g_bbm.total_readers);
    r->af = av_frame_alloc();
    r->vf = av_frame_alloc();
    r->tmp = av_frame_alloc();
    if (!r->af || !r->vf || !r->tmp) { bbm_close(r); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    /* open the first decoder now so unsupported/corrupt streams fail at open(), not at the first read */
    rc = r->vindex >= 0 ? strm_ensure(r, &r->v, 1, err, cap) : strm_ensure(r, &r->a, 0, err, cap);
    if (rc != BBF_OK) { bbm_close(r); return rc; }
    *out = r;
    return BBF_OK;
}

void bbm_close(bbf_media_reader *r) {
    if (!r || r->magic != READER_MAGIC) return;
    if (r->v.dec && (r->v.hw.hw_frames || r->v.hw.sw_frames))
        bbm_log(1, "reader closed: video frames hw=%lld sw=%lld device=%s%s%s", (long long)r->v.hw.hw_frames,
                (long long)r->v.hw.sw_frames, r->v.hw.name, r->v.hw.why[0] ? " fallback=" : "", r->v.hw.why);
    r->magic = 0;
    strm_close(&r->a);
    strm_close(&r->v);
    swr_free(&r->swr);
    av_channel_layout_uninit(&r->swr_in_layout);
    if (r->fifo) av_audio_fifo_free(r->fifo);
    av_frame_free(&r->af);
    av_frame_free(&r->vf);
    av_frame_free(&r->tmp);
    av_frame_free(&r->v_ahead);
    sws_freeContext(r->sws);
    free(r->path);
    free(r);
    BBM_ADEC(&g_bbm.readers);
}

void bbm_free_mem(void *p) { free(p); }

/* ------------------------------------------------------------------ seek */
static void audio_reset(bbf_media_reader *r) {
    swr_free(&r->swr);
    av_channel_layout_uninit(&r->swr_in_layout);
    if (r->fifo) av_audio_fifo_reset(r->fifo);
    r->a_pos_valid = 0;
    r->a_flushed = 0;
}

static int seek_us(bbf_media_reader *r, int64_t t_us) {
    int rc = BBF_OK, rv;
    if (t_us < 0) t_us = 0;
    if (r->vindex >= 0) {
        av_frame_free(&r->v_ahead);
        r->v_target_valid = 1;
        if (r->v.dec) { rv = strm_seek_now(r, &r->v, t_us); if (rv != BBF_OK) rc = rv; }
        else { r->v.seek_pending = 1; r->v.seek_us = t_us; }
        r->v.seek_us = t_us;
        r->v_target_pts = av_rescale_q(t_us, AV_TIME_BASE_Q, r->v_tb);
    }
    if (r->aindex >= 0) {
        audio_reset(r);
        r->a_target_us = t_us;
        r->a.seek_us = t_us;
        if (r->a.dec) { rv = strm_seek_now(r, &r->a, t_us); if (rv != BBF_OK) rc = rv; }
        else { r->a.seek_pending = 1; }
        r->a_trim = r->cur_valid ? av_rescale_rnd(t_us, r->cur.sample_rate, AV_TIME_BASE, AV_ROUND_DOWN) : INT64_MIN;
        if (!r->cur_valid) r->a_trim = INT64_MIN + 1;   /* resolved at the first read (rate unknown yet) */
    }
    return rc;
}

int bbm_seek(bbf_media_reader *r, bbf_time t) {
    int64_t t_us;
    if (!r || r->magic != READER_MAGIC) return BBF_E_ARG;
    if (t.timebase.den <= 0 || t.timebase.num <= 0) return BBF_E_ARG;
    if (epoch_cancelled(r)) return BBF_CANCELLED;
    t_us = av_rescale_q_rnd(t.pts, (AVRational){ t.timebase.num, t.timebase.den }, AV_TIME_BASE_Q, AV_ROUND_DOWN | AV_ROUND_PASS_MINMAX);
    return seek_us(r, t_us);
}

/* ------------------------------------------------------------------ audio */
typedef struct apay { uint32_t magic; int64_t bytes; uint8_t *data; } apay;

static void audio_release(bbf_audio_buffer *self) {
    apay *p;
    if (!self) return;
    p = (apay *)self->producer;
    self->producer = NULL;            /* a second release of the same struct is a no-op */
    if (!p || p->magic != PAYLOAD_MAGIC_A) return;
    p->magic = 0;
    BBM_AADD(&g_bbm.buffer_bytes, -p->bytes);
    av_free(p->data);
    free(p);
    BBM_ADEC(&g_bbm.audio_buffers);
}

static int want_valid(const bbf_audio_format *w) {
    return w && w->abi == BBF_INTEROP_ABI && w->size >= sizeof(bbf_audio_format) && w->sample_rate >= 8000 &&
           w->sample_rate <= 384000 && w->channels >= 1 && w->channels <= 16 && to_av_sample_fmt(w->sample_format) != AV_SAMPLE_FMT_NONE;
}

static int swr_setup(bbf_media_reader *r, const AVFrame *f) {
    AVChannelLayout ol;
    int ret;
    swr_free(&r->swr);
    av_channel_layout_default(&ol, r->cur.channels);
    ret = swr_alloc_set_opts2(&r->swr, &ol, to_av_sample_fmt(r->cur.sample_format), r->cur.sample_rate,
                              &f->ch_layout, (enum AVSampleFormat)f->format, f->sample_rate, 0, NULL);
    av_channel_layout_uninit(&ol);
    if (ret < 0) return BBF_E_INTERNAL;
    av_opt_set_double(r->swr, "rematrix_maxval", 1.0, 0);   /* downmix without clipping (stereo->mono = average) */
    if (swr_init(r->swr) < 0) { swr_free(&r->swr); return BBF_E_UNSUPPORTED; }
    av_channel_layout_uninit(&r->swr_in_layout);
    av_channel_layout_copy(&r->swr_in_layout, &f->ch_layout);
    r->swr_in_fmt = f->format;
    r->swr_in_rate = f->sample_rate;
    return BBF_OK;
}

/* converts (or flushes, f == NULL) into the FIFO */
static int swr_push(bbf_media_reader *r, const AVFrame *f) {
    int out_max, got;
    uint8_t **dst = NULL;
    int in_n = f ? f->nb_samples : 0;
    out_max = (int)swr_get_out_samples(r->swr, in_n);
    if (out_max <= 0) return BBF_OK;
    if (av_samples_alloc_array_and_samples(&dst, NULL, r->cur.channels, out_max, to_av_sample_fmt(r->cur.sample_format), 0) < 0)
        return BBF_E_INTERNAL;
    got = swr_convert(r->swr, dst, out_max, f ? (const uint8_t **)f->extended_data : NULL, in_n);
    if (got > 0 && av_audio_fifo_write(r->fifo, (void **)dst, got) < got) got = -1;
    av_freep(&dst[0]);
    av_freep(&dst);
    return got < 0 ? BBF_E_INTERNAL : BBF_OK;
}

static int fifo_push_silence(bbf_media_reader *r, int64_t n) {
    uint8_t **dst = NULL;
    while (n > 0) {
        int k = n > 48000 ? 48000 : (int)n;
        if (av_samples_alloc_array_and_samples(&dst, NULL, r->cur.channels, k, to_av_sample_fmt(r->cur.sample_format), 0) < 0)
            return BBF_E_INTERNAL;
        av_samples_set_silence(dst, 0, k, r->cur.channels, to_av_sample_fmt(r->cur.sample_format));
        if (av_audio_fifo_write(r->fifo, (void **)dst, k) < k) { av_freep(&dst[0]); av_freep(&dst); return BBF_E_INTERNAL; }
        av_freep(&dst[0]);
        av_freep(&dst);
        n -= k;
    }
    return BBF_OK;
}

/* applies the accurate-seek trim to the FIFO head */
static void fifo_trim(bbf_media_reader *r) {
    if (r->a_trim == INT64_MIN || !r->a_pos_valid) return;
    if (r->a_pos < r->a_trim) {
        int64_t drop = r->a_trim - r->a_pos;
        int have = av_audio_fifo_size(r->fifo);
        if (drop > have) drop = have;
        av_audio_fifo_drain(r->fifo, (int)drop);
        r->a_pos += drop;
    }
    if (r->a_pos >= r->a_trim) r->a_trim = INT64_MIN;
}

static int audio_fill(bbf_media_reader *r, int want_frames) {
    AVRational out_tb = { 1, r->cur.sample_rate };
    int rc;
    for (;;) {
        fifo_trim(r);
        if (av_audio_fifo_size(r->fifo) >= want_frames && r->a_trim == INT64_MIN) return BBF_OK;
        if (r->a_flushed) return BBF_OK;
        rc = strm_decode(r, &r->a, r->af);
        if (rc < 0) return rc;
        if (rc == 0) {   /* end: drain the resampler */
            if (r->swr && swr_push(r, NULL) != BBF_OK) return BBF_E_INTERNAL;
            r->a_flushed = 1;
            fifo_trim(r);
            return BBF_OK;
        }
        {
            AVFrame *f = r->af;
            int64_t fpts = f->pts != AV_NOPTS_VALUE ? f->pts : f->best_effort_timestamp;
            int64_t fstart = fpts != AV_NOPTS_VALUE ? av_rescale_q(fpts, r->a.st->time_base, out_tb) : AV_NOPTS_VALUE;
            if (f->sample_rate <= 0 || f->nb_samples <= 0 || !av_channel_layout_check(&f->ch_layout) || f->ch_layout.nb_channels > 64) {
                av_frame_unref(f);   /* undecodable frame parameters: skip like a decode error */
                if (++r->a.errors > BBM_MAX_DECODE_ERRORS) return BBF_E_FORMAT;
                continue;
            }
            if (!r->swr || f->format != r->swr_in_fmt || f->sample_rate != r->swr_in_rate ||
                av_channel_layout_compare(&f->ch_layout, &r->swr_in_layout)) {
                if (r->swr && swr_push(r, NULL) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                if ((rc = swr_setup(r, f)) != BBF_OK) { av_frame_unref(f); return rc; }
            }
            if (!r->a_pos_valid) {
                r->a_pos = fstart != AV_NOPTS_VALUE ? fstart : 0;
                r->a_pos_valid = 1;
                if (r->a_trim == INT64_MIN + 1) r->a_trim = av_rescale_rnd(r->a_target_us, r->cur.sample_rate, AV_TIME_BASE, AV_ROUND_DOWN);
            } else if (fstart != AV_NOPTS_VALUE) {
                /* continuity: expected output index of this frame's first sample */
                int64_t expect = r->a_pos + av_audio_fifo_size(r->fifo) + swr_get_delay(r->swr, r->cur.sample_rate);
                int64_t gap = fstart - expect, tol = r->cur.sample_rate / 50;   /* 20 ms */
                if (gap > tol && gap <= av_rescale(BBM_GAP_FILL_MAX_US, r->cur.sample_rate, AV_TIME_BASE)) {
                    if (swr_push(r, NULL) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                    expect = r->a_pos + av_audio_fifo_size(r->fifo);
                    if (fstart > expect && fifo_push_silence(r, fstart - expect) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                }
            }
            rc = swr_push(r, f);
            av_frame_unref(f);
            if (rc != BBF_OK) return rc;
        }
    }
}

static int read_audio_impl(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out);
int bbm_read_audio(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out) {
    int rc = read_audio_impl(r, want, max_frames, out);
    if (rc != BBF_OK && rc != BBF_E_ARG && r && r->magic == READER_MAGIC && epoch_cancelled(r)) rc = BBF_CANCELLED;
    return rc;
}
static int read_audio_impl(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out) {
    char e[256];
    int rc, n, i, planar, bps;
    apay *p;
    uint8_t *planes[16];
    if (!r || r->magic != READER_MAGIC || !out || !want || max_frames == 0) return BBF_E_ARG;
    memset(out, 0, sizeof *out);
    if (!want_valid(want)) return want && want->abi == BBF_INTEROP_ABI && want->size >= sizeof(bbf_audio_format) ? BBF_E_UNSUPPORTED : BBF_E_ARG;
    if (r->aindex < 0) return BBF_E_UNAVAILABLE;
    if (epoch_cancelled(r)) return BBF_CANCELLED;
    if (max_frames > BBM_MAX_AUDIO_FRAMES) max_frames = BBM_MAX_AUDIO_FRAMES;
    if ((rc = strm_ensure(r, &r->a, 0, e, sizeof e)) != BBF_OK) { bbm_log(3, "audio open: %s", e); return rc; }
    if (r->a.at_end) return BBF_E_NOT_FOUND;
    if (r->cur_valid && (r->cur.sample_rate != want->sample_rate || r->cur.channels != want->channels ||
                         r->cur.sample_format != want->sample_format)) {
        /* new output format: continue seamlessly from the next sample's time with a fresh converter */
        int64_t next_us = r->a_pos_valid ? av_rescale(r->a_pos, AV_TIME_BASE, r->cur.sample_rate) : r->a_target_us;
        r->cur.sample_rate = want->sample_rate;
        r->cur.channels = want->channels;
        r->cur.sample_format = want->sample_format;
        if (r->fifo) { av_audio_fifo_free(r->fifo); r->fifo = NULL; }
        audio_reset(r);
        r->a_target_us = next_us;
        if ((rc = strm_seek_now(r, &r->a, next_us)) != BBF_OK) return rc;
        r->a_trim = av_rescale_rnd(next_us, want->sample_rate, AV_TIME_BASE, AV_ROUND_DOWN);
        if (r->a.at_end) return BBF_E_NOT_FOUND;
    }
    if (!r->cur_valid) {
        r->cur.abi = BBF_INTEROP_ABI;
        r->cur.size = sizeof(bbf_audio_format);
        r->cur.sample_rate = want->sample_rate;
        r->cur.channels = want->channels;
        r->cur.sample_format = want->sample_format;
        r->cur_valid = 1;
    }
    if (!r->fifo && !(r->fifo = av_audio_fifo_alloc(to_av_sample_fmt(r->cur.sample_format), r->cur.channels, (int)max_frames)))
        return BBF_E_INTERNAL;
    if ((rc = audio_fill(r, (int)max_frames)) != BBF_OK) return rc;
    n = av_audio_fifo_size(r->fifo);
    if (n <= 0) return BBF_E_NOT_FOUND;
    if ((uint32_t)n > max_frames) n = (int)max_frames;
    planar = av_sample_fmt_is_planar(to_av_sample_fmt(r->cur.sample_format));
    bps = av_get_bytes_per_sample(to_av_sample_fmt(r->cur.sample_format));
    p = (apay *)calloc(1, sizeof *p);
    if (!p) return BBF_E_INTERNAL;
    p->bytes = (int64_t)n * r->cur.channels * bps;
    p->data = (uint8_t *)av_malloc((size_t)p->bytes + 64);
    if (!p->data) { free(p); return BBF_E_INTERNAL; }
    memset(planes, 0, sizeof planes);
    if (planar) for (i = 0; i < r->cur.channels; i++) planes[i] = p->data + (size_t)i * (size_t)n * (size_t)bps;
    else planes[0] = p->data;
    if (av_audio_fifo_read(r->fifo, (void **)planes, n) != n) { av_free(p->data); free(p); return BBF_E_INTERNAL; }
    p->magic = PAYLOAD_MAGIC_A;
    out->abi = BBF_INTEROP_ABI;
    out->size = sizeof(bbf_audio_buffer);
    out->format = r->cur;
    out->frames = (uint32_t)n;
    for (i = 0; i < 16; i++) out->planes[i] = planes[i];
    out->time.pts = r->a_pos;
    out->time.timebase.num = 1;
    out->time.timebase.den = r->cur.sample_rate;
    out->release = audio_release;
    out->producer = p;
    r->a_pos += n;
    BBM_AADD(&g_bbm.buffer_bytes, p->bytes);
    BBM_AINC(&g_bbm.audio_buffers);
    BBM_AINC(&g_bbm.total_audio_buffers);
    return BBF_OK;
}

/* ------------------------------------------------------------------ video */
typedef struct vpay { uint32_t magic; int refs; int64_t bytes; AVFrame *frame; } vpay;

static void video_retain(bbf_video_frame *self) {
    vpay *p = self ? (vpay *)self->producer : NULL;
    if (p && p->magic == PAYLOAD_MAGIC_V) BBM_AINC(&p->refs);
}
static void video_release(bbf_video_frame *self) {
    vpay *p = self ? (vpay *)self->producer : NULL;
    if (!p || p->magic != PAYLOAD_MAGIC_V) return;
    if (BBM_ADEC(&p->refs) > 0) return;
    p->magic = 0;
    BBM_AADD(&g_bbm.buffer_bytes, -p->bytes);
    av_frame_free(&p->frame);
    free(p);
    BBM_ADEC(&g_bbm.video_frames);
}

static int64_t frame_pts(const AVFrame *f) { return f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts; }

/* next frame to deliver into r->vf: 1, 0 end, < 0 status */
static int video_next(bbf_media_reader *r) {
    int rc;
    if (r->v.at_end) return 0;
    if (!r->v_target_valid) {
        if (r->v_ahead) { av_frame_unref(r->vf); av_frame_move_ref(r->vf, r->v_ahead); av_frame_free(&r->v_ahead); return 1; }
        return strm_decode(r, &r->v, r->vf);
    }
    /* accurate seek: last frame with pts <= target */
    {
        AVFrame *cand = av_frame_alloc(), *cur = av_frame_alloc();
        int have = 0;
        if (!cand || !cur) { av_frame_free(&cand); av_frame_free(&cur); return BBF_E_INTERNAL; }
        for (;;) {
            rc = strm_decode(r, &r->v, cur);
            if (rc < 0) { av_frame_free(&cand); av_frame_free(&cur); return rc; }
            if (rc == 0) {
                av_frame_free(&cur);
                r->v_target_valid = 0;
                if (!have) { av_frame_free(&cand); return 0; }
                if (cand->duration > 0 && frame_pts(cand) != AV_NOPTS_VALUE && r->v_target_pts >= frame_pts(cand) + cand->duration) {
                    av_frame_free(&cand);
                    return 0;   /* target past the last frame's end */
                }
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cand); av_frame_free(&cand);
                return 1;
            }
            if (frame_pts(cur) == AV_NOPTS_VALUE || frame_pts(cur) <= r->v_target_pts) {
                av_frame_unref(cand); av_frame_move_ref(cand, cur); have = 1;
                continue;
            }
            r->v_target_valid = 0;
            if (have) {   /* deliver the candidate, keep cur as look-ahead */
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cand);
                av_frame_free(&r->v_ahead); r->v_ahead = cur;
            } else {      /* target before the first frame: deliver the first frame */
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cur); av_frame_free(&cur);
            }
            av_frame_free(&cand);
            return 1;
        }
    }
}

typedef struct plane_geo { int w, h, elem; } plane_geo;
static int plane_layout(enum AVPixelFormat fmt, int w, int h, plane_geo g[4]) {
    int cw = (w + 1) / 2, ch = (h + 1) / 2;
    memset(g, 0, sizeof(plane_geo) * 4);
    switch (fmt) {
    case AV_PIX_FMT_BGRA: case AV_PIX_FMT_RGBA: g[0].w = w; g[0].h = h; g[0].elem = 4; return 1;
    case AV_PIX_FMT_NV12: g[0].w = w; g[0].h = h; g[0].elem = 1; g[1].w = cw; g[1].h = ch; g[1].elem = 2; return 2;
    case AV_PIX_FMT_P010LE: g[0].w = w; g[0].h = h; g[0].elem = 2; g[1].w = cw; g[1].h = ch; g[1].elem = 4; return 2;
    case AV_PIX_FMT_YUV420P:
        g[0].w = w; g[0].h = h; g[0].elem = 1; g[1].w = g[2].w = cw; g[1].h = g[2].h = ch; g[1].elem = g[2].elem = 1; return 3;
    default: return 0;
    }
}

static void rotate_plane(const uint8_t *src, int sstride, uint8_t *dst, int dstride, int w, int h, int elem, int rot) {
    int x, y;
    for (y = 0; y < h; y++) {
        const uint8_t *s = src + (size_t)y * sstride;
        for (x = 0; x < w; x++) {
            int dx, dy;
            if (rot == 90) { dx = h - 1 - y; dy = x; }
            else if (rot == 180) { dx = w - 1 - x; dy = h - 1 - y; }
            else { dx = y; dy = w - 1 - x; }   /* 270 */
            memcpy(dst + (size_t)dy * dstride + (size_t)dx * elem, s + (size_t)x * elem, (size_t)elem);
        }
    }
}

static int64_t frame_bytes(const AVFrame *f) {
    int i;
    int64_t b = 0;
    for (i = 0; i < AV_NUM_DATA_POINTERS && f->buf[i]; i++) b += (int64_t)f->buf[i]->size;
    return b;
}

static int convert_frame(bbf_media_reader *r, const AVFrame *src, enum AVPixelFormat dfmt, AVFrame **out) {
    AVFrame *dst;
    int rot = r->apply_rotation ? r->rotation : 0;
    int ret;
    *out = NULL;
    if (src->format == dfmt && rot == 0) { *out = av_frame_clone(src); return *out ? BBF_OK : BBF_E_INTERNAL; }   /* zero-copy */
    dst = av_frame_alloc();
    if (!dst) return BBF_E_INTERNAL;
    if (src->format == dfmt) {
        av_frame_ref(dst, src);
    } else {
        const int *coef;
        int srange, drange, dummy1, dummy2, b, c, s;
        const int *inv, *tbl;
        int is_rgb_out = dfmt == AV_PIX_FMT_BGRA || dfmt == AV_PIX_FMT_RGBA;
        r->sws = sws_getCachedContext(r->sws, src->width, src->height, (enum AVPixelFormat)src->format, src->width, src->height,
                                      dfmt, SWS_BILINEAR | SWS_FULL_CHR_H_INT, NULL, NULL, NULL);
        if (!r->sws) { av_frame_free(&dst); return BBF_E_UNSUPPORTED; }
        coef = sws_getCoefficients(src->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : src->colorspace == AVCOL_SPC_BT2020_NCL ||
                                   src->colorspace == AVCOL_SPC_BT2020_CL ? SWS_CS_BT2020 :
                                   (src->colorspace == AVCOL_SPC_UNSPECIFIED && src->height >= 720) ? SWS_CS_ITU709 : SWS_CS_DEFAULT);
        srange = src->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
        drange = is_rgb_out ? 1 : srange;
        if (sws_getColorspaceDetails(r->sws, (int **)&inv, &dummy1, (int **)&tbl, &dummy2, &b, &c, &s) >= 0)
            sws_setColorspaceDetails(r->sws, coef, srange, coef, drange, b, c, s);
        dst->format = dfmt;
        dst->width = src->width;
        dst->height = src->height;
        if ((ret = av_frame_get_buffer(dst, 64)) < 0) { av_frame_free(&dst); return BBF_E_INTERNAL; }
        if (sws_scale(r->sws, (const uint8_t *const *)src->data, src->linesize, 0, src->height, dst->data, dst->linesize) != src->height) {
            av_frame_free(&dst);
            return BBF_E_INTERNAL;
        }
        av_frame_copy_props(dst, src);
        if (!is_rgb_out) dst->color_range = (enum AVColorRange)(drange ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG);
    }
    if (rot) {
        plane_geo g[4];
        int np = plane_layout(dfmt, dst->width, dst->height, g), i;
        AVFrame *rf = av_frame_alloc();
        if (!rf || !np) { av_frame_free(&rf); av_frame_free(&dst); return BBF_E_UNSUPPORTED; }
        rf->format = dfmt;
        rf->width = rot == 180 ? dst->width : dst->height;
        rf->height = rot == 180 ? dst->height : dst->width;
        if (av_frame_get_buffer(rf, 64) < 0) { av_frame_free(&rf); av_frame_free(&dst); return BBF_E_INTERNAL; }
        for (i = 0; i < np; i++) rotate_plane(dst->data[i], dst->linesize[i], rf->data[i], rf->linesize[i], g[i].w, g[i].h, g[i].elem, rot);
        av_frame_copy_props(rf, dst);
        av_frame_free(&dst);
        dst = rf;
    }
    *out = dst;
    return BBF_OK;
}

static int read_video_impl(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out);
int bbm_read_video(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out) {
    int rc = read_video_impl(r, want_pixel_format, out);
    if (rc != BBF_OK && rc != BBF_E_ARG && r && r->magic == READER_MAGIC && epoch_cancelled(r)) rc = BBF_CANCELLED;
    return rc;
}
static int read_video_impl(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out) {
    char e[256];
    enum AVPixelFormat dfmt = to_av_pix_fmt(want_pixel_format);
    AVFrame *conv = NULL;
    vpay *p;
    int rc, i;
    if (!r || r->magic != READER_MAGIC || !out) return BBF_E_ARG;
    memset(out, 0, sizeof *out);
    if (dfmt == AV_PIX_FMT_NONE) return BBF_E_UNSUPPORTED;
    if (r->vindex < 0) return BBF_E_UNAVAILABLE;
    if (epoch_cancelled(r)) return BBF_CANCELLED;
    if ((rc = strm_ensure(r, &r->v, 1, e, sizeof e)) != BBF_OK) { bbm_log(3, "video open: %s", e); return rc; }
    rc = video_next(r);
    if (rc < 0) return rc;
    if (rc == 0) return BBF_E_NOT_FOUND;
    rc = convert_frame(r, r->vf, dfmt, &conv);
    av_frame_unref(r->vf);
    if (rc != BBF_OK) return rc;
    p = (vpay *)calloc(1, sizeof *p);
    if (!p) { av_frame_free(&conv); return BBF_E_INTERNAL; }
    p->magic = PAYLOAD_MAGIC_V;
    p->refs = 1;
    p->frame = conv;
    p->bytes = frame_bytes(conv);
    out->abi = BBF_INTEROP_ABI;
    out->size = sizeof(bbf_video_frame);
    out->width = conv->width;
    out->height = conv->height;
    out->pixel_format = want_pixel_format;
    for (i = 0; i < 4; i++) { out->planes[i] = conv->data[i]; out->strides[i] = conv->linesize[i]; }
    out->time.pts = frame_pts(conv) != AV_NOPTS_VALUE ? frame_pts(conv) : 0;
    out->time.timebase.num = r->v.st->time_base.num;
    out->time.timebase.den = r->v.st->time_base.den;
    out->duration.pts = conv->duration > 0 ? conv->duration : 0;
    out->duration.timebase = out->time.timebase;
    out->rotation = r->rotation;
    out->retain = video_retain;
    out->release = video_release;
    out->producer = p;
    BBM_AADD(&g_bbm.buffer_bytes, p->bytes);
    BBM_AINC(&g_bbm.video_frames);
    BBM_AINC(&g_bbm.total_video_frames);
    return BBF_OK;
}
