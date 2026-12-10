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
    char why[256];              /* why frames are (or may be) software */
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
    int64_t skip_before;        /* drop decoded frames with pts < this (software re-open after a refused hw format) */
    int after_seek;             /* next packet read is the first after a seek */
    int64_t seek_key_ts;        /* min(pts, dts) of that first packet (stream time base), AV_NOPTS_VALUE unknown */
} strm;

/* strm_decode() result for "one frame decoded". Distinct from every bbf_status (BBF_CANCELLED == 1): PH06-G02 R1 / D1 */
#define DEC_GOT 1000

struct bbf_media_reader {
    uint32_t magic;
    bbf_module_inst *m;
    char *path;
    bbm_interrupt irq;
    int cancelled;              /* media@1 minor 1: set once by bbm_cancel() (any thread), read through irq.extra */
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
    int64_t a_target_us;        /* last seek target, floor in us (demuxer positioning only) */
    int64_t a_tgt_pts;          /* last seek target as the caller's rational (exact sample selection, R5) */
    AVRational a_tgt_tb;
    int64_t a_break_at;         /* FIFO samples before a timeline discontinuity (gap > 10 s), -1 none (R3) */
    int64_t a_break_pos;        /* output sample index after that discontinuity */
    int64_t a_overlap_events, a_overlap_samples;   /* diagnostics, logged on close */
    int64_t a_prov;             /* FIFO tail samples kept from a frame that overlapped (its non-repeated remainder): held
                                   back until the next frame confirms them or claims the same media time (N1) */
    int a_flushed;
    /* video */
    AVFrame *v_ahead;           /* decoded look-ahead frame (owned) */
    int v_target_valid;
    int64_t v_target_pts;       /* stream time base */
    int v_retries;              /* open-GOP / leading-picture re-seeks for the current target (R2) */
    AVRational v_tb;
    struct SwsContext *sws;
};

#define READER_MAGIC 0x52424D42u

/* cancelled by cancel_all() (process-wide epoch) or by this reader's own cancel() (media@1 minor 1) */
static int epoch_cancelled(const bbf_media_reader *r) { return bbm_cancel_epoch() != r->irq.epoch || BBM_ALOAD(&r->cancelled); }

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
        if (s->hw.dev) s->dec->thread_count = 1;   /* hardware surfaces: one thread; re-opened with threads if refused */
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
    s->skip_before = AV_NOPTS_VALUE;
    return BBF_OK;
}

/* raw demuxer seek in stream time base (key frame at or before ts) */
static int strm_seek_ts(strm *s, int64_t ts) {
    int ret;
    if (s->st->start_time != AV_NOPTS_VALUE && ts < s->st->start_time) ts = s->st->start_time;
    ret = av_seek_frame(s->fc, s->idx, ts, AVSEEK_FLAG_BACKWARD);
    if (ret == AVERROR_EXIT) return BBF_CANCELLED;
    if (ret < 0) return BBF_E_FORMAT;
    if (s->dec) avcodec_flush_buffers(s->dec);
    s->demux_eof = s->dec_eof = 0;
    s->errors = 0;
    s->after_seek = 1;
    s->seek_key_ts = AV_NOPTS_VALUE;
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
    s->after_seek = 1;
    s->seek_key_ts = AV_NOPTS_VALUE;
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

static int64_t frame_pts(const AVFrame *f) { return f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts; }

/* hardware device present but the decoder refused its format for this stream: the frames are software frames decoded
 * with one thread. Re-open the decoder in software with frame/slice threads and continue exactly at frame `pts` (R4). */
static int strm_reopen_threaded(bbf_media_reader *r, strm *s, int64_t pts) {
    char e[160], why[192], dev[32];
    int64_t hwf = s->hw.hw_frames, swf = s->hw.sw_frames;
    int rc;
    memcpy(dev, s->hw.name, sizeof dev);
    {   /* bounded copy (keeps GCC's -Wformat-truncation analysis exact) */
        size_t l = strlen(s->hw.why);
        if (l > sizeof why - 1) l = sizeof why - 1;
        memcpy(why, s->hw.why, l);
        why[l] = 0;
    }
    s->force_sw = 1;
    strm_close_decoder(s);
    if ((rc = strm_open_decoder(r, s, 1, e, sizeof e)) != BBF_OK) return rc;
    snprintf(s->hw.why, sizeof s->hw.why, "%s (software decoder re-opened with %d threads)", why, s->dec->thread_count);
    memcpy(s->hw.name, dev, sizeof s->hw.name);   /* keep naming the device that refused the format (diagnostics) */
    s->hw.refused = 1;
    s->hw.hw_frames = hwf;
    s->hw.sw_frames = swf;
    if (pts == AV_NOPTS_VALUE) return strm_seek_now(r, s, s->seek_us);
    rc = strm_seek_ts(s, pts);
    s->skip_before = pts;
    return rc;
}

/* one decoded frame: DEC_GOT frame, 0 end of stream, otherwise a bbf_status (BBF_CANCELLED or < 0) */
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
                if (r->m && r->m->hw_mode == BBM_HW_REQUIRE) { s->hw.sw_frames++; av_frame_unref(f); return BBF_E_UNSUPPORTED; }
                if (s->hw.dev && s->hw.refused && !s->force_sw) {
                    int64_t p = frame_pts(f);
                    int rc;
                    av_frame_unref(f);
                    if ((rc = strm_reopen_threaded(r, s, p)) != BBF_OK) return rc;
                    continue;
                }
                s->hw.sw_frames++;
            }
            if (s->skip_before != AV_NOPTS_VALUE) {
                int64_t p = frame_pts(f);
                if (p != AV_NOPTS_VALUE && p < s->skip_before) { av_frame_unref(f); continue; }
                s->skip_before = AV_NOPTS_VALUE;
            }
            return DEC_GOT;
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
        if (s->after_seek) {   /* remember where the seek landed (key frame) for open-GOP retries (R2) */
            int64_t a = s->pkt->pts, b = s->pkt->dts;
            s->seek_key_ts = a == AV_NOPTS_VALUE ? b : b == AV_NOPTS_VALUE ? a : (a < b ? a : b);
            s->after_seek = 0;
        }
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
                {
                    int rc2 = strm_seek_now(r, s, ts);
                    if (rc2 != BBF_OK) return rc2 == BBF_CANCELLED ? BBF_CANCELLED : BBF_E_FORMAT;
                }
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
    r->irq.extra = &r->cancelled;   /* FFmpeg I/O interrupt also honours the per-reader cancel */
    r->path = (char *)malloc(strlen(path) + 1);
    if (!r->path) { free(r); bbm_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    strcpy(r->path, path);
    r->apply_rotation = apply_rotation ? 1 : 0;
    r->vindex = r->aindex = -1;
    r->a_trim = INT64_MIN;
    r->a_break_at = -1;
    r->a_tgt_tb = (AVRational){ 1, AV_TIME_BASE };
    if ((rc = bbm_open_input(path, &r->irq, &fc, err, cap)) != BBF_OK) {
        /* PH06-GH02: an open interrupted by cancel_all()/cancel() is a cancellation, not a damaged file */
        if (rc != BBF_E_ARG && epoch_cancelled(r)) rc = BBF_CANCELLED;
        free(r->path); free(r); return rc;
    }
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
    if (r->a_overlap_events)
        bbm_log(1, "reader closed: audio overlaps %lld, %lld repeated samples dropped", (long long)r->a_overlap_events,
                (long long)r->a_overlap_samples);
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

/* media@1 minor 1 (native contract 1.5.0): the reader's current call returns BBF_CANCELLED within one packet/decoder step
 * (the FFmpeg interrupt callback and every decode-loop check read the flag) and every later call until close() does too.
 * Only a store: never frees, never touches the decoder, safe concurrently with a call on the owner thread. */
int bbm_cancel(bbf_media_reader *r) {
    if (!r) return BBF_E_ARG;
    BBM_ASTORE(&r->cancelled, 1);
    return BBF_OK;
}

void bbm_free_mem(void *p) { free(p); }

/* ------------------------------------------------------------------ seek */
static void audio_reset(bbf_media_reader *r) {
    swr_free(&r->swr);
    av_channel_layout_uninit(&r->swr_in_layout);
    if (r->fifo) av_audio_fifo_reset(r->fifo);
    r->a_pos_valid = 0;
    r->a_flushed = 0;
    r->a_break_at = -1;
    r->a_prov = 0;
}

static int seek_impl(bbf_media_reader *r, int64_t t_us, int64_t tpts, AVRational ttb) {
    int rc = BBF_OK, rv;
    if (t_us < 0 || tpts < 0) { t_us = 0; tpts = 0; }
    if (r->vindex >= 0) {
        av_frame_free(&r->v_ahead);
        r->v_target_valid = 1;
        if (r->v.dec) { rv = strm_seek_now(r, &r->v, t_us); if (rv != BBF_OK) rc = rv; }
        else { r->v.seek_pending = 1; r->v.seek_us = t_us; }
        r->v.seek_us = t_us;
        /* frame displayed at t = last frame with pts <= t; frame pts are integers, so pts <= floor(t in tb) exactly */
        r->v_target_pts = av_rescale_q_rnd(tpts, ttb, r->v_tb, AV_ROUND_DOWN | AV_ROUND_PASS_MINMAX);
        r->v_retries = 0;
    }
    if (r->aindex >= 0) {
        audio_reset(r);
        r->a_target_us = t_us;
        r->a.seek_us = t_us;
        if (r->a.dec) { rv = strm_seek_now(r, &r->a, t_us); if (rv != BBF_OK) rc = rv; }
        else { r->a.seek_pending = 1; }
        r->a_tgt_pts = tpts;
        r->a_tgt_tb = ttb;
        /* first output sample at t: index floor(t * rate) of the output grid, from the rational (no us round trip) */
        r->a_trim = r->cur_valid ? av_rescale_q_rnd(tpts, ttb, (AVRational){ 1, r->cur.sample_rate }, AV_ROUND_DOWN | AV_ROUND_PASS_MINMAX) : INT64_MIN;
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
    return seek_impl(r, t_us, t.pts, (AVRational){ t.timebase.num, t.timebase.den });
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

/* converts (or flushes, f == NULL) into the FIFO; the first `skip` input samples of f are not converted (overlap, N1) */
static int swr_push_skip(bbf_media_reader *r, const AVFrame *f, int skip) {
    int out_max, got, c;
    uint8_t **dst = NULL;
    const uint8_t *in[64];
    int in_n = f ? f->nb_samples - skip : 0;
    if (f && in_n <= 0) return BBF_OK;
    if (f) {
        int planar = av_sample_fmt_is_planar((enum AVSampleFormat)f->format);
        int bps = av_get_bytes_per_sample((enum AVSampleFormat)f->format);
        int np = planar ? f->ch_layout.nb_channels : 1;
        size_t off = (size_t)skip * (size_t)bps * (size_t)(planar ? 1 : f->ch_layout.nb_channels);
        for (c = 0; c < np && c < 64; c++) in[c] = f->extended_data[c] + off;
    }
    out_max = (int)swr_get_out_samples(r->swr, in_n);
    if (out_max <= 0) return BBF_OK;
    if (av_samples_alloc_array_and_samples(&dst, NULL, r->cur.channels, out_max, to_av_sample_fmt(r->cur.sample_format), 0) < 0)
        return BBF_E_INTERNAL;
    got = swr_convert(r->swr, dst, out_max, f ? in : NULL, in_n);
    if (got > 0 && av_audio_fifo_write(r->fifo, (void **)dst, got) < got) got = -1;
    av_freep(&dst[0]);
    av_freep(&dst);
    return got < 0 ? BBF_E_INTERNAL : BBF_OK;
}
static int swr_push(bbf_media_reader *r, const AVFrame *f) { return swr_push_skip(r, f, 0); }

/* removes the newest k samples of the FIFO (provisional overlap remainder superseded by a later frame) */
static int fifo_drop_tail(bbf_media_reader *r, int64_t k) {
    int n = av_audio_fifo_size(r->fifo), keep;
    uint8_t **tmp = NULL;
    if (k <= 0) return BBF_OK;
    if (k >= n) { av_audio_fifo_reset(r->fifo); return BBF_OK; }
    keep = n - (int)k;
    if (av_samples_alloc_array_and_samples(&tmp, NULL, r->cur.channels, keep, to_av_sample_fmt(r->cur.sample_format), 0) < 0)
        return BBF_E_INTERNAL;
    if (av_audio_fifo_peek(r->fifo, (void **)tmp, keep) != keep) { av_freep(&tmp[0]); av_freep(&tmp); return BBF_E_INTERNAL; }
    av_audio_fifo_reset(r->fifo);
    if (av_audio_fifo_write(r->fifo, (void **)tmp, keep) < keep) { av_freep(&tmp[0]); av_freep(&tmp); return BBF_E_INTERNAL; }
    av_freep(&tmp[0]);
    av_freep(&tmp);
    return BBF_OK;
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
    while (r->a_trim != INT64_MIN && r->a_pos_valid) {
        int64_t drop, lim;
        if (r->a_pos >= r->a_trim) { r->a_trim = INT64_MIN; break; }
        drop = r->a_trim - r->a_pos;
        lim = r->a_break_at >= 0 ? r->a_break_at : av_audio_fifo_size(r->fifo);
        if (drop > lim) drop = lim;
        if (drop <= 0) break;
        av_audio_fifo_drain(r->fifo, (int)drop);
        r->a_pos += drop;
        if (r->a_break_at >= 0 && (r->a_break_at -= drop) == 0) { r->a_pos = r->a_break_pos; r->a_break_at = -1; }
    }
}

/* output-rate media time of the next sample that would enter the FIFO (after a pending > 10 s jump: on the new timeline) */
static int64_t audio_expect(const bbf_media_reader *r) {
    int64_t n = av_audio_fifo_size(r->fifo);
    return r->a_break_at >= 0 ? r->a_break_pos + (n - r->a_break_at) : r->a_pos + n;
}

static int audio_fill(bbf_media_reader *r, int want_frames) {
    AVRational out_tb = { 1, r->cur.sample_rate };
    int rc;
    for (;;) {
        fifo_trim(r);
        if (r->a_prov > av_audio_fifo_size(r->fifo)) r->a_prov = av_audio_fifo_size(r->fifo);
        if (av_audio_fifo_size(r->fifo) - r->a_prov >= want_frames && r->a_trim == INT64_MIN) return BBF_OK;
        if (r->a_break_at >= 0 && r->a_trim == INT64_MIN) return BBF_OK;   /* deliver up to the discontinuity first */
        if (r->a_flushed) return BBF_OK;
        rc = strm_decode(r, &r->a, r->af);
        if (rc != DEC_GOT && rc != 0) return rc;
        if (rc == 0) {   /* end: drain the resampler */
            if (r->swr && swr_push(r, NULL) != BBF_OK) return BBF_E_INTERNAL;
            r->a_flushed = 1;
            r->a_prov = 0;   /* nothing later claims that time: the remainder stands */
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
                if (r->a_trim == INT64_MIN + 1)
                    r->a_trim = av_rescale_q_rnd(r->a_tgt_pts, r->a_tgt_tb, out_tb, AV_ROUND_DOWN | AV_ROUND_PASS_MINMAX);
            } else if (fstart != AV_NOPTS_VALUE) {
                /* continuity (R3): expected output index of this frame's first sample. Gaps larger than the timestamp
                 * resolution (one stream tick in output samples, + 2 samples of resampler rounding) are never absorbed:
                 * up to 10 s they are filled with silence; longer gaps become a visible jump of bbf_audio_buffer.time
                 * (the next buffer starts exactly at the media time after the gap), so time == media time always. */
                int64_t expect = audio_expect(r) + swr_get_delay(r->swr, r->cur.sample_rate);
                int64_t gap = fstart - expect;
                int64_t tol = av_rescale_q_rnd(1, r->a.st->time_base, out_tb, AV_ROUND_UP) + 2;
                if (gap >= -tol) r->a_prov = 0;   /* no overlap: a pending overlap remainder is confirmed */
                if (gap > tol) {
                    if (swr_push(r, NULL) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                    swr_free(&r->swr);   /* fresh converter after the gap (no stale filter history) */
                    if ((rc = swr_setup(r, f)) != BBF_OK) { av_frame_unref(f); return rc; }
                    expect = audio_expect(r);
                    if (fstart - expect <= av_rescale(BBM_GAP_FILL_MAX_US, r->cur.sample_rate, AV_TIME_BASE)) {
                        if (fstart > expect && fifo_push_silence(r, fstart - expect) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                    } else {
                        r->a_break_at = av_audio_fifo_size(r->fifo);   /* samples still belonging to the old timeline */
                        r->a_break_pos = fstart;
                        if (r->a_break_at == 0) { r->a_pos = fstart; r->a_break_at = -1; }
                    }
                } else if (gap < -tol) {
                    /* overlap (N1): this frame starts before media time already delivered (repeated or clamped
                     * timestamps). Its first (expect - fstart) output samples repeat that time span and are dropped,
                     * so the remaining samples land exactly on their media time; a frame entirely inside the delivered
                     * span is dropped whole. No time label is rewritten and no drift accumulates. */
                    int64_t start;
                    if (swr_push(r, NULL) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                    swr_free(&r->swr);
                    if ((rc = swr_setup(r, f)) != BBF_OK) { av_frame_unref(f); return rc; }
                    expect = audio_expect(r);
                    if (r->a_prov > 0) {
                        /* the provisional remainder of an earlier overlapping frame claims the same time as this
                         * frame: the later frame wins over samples not yet delivered (e.g. muxer-clamped timestamps
                         * followed by the first correctly stamped frame); delivered samples are never retracted */
                        int64_t k = expect - fstart < r->a_prov ? expect - fstart : r->a_prov;
                        if (r->a_break_at >= 0 && k > av_audio_fifo_size(r->fifo) - r->a_break_at) k = av_audio_fifo_size(r->fifo) - r->a_break_at;
                        if (fifo_drop_tail(r, k) != BBF_OK) { av_frame_unref(f); return BBF_E_INTERNAL; }
                        r->a_overlap_samples += k;
                        r->a_prov = 0;
                        expect = audio_expect(r);
                    }
                    {   /* skip the input samples whose media time precedes `expect` (computed in the input
                         * domain, so the resampler never sees the repeated span and keeps no residue of it) */
                        int64_t fin = av_rescale_q(fpts, r->a.st->time_base, (AVRational){ 1, f->sample_rate });
                        int64_t skip = av_rescale(expect, f->sample_rate, r->cur.sample_rate) - fin;
                        if (skip < 0) skip = 0;
                        if (skip > f->nb_samples) skip = f->nb_samples;
                        r->a_overlap_events++;
                        r->a_overlap_samples += expect > fstart ? expect - fstart : 0;
                        start = expect;
                        rc = swr_push_skip(r, f, (int)skip);
                    }
                    av_frame_unref(f);
                    if (rc != BBF_OK) return rc;
                    /* remainder (output samples after the repeated span, incl. those still in the resampler) */
                    r->a_prov = audio_expect(r) + swr_get_delay(r->swr, r->cur.sample_rate) - start;
                    if (r->a_prov < 0) r->a_prov = 0;
                    continue;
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
        int64_t npts = r->a_pos_valid ? r->a_pos : r->a_tgt_pts;
        AVRational ntb = r->a_pos_valid ? (AVRational){ 1, r->cur.sample_rate } : r->a_tgt_tb;
        r->cur.sample_rate = want->sample_rate;
        r->cur.channels = want->channels;
        r->cur.sample_format = want->sample_format;
        if (r->fifo) { av_audio_fifo_free(r->fifo); r->fifo = NULL; }
        audio_reset(r);
        r->a_target_us = next_us;
        if ((rc = strm_seek_now(r, &r->a, next_us)) != BBF_OK) return rc;
        r->a_tgt_pts = npts;
        r->a_tgt_tb = ntb;
        r->a_trim = av_rescale_q_rnd(npts, ntb, (AVRational){ 1, want->sample_rate }, AV_ROUND_DOWN | AV_ROUND_PASS_MINMAX);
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
    if (r->a_break_at >= 0 && n > r->a_break_at) n = (int)r->a_break_at;   /* one buffer never spans a discontinuity */
    if (r->a_prov > 0 && n > av_audio_fifo_size(r->fifo) - r->a_prov) n = av_audio_fifo_size(r->fifo) - (int)r->a_prov;   /* unconfirmed overlap remainder */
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
    if (r->a_break_at >= 0) {
        r->a_break_at -= n;
        if (r->a_break_at <= 0) { r->a_pos = r->a_break_pos; r->a_break_at = -1; }
    }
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

/* next frame to deliver into r->vf: DEC_GOT, 0 end, otherwise a bbf_status */
static int video_next(bbf_media_reader *r) {
    int rc;
    if (r->v.at_end) return 0;
    if (!r->v_target_valid) {
        if (r->v_ahead) { av_frame_unref(r->vf); av_frame_move_ref(r->vf, r->v_ahead); av_frame_free(&r->v_ahead); return DEC_GOT; }
        return strm_decode(r, &r->v, r->vf);
    }
    /* accurate seek: the frame displayed at the target = last frame with pts <= target (R2) */
    {
        AVFrame *cand = av_frame_alloc(), *cur = av_frame_alloc();
        int have = 0, first = 1;
        int64_t cand_end = AV_NOPTS_VALUE, last_key = INT64_MAX;
        int64_t nominal = 0;   /* nominal frame duration (stream time base) for frames that carry none */
        if (r->v.st->avg_frame_rate.num > 0 && r->v.st->avg_frame_rate.den > 0)
            nominal = av_rescale_q(1, av_inv_q(r->v.st->avg_frame_rate), r->v.st->time_base);
        if (!cand || !cur) { av_frame_free(&cand); av_frame_free(&cur); return BBF_E_INTERNAL; }
        for (;;) {
            int64_t p;
            rc = strm_decode(r, &r->v, cur);
            if (rc != DEC_GOT && rc != 0) { av_frame_free(&cand); av_frame_free(&cur); return rc; }
            if (rc == 0) {
                av_frame_free(&cur);
                r->v_target_valid = 0;
                if (!have) { av_frame_free(&cand); return 0; }
                if (cand_end != AV_NOPTS_VALUE && r->v_target_pts >= cand_end) {
                    av_frame_free(&cand);
                    return 0;   /* target past the last frame's end */
                }
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cand); av_frame_free(&cand);
                return DEC_GOT;
            }
            p = frame_pts(cur);
            if (p == AV_NOPTS_VALUE && cand_end != AV_NOPTS_VALUE) {
                /* no timestamp (e.g. frames drained at the end of a reordered stream): derive it from the previous
                 * frame instead of accepting it as "<= target" */
                p = cand_end;
                cur->pts = cur->best_effort_timestamp = p;
            }
            if (first && p != AV_NOPTS_VALUE && p > r->v_target_pts && r->v_retries < BBM_SEEK_RETRIES &&
                r->v.seek_key_ts != AV_NOPTS_VALUE && r->v.seek_key_ts < last_key && (r->v.st->start_time == AV_NOPTS_VALUE || r->v.seek_key_ts > r->v.st->start_time)) {
                /* the first decodable frame is already after the target: the target is a leading (RASL) picture of the
                 * key frame the seek landed on (open GOP / CRA) or the index pointed past it. Seek to the previous key
                 * frame so the leading pictures become decodable, and decode forward again. */
                r->v_retries++;
                last_key = r->v.seek_key_ts;
                av_frame_unref(cur);
                if ((rc = strm_seek_ts(&r->v, r->v.seek_key_ts - 1)) != BBF_OK) { av_frame_free(&cand); av_frame_free(&cur); return rc; }
                continue;
            }
            first = 0;
            if (p == AV_NOPTS_VALUE || p <= r->v_target_pts) {
                av_frame_unref(cand); av_frame_move_ref(cand, cur); have = 1;
                cand_end = p == AV_NOPTS_VALUE ? AV_NOPTS_VALUE : cand->duration > 0 ? p + cand->duration : nominal > 0 ? p + nominal : AV_NOPTS_VALUE;
                continue;
            }
            r->v_target_valid = 0;
            if (have) {   /* deliver the candidate, keep cur as look-ahead */
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cand);
                av_frame_free(&r->v_ahead); r->v_ahead = cur;
            } else {      /* target before the first frame of the stream: deliver the first frame */
                av_frame_unref(r->vf); av_frame_move_ref(r->vf, cur); av_frame_free(&cur);
            }
            av_frame_free(&cand);
            return DEC_GOT;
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
    if (rc == 0) return BBF_E_NOT_FOUND;
    if (rc != DEC_GOT) return rc;   /* BBF_CANCELLED or an error: never convert an empty frame (R1 / D1) */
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
