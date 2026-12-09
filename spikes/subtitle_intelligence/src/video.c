/* Video decode (exact frame at time t, rotation, cover-fit) and burned-in MP4 export on the PR #4 minimal FFmpeg build.
 * Preview and export share bbsi_video_frame_at() + bbsi_render_frame() + bbsi_composite_over() on the same output-frame
 * grid (t_k = k * fps_den / fps_num), so the only expected preview/export difference is the H.264 encode. */
#include "bbsi.h"
#include "bb_platform.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbsi_video {
    AVFormatContext *fc; AVCodecContext *dc; int vi, ai; AVStream *vs;
    AVFrame *cur, *nxt; int64_t cur_pts, nxt_pts; int have_cur, have_nxt, eof;
    AVPacket *pkt; struct SwsContext *sws; int sw_src_w, sw_src_h, sw_src_fmt;
    int out_w, out_h, rot; uint8_t *tmp; int64_t last_req;
    int64_t decode_us;
};
static int rotation_of(const AVStream *st) {
    const AVPacketSideData *sd = av_packet_side_data_get(st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < 9 * 4) return 0;
    double th = -av_display_rotation_get((const int32_t *)sd->data); if (isnan(th)) return 0;
    int r = (int)lrint(th) % 360; if (r < 0) r += 360; return ((r + 45) / 90 * 90) % 360;
}
static int64_t to_us(int64_t ts, AVRational tb) { return ts == AV_NOPTS_VALUE ? AV_NOPTS_VALUE : av_rescale_q(ts, tb, (AVRational){1, 1000000}); }

bbsi_video *bbsi_video_open(const char *path, int ow, int oh, bbsi_video_info *info, bbsi_err *e) {
    bbsi_video *v = (bbsi_video *)calloc(1, sizeof *v);
    if (avformat_open_input(&v->fc, path, NULL, NULL) < 0) { bbsi_seterr(e, BBSI_EIO, "cannot open %s", path); free(v); return NULL; }
    if (avformat_find_stream_info(v->fc, NULL) < 0) { bbsi_seterr(e, BBSI_EIO, "no stream info"); avformat_close_input(&v->fc); free(v); return NULL; }
    const AVCodec *dec = NULL;
    v->vi = av_find_best_stream(v->fc, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
    v->ai = av_find_best_stream(v->fc, AVMEDIA_TYPE_AUDIO, -1, v->vi, NULL, 0);
    if (v->vi < 0 || !dec) { bbsi_seterr(e, BBSI_ECAP, "no decodable video stream"); avformat_close_input(&v->fc); free(v); return NULL; }
    v->vs = v->fc->streams[v->vi];
    v->dc = avcodec_alloc_context3(dec); avcodec_parameters_to_context(v->dc, v->vs->codecpar);
    v->dc->thread_count = 0; v->dc->pkt_timebase = v->vs->time_base;
    if (avcodec_open2(v->dc, dec, NULL) < 0) { bbsi_seterr(e, BBSI_ECAP, "decoder open failed"); avcodec_free_context(&v->dc); avformat_close_input(&v->fc); free(v); return NULL; }
    v->cur = av_frame_alloc(); v->nxt = av_frame_alloc(); v->pkt = av_packet_alloc();
    v->rot = rotation_of(v->vs); v->out_w = ow; v->out_h = oh; v->last_req = -1;
    v->tmp = (uint8_t *)malloc((size_t)ow * oh * 4);
    if (info) {
        memset(info, 0, sizeof *info);
        info->w = v->vs->codecpar->width; info->h = v->vs->codecpar->height; info->rot = v->rot;
        info->duration_us = v->fc->duration > 0 ? v->fc->duration : to_us(v->vs->duration, v->vs->time_base);
        AVRational fr = av_guess_frame_rate(v->fc, v->vs, NULL); info->fps_num = fr.num; info->fps_den = fr.den ? fr.den : 1;
        AVRational rf = v->vs->r_frame_rate, af = v->vs->avg_frame_rate;
        info->vfr = (rf.num && af.num && av_cmp_q(rf, af) != 0);
        info->has_audio = v->ai >= 0; snprintf(info->codec, sizeof info->codec, "%s", dec->name);
    }
    return v;
}
int64_t bbsi_video_start_us(const bbsi_video *v) { return v->vs->start_time != AV_NOPTS_VALUE ? to_us(v->vs->start_time, v->vs->time_base) : 0; }
void bbsi_video_close(bbsi_video *v) {
    if (!v) return;
    av_frame_free(&v->cur); av_frame_free(&v->nxt); av_packet_free(&v->pkt); sws_freeContext(v->sws);
    avcodec_free_context(&v->dc); avformat_close_input(&v->fc); free(v->tmp); free(v);
}
/* decode the next frame into v->nxt; returns 0 ok, 1 eof */
static int decode_next(bbsi_video *v) {
    double t0 = bb_now();
    for (;;) {
        int r = avcodec_receive_frame(v->dc, v->nxt);
        if (r == 0) { int64_t p = v->nxt->best_effort_timestamp; v->nxt_pts = to_us(p, v->vs->time_base); if (v->nxt_pts == AV_NOPTS_VALUE) v->nxt_pts = 0;
            v->decode_us += (int64_t)((bb_now() - t0) * 1e6); return 0; }
        if (r == AVERROR_EOF) return 1;
        if (v->eof) { avcodec_send_packet(v->dc, NULL); continue; }
        if (av_read_frame(v->fc, v->pkt) < 0) { v->eof = 1; avcodec_send_packet(v->dc, NULL); continue; }
        if (v->pkt->stream_index == v->vi) avcodec_send_packet(v->dc, v->pkt);
        av_packet_unref(v->pkt);
    }
}
static void seek_to(bbsi_video *v, int64_t t) {
    int64_t ts = av_rescale_q(t, (AVRational){1, 1000000}, v->vs->time_base);
    if (v->vs->start_time != AV_NOPTS_VALUE) ts += v->vs->start_time;
    av_seek_frame(v->fc, v->vi, ts, AVSEEK_FLAG_BACKWARD);
    avcodec_flush_buffers(v->dc); v->eof = 0; v->have_cur = v->have_nxt = 0;
}
static void convert(bbsi_video *v, AVFrame *f, uint8_t *dst, int stride) {
    int sw = f->width, sh = f->height;
    int rot = v->rot, ow = v->out_w, oh = v->out_h;
    int tw = (rot == 90 || rot == 270) ? oh : ow, th = (rot == 90 || rot == 270) ? ow : oh;   /* scaled size before rotation */
    /* cover fit: crop the source to the target aspect */
    double sa = (double)sw / sh, ta = (double)tw / th; int cx = 0, cy = 0, cw = sw, ch = sh;
    if (sa > ta) { cw = (int)lround(sh * ta) & ~1; cx = ((sw - cw) / 2) & ~1; } else if (sa < ta) { ch = (int)lround(sw / ta) & ~1; cy = ((sh - ch) / 2) & ~1; }
    if (!v->sws || v->sw_src_w != cw || v->sw_src_h != ch || v->sw_src_fmt != f->format) {
        sws_freeContext(v->sws);
        v->sws = sws_getContext(cw, ch, (enum AVPixelFormat)f->format, tw, th, AV_PIX_FMT_RGBA, SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT, NULL, NULL, NULL);
        v->sw_src_w = cw; v->sw_src_h = ch; v->sw_src_fmt = f->format;
    }
    const AVPixFmtDescriptor *d = av_pix_fmt_desc_get((enum AVPixelFormat)f->format);
    const uint8_t *src[4] = {0}; int ls[4] = {0};
    for (int i = 0; i < 4 && f->data[i]; i++) {
        int sx = i ? (cx >> d->log2_chroma_w) : cx, sy = i ? (cy >> d->log2_chroma_h) : cy;
        int bpp = d->comp[0].step > 0 ? d->comp[0].step : 1; if (i && d->nb_components > 1) bpp = d->comp[1].step > 0 ? d->comp[1].step : 1;
        src[i] = f->data[i] + (size_t)sy * f->linesize[i] + (size_t)sx * bpp; ls[i] = f->linesize[i];
    }
    if (!rot) { uint8_t *dd[4] = {dst}; int dl[4] = {stride}; sws_scale(v->sws, src, ls, 0, ch, dd, dl); return; }
    uint8_t *dd[4] = {v->tmp}; int dl[4] = {tw * 4}; sws_scale(v->sws, src, ls, 0, ch, dd, dl);
    for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
        int sx, sy;
        if (rot == 90) { sx = y; sy = th - 1 - x; } else if (rot == 270) { sx = tw - 1 - y; sy = x; } else { sx = tw - 1 - x; sy = th - 1 - y; }
        memcpy(dst + (size_t)y * stride + x * 4, v->tmp + ((size_t)sy * tw + sx) * 4, 4);
    }
}
int bbsi_video_frame_at(bbsi_video *v, int64_t t, uint8_t *rgba, int stride, int64_t *pts, bbsi_err *e) {
    int64_t st = v->vs->start_time != AV_NOPTS_VALUE ? to_us(v->vs->start_time, v->vs->time_base) : 0;
    int64_t tt = t + st;
    if (v->last_req < 0 || tt < v->cur_pts || (v->have_cur && tt > v->cur_pts + 3000000) || !v->have_cur) {
        if (v->last_req < 0 || tt < v->cur_pts || tt > v->cur_pts + 3000000) seek_to(v, t);
    }
    v->last_req = tt;
    if (!v->have_cur) { if (decode_next(v)) { bbsi_seterr(e, BBSI_EIO, "no frame"); return BBSI_EIO; } av_frame_unref(v->cur); av_frame_move_ref(v->cur, v->nxt); v->cur_pts = v->nxt_pts; v->have_cur = 1; v->have_nxt = 0; }
    for (;;) {
        if (!v->have_nxt) { if (decode_next(v)) break; v->have_nxt = 1; }
        if (v->nxt_pts > tt) break;
        av_frame_unref(v->cur); av_frame_move_ref(v->cur, v->nxt); v->cur_pts = v->nxt_pts; v->have_nxt = 0;
    }
    convert(v, v->cur, rgba, stride);
    if (pts) *pts = v->cur_pts - st;
    return 0;
}


/* ------------------------------------------------------------------ audio (preserve: AAC stream copy, otherwise AAC transcode) */
typedef struct aud {
    AVFormatContext *fc; int si; AVStream *is, *os; int copy;
    AVCodecContext *dec, *enc; SwrContext *swr; AVAudioFifo *fifo; AVFrame *df, *ef; AVPacket *ip, *op;
    int64_t next_pts, out_samples, max_samples, start_us, last_us; int eof, primed; char desc[48];
} aud;
static void aud_close(aud *a) {
    if (!a) return;
    avcodec_free_context(&a->dec); avcodec_free_context(&a->enc); swr_free(&a->swr); if (a->fifo) av_audio_fifo_free(a->fifo);
    av_frame_free(&a->df); av_frame_free(&a->ef); av_packet_free(&a->ip); av_packet_free(&a->op);
    if (a->fc) avformat_close_input(&a->fc); free(a);
}
/* returns NULL + *rc=0 when the input has no audio; NULL + *rc!=0 (error set) when audio exists but cannot be preserved */
static aud *aud_open(const char *in, AVFormatContext *oc, int64_t start_us, int64_t dur_us, int force_transcode, int *rc, bbsi_err *e) {
    *rc = 0; aud *a = (aud *)calloc(1, sizeof *a); a->start_us = start_us; a->last_us = -1;
    if (avformat_open_input(&a->fc, in, NULL, NULL) < 0 || avformat_find_stream_info(a->fc, NULL) < 0) { *rc = BBSI_EIO; bbsi_seterr(e, *rc, "audio: cannot reopen input"); aud_close(a); return NULL; }
    /* no decoder argument: with one, a stream whose decoder is absent from the minimal build returns
     * AVERROR_DECODER_NOT_FOUND (negative index) - previously dereferenced (Windows CI crash on ALAC). */
    const AVCodec *dc = NULL; a->si = av_find_best_stream(a->fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (a->si < 0) { aud_close(a); return NULL; }   /* no audio stream at all */
    dc = avcodec_find_decoder(a->fc->streams[a->si]->codecpar->codec_id);
    a->is = a->fc->streams[a->si];
    const char *cname = avcodec_get_name(a->is->codecpar->codec_id);
    a->ip = av_packet_alloc(); a->op = av_packet_alloc();
    if (a->is->codecpar->codec_id == AV_CODEC_ID_AAC && !force_transcode) {
        a->copy = 1; a->os = avformat_new_stream(oc, NULL); avcodec_parameters_copy(a->os->codecpar, a->is->codecpar);
        a->os->codecpar->codec_tag = 0; a->os->time_base = a->is->time_base; snprintf(a->desc, sizeof a->desc, "copy:aac"); return a;
    }
    const AVCodec *ec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!dc || !ec) { *rc = BBSI_ECAP; bbsi_seterr(e, *rc, "audio codec '%s' cannot be %s by this build; export refused (audio would be lost). Use --strip-audio to export without audio explicitly",
                                                    cname, dc ? "re-encoded (no AAC encoder)" : "decoded"); aud_close(a); return NULL; }
    a->dec = avcodec_alloc_context3(dc); avcodec_parameters_to_context(a->dec, a->is->codecpar); a->dec->pkt_timebase = a->is->time_base;
    if (avcodec_open2(a->dec, dc, NULL) < 0) { *rc = BBSI_ECAP; bbsi_seterr(e, *rc, "audio decoder '%s' failed to open; export refused", dc->name); aud_close(a); return NULL; }
    a->enc = avcodec_alloc_context3(ec);
    int sr = a->dec->sample_rate > 0 ? a->dec->sample_rate : 48000, ok = 0;
    const int *rates = NULL; int nr = 0; avcodec_get_supported_config(a->enc, ec, AV_CODEC_CONFIG_SAMPLE_RATE, 0, (const void **)&rates, &nr);
    for (int i = 0; rates && i < nr; i++) if (rates[i] == sr) ok = 1;
    if (rates && nr > 0 && !ok) sr = 48000;
    a->enc->sample_rate = sr; a->enc->sample_fmt = AV_SAMPLE_FMT_FLTP; a->enc->time_base = (AVRational){1, sr};
    int ch = a->dec->ch_layout.nb_channels; if (ch < 1) ch = 1; if (ch > 2) ch = 2;
    av_channel_layout_default(&a->enc->ch_layout, ch);
    a->enc->bit_rate = ch == 1 ? 96000 : 160000;
    if (oc->oformat->flags & AVFMT_GLOBALHEADER) a->enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(a->enc, ec, NULL) < 0) { *rc = BBSI_ECAP; bbsi_seterr(e, *rc, "AAC encoder failed to open; export refused"); aud_close(a); return NULL; }
    AVChannelLayout inl; if (a->dec->ch_layout.nb_channels > 0) av_channel_layout_copy(&inl, &a->dec->ch_layout); else av_channel_layout_default(&inl, 1);
    if (swr_alloc_set_opts2(&a->swr, &a->enc->ch_layout, a->enc->sample_fmt, sr, &inl, a->dec->sample_fmt, a->dec->sample_rate, 0, NULL) < 0 || swr_init(a->swr) < 0) {
        av_channel_layout_uninit(&inl); *rc = BBSI_ECAP; bbsi_seterr(e, *rc, "audio resampler init failed; export refused"); aud_close(a); return NULL; }
    av_channel_layout_uninit(&inl);
    a->fifo = av_audio_fifo_alloc(a->enc->sample_fmt, ch, 4096); a->df = av_frame_alloc(); a->ef = av_frame_alloc();
    a->max_samples = av_rescale(dur_us, sr, 1000000);
    a->os = avformat_new_stream(oc, NULL); avcodec_parameters_from_context(a->os->codecpar, a->enc); a->os->time_base = a->enc->time_base;
    snprintf(a->desc, sizeof a->desc, "aac-transcode:%s", dc->name);
    return a;
}
static int aud_write_enc(aud *a, AVFormatContext *oc) {
    for (;;) {
        int r = avcodec_receive_packet(a->enc, a->op);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return 0;
        if (r < 0) return r;
        av_packet_rescale_ts(a->op, a->enc->time_base, a->os->time_base); a->op->stream_index = a->os->index;
        if (av_interleaved_write_frame(oc, a->op) < 0) return -1;
    }
}
static int aud_encode_fifo(aud *a, AVFormatContext *oc, int flush) {
    int fs = a->enc->frame_size > 0 ? a->enc->frame_size : 1024;
    while (av_audio_fifo_size(a->fifo) >= fs || (flush && av_audio_fifo_size(a->fifo) > 0)) {
        int n = av_audio_fifo_size(a->fifo) < fs ? av_audio_fifo_size(a->fifo) : fs;
        int fill = (n < fs && !(a->enc->codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME)) ? fs : n;
        av_frame_unref(a->ef); a->ef->nb_samples = fill; a->ef->format = a->enc->sample_fmt; a->ef->sample_rate = a->enc->sample_rate;
        av_channel_layout_copy(&a->ef->ch_layout, &a->enc->ch_layout);
        if (av_frame_get_buffer(a->ef, 0) < 0) return -1;
        if (fill > n) av_samples_set_silence(a->ef->data, n, fill - n, a->enc->ch_layout.nb_channels, a->enc->sample_fmt);
        if (av_audio_fifo_read(a->fifo, (void **)a->ef->data, n) < n) return -1;
        a->ef->pts = a->next_pts; a->next_pts += fill;
        if (avcodec_send_frame(a->enc, a->ef) < 0 || aud_write_enc(a, oc) < 0) return -1;
    }
    return 0;
}
/* push converted samples to the fifo, honouring the export duration */
static int aud_push(aud *a, uint8_t **data, int n) {
    if (a->max_samples > 0 && a->out_samples + n > a->max_samples) n = (int)(a->max_samples - a->out_samples);
    if (n <= 0) return 0;
    if (av_audio_fifo_write(a->fifo, (void **)data, n) < n) return -1;
    a->out_samples += n; return 0;
}
static int aud_convert_frame(aud *a, AVFrame *f) {
    int sr = a->enc->sample_rate, ch = a->enc->ch_layout.nb_channels;
    if (!a->primed) {   /* align the first sample to the video timeline: pad leading silence or drop early samples */
        a->primed = 1; int64_t p = f ? f->best_effort_timestamp : AV_NOPTS_VALUE;
        if (p != AV_NOPTS_VALUE) {
            int64_t off_us = av_rescale_q(p, a->is->time_base, (AVRational){1, 1000000}) - a->start_us;
            if (off_us > 0) { int pad = (int)av_rescale(off_us, sr, 1000000); uint8_t **sil = NULL;
                if (pad > 0 && av_samples_alloc_array_and_samples(&sil, NULL, ch, pad, a->enc->sample_fmt, 0) >= 0) {
                    av_samples_set_silence(sil, 0, pad, ch, a->enc->sample_fmt); aud_push(a, sil, pad); av_freep(&sil[0]); av_freep(&sil); } }
            else if (off_us < 0) swr_drop_output(a->swr, (int)av_rescale(-off_us, sr, 1000000));
        }
    }
    int cap = swr_get_out_samples(a->swr, f ? f->nb_samples : 0); if (cap <= 0) return 0;
    uint8_t **buf = NULL; if (av_samples_alloc_array_and_samples(&buf, NULL, ch, cap, a->enc->sample_fmt, 0) < 0) return -1;
    int got = swr_convert(a->swr, buf, cap, f ? (const uint8_t **)f->extended_data : NULL, f ? f->nb_samples : 0);
    int r = got > 0 ? aud_push(a, buf, got) : (got < 0 ? -1 : 0);
    av_freep(&buf[0]); av_freep(&buf); return r;
}
/* feed audio up to limit_us of output time (copy or transcode); final=1 drains everything */
static int aud_pump(aud *a, AVFormatContext *oc, int64_t limit_us, int64_t dur_us, int final) {
    while (!a->eof && (final || a->last_us < 0 || a->last_us <= limit_us)) {
        if (av_read_frame(a->fc, a->ip) < 0) { a->eof = 1; break; }
        if (a->ip->stream_index != a->si) { av_packet_unref(a->ip); continue; }
        int64_t pu = a->ip->pts != AV_NOPTS_VALUE ? av_rescale_q(a->ip->pts, a->is->time_base, (AVRational){1, 1000000}) - a->start_us : a->last_us;
        a->last_us = pu;
        if (a->copy) {
            if (pu > dur_us || pu < -100000) { av_packet_unref(a->ip); continue; }
            int64_t sh = av_rescale_q(a->start_us, (AVRational){1, 1000000}, a->is->time_base);
            if (a->ip->pts != AV_NOPTS_VALUE) a->ip->pts -= sh; if (a->ip->dts != AV_NOPTS_VALUE) a->ip->dts -= sh;
            av_packet_rescale_ts(a->ip, a->is->time_base, a->os->time_base); a->ip->stream_index = a->os->index; a->ip->pos = -1;
            if (av_interleaved_write_frame(oc, a->ip) < 0) return -1;
            continue;
        }
        int r = avcodec_send_packet(a->dec, a->ip); av_packet_unref(a->ip);
        if (r < 0 && r != AVERROR(EAGAIN)) continue;   /* corrupt packet: skip (decoder resyncs) */
        while (avcodec_receive_frame(a->dec, a->df) == 0) { if (aud_convert_frame(a, a->df) < 0) return -1; av_frame_unref(a->df); }
        if (aud_encode_fifo(a, oc, 0) < 0) return -1;
    }
    if (final && !a->copy) {
        avcodec_send_packet(a->dec, NULL);
        while (avcodec_receive_frame(a->dec, a->df) == 0) { if (aud_convert_frame(a, a->df) < 0) return -1; av_frame_unref(a->df); }
        if (aud_convert_frame(a, NULL) < 0) return -1;   /* swr flush */
        if (aud_encode_fifo(a, oc, 1) < 0) return -1;
        avcodec_send_frame(a->enc, NULL); if (aud_write_enc(a, oc) < 0) return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ export */
static const char *const ENC[] = {"h264_nvenc", "h264_amf", "h264_qsv", "h264_mf", "libopenh264", "mpeg4", NULL};
static AVCodecContext *open_encoder(const char *name, int W, int H, AVRational tb, AVRational fr, int kbps, int global, char *used) {
    const AVCodec *c = avcodec_find_encoder_by_name(name); if (!c) return NULL;
    AVCodecContext *x = avcodec_alloc_context3(c);
    x->width = W; x->height = H; x->time_base = tb; x->framerate = fr; x->sample_aspect_ratio = (AVRational){1, 1};
    const enum AVPixelFormat *pf = NULL; int npf = 0;
    avcodec_get_supported_config(x, c, AV_CODEC_CONFIG_PIX_FORMAT, 0, (const void **)&pf, &npf);
    x->pix_fmt = AV_PIX_FMT_YUV420P;
    for (int i = 0; pf && i < npf; i++) if (pf[i] == AV_PIX_FMT_NV12) x->pix_fmt = AV_PIX_FMT_NV12;
    if (pf && npf > 0) { int ok = 0; for (int i = 0; i < npf; i++) if (pf[i] == x->pix_fmt) ok = 1; if (!ok) x->pix_fmt = pf[0]; }
    x->bit_rate = (int64_t)kbps * 1000; x->gop_size = 2 * (fr.num / (fr.den ? fr.den : 1)); x->max_b_frames = 0;
    x->color_range = AVCOL_RANGE_MPEG; x->colorspace = AVCOL_SPC_BT709; x->color_primaries = AVCOL_PRI_BT709; x->color_trc = AVCOL_TRC_BT709;
    if (global) x->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(x, c, NULL) < 0) { avcodec_free_context(&x); return NULL; }
    snprintf(used, 32, "%s", name);
    return x;
}
static int write_packets(AVCodecContext *enc, AVFormatContext *oc, AVStream *os, AVPacket *pk) {
    for (;;) {
        int r = avcodec_receive_packet(enc, pk);
        if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return 0;
        if (r < 0) return r;
        av_packet_rescale_ts(pk, enc->time_base, os->time_base); pk->stream_index = os->index;
        if (av_interleaved_write_frame(oc, pk) < 0) return -1;
    }
}
int bbsi_export_mp4(const char *in, bbsi_renderer *r, const char *out, const bbsi_export_opts *o, bbsi_export_stats *st, bbsi_err *e) {
    memset(st, 0, sizeof *st);
    int W = o->w, H = o->h; AVRational fr = {o->fps_num, o->fps_den}, tb = {o->fps_den, o->fps_num};
    bbsi_video_info vi; bbsi_video *v = bbsi_video_open(in, W, H, &vi, e); if (!v) return e->code;
    char tmp[1300]; snprintf(tmp, sizeof tmp, "%s.partial.mp4", out);
    AVFormatContext *oc = NULL; avformat_alloc_output_context2(&oc, NULL, "mp4", tmp);
    if (!oc) { bbsi_seterr(e, BBSI_ECAP, "mp4 muxer missing"); bbsi_video_close(v); return BBSI_ECAP; }
    int global = (oc->oformat->flags & AVFMT_GLOBALHEADER) != 0;
    AVCodecContext *enc = NULL;
    if (o->encoder && o->encoder[0]) enc = open_encoder(o->encoder, W, H, tb, fr, o->bitrate_kbps ? o->bitrate_kbps : 6000, global, st->encoder);
    for (int i = 0; !enc && ENC[i] && !(o->encoder && o->encoder[0]); i++) enc = open_encoder(ENC[i], W, H, tb, fr, o->bitrate_kbps ? o->bitrate_kbps : 6000, global, st->encoder);
    if (!enc) { bbsi_seterr(e, BBSI_ECAP, "no video encoder could be opened"); avformat_free_context(oc); bbsi_video_close(v); return BBSI_ECAP; }
    AVStream *ovs = avformat_new_stream(oc, NULL); avcodec_parameters_from_context(ovs->codecpar, enc); ovs->time_base = enc->time_base;
    int64_t dur = vi.duration_us > 0 ? vi.duration_us : 1000000;
    aud *A = NULL;
    if (vi.has_audio && !o->strip_audio) {
        int arc = 0; A = aud_open(in, oc, bbsi_video_start_us(v), dur, o->force_audio_transcode, &arc, e);
        if (arc) { avcodec_free_context(&enc); avformat_free_context(oc); bbsi_video_close(v); return arc; }   /* never drop audio silently */
    }
    snprintf(st->audio, sizeof st->audio, "%s", A ? A->desc : (vi.has_audio ? "stripped (explicit)" : "none (input has no audio)"));
    if (avio_open(&oc->pb, tmp, AVIO_FLAG_WRITE) < 0 || avformat_write_header(oc, NULL) < 0) {
        bbsi_seterr(e, BBSI_EIO, "cannot write %s", tmp); avcodec_free_context(&enc); aud_close(A); avio_closep(&oc->pb); avformat_free_context(oc); bbsi_video_close(v); remove(tmp); return BBSI_EIO; }
    struct SwsContext *sws = sws_getContext(W, H, AV_PIX_FMT_RGBA, W, H, enc->pix_fmt, SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INP, NULL, NULL, NULL);
    const int *coef = sws_getCoefficients(SWS_CS_ITU709);
    sws_setColorspaceDetails(sws, coef, 1, coef, 0, 0, 1 << 16, 1 << 16);
    AVFrame *yf = av_frame_alloc(); yf->format = enc->pix_fmt; yf->width = W; yf->height = H; av_frame_get_buffer(yf, 32);
    uint8_t *px = (uint8_t *)malloc((size_t)W * H * 4);
    bbsi_frame ov = {W, H, W * 4, (uint8_t *)malloc((size_t)W * H * 4)};
    AVPacket *pk = av_packet_alloc();
    int64_t nframes = av_rescale(dur, fr.num, (int64_t)fr.den * 1000000);
    int rc = 0; double rms = 0, ems = 0;
    uint8_t *seqmask = NULL; int seq_w = 0, seq_h = 0;
    for (int64_t k = 0; k < nframes; k++) {
        if ((o->cancel_cb && o->cancel_cb(o->user)) || (o->cancel && *o->cancel)) { st->cancelled = 1; rc = BBSI_ECANCEL; break; }
        if (o->cancel_after_frames > 0 && k >= o->cancel_after_frames) { st->cancelled = 1; rc = BBSI_ECANCEL; break; }   /* test hook */
        int64_t t = av_rescale(k, (int64_t)fr.den * 1000000, fr.num);
        if (bbsi_video_frame_at(v, t, px, W * 4, NULL, e)) { rc = BBSI_EIO; break; }
        const uint8_t *mk = o->mask; int mkw = o->mask_w, mkh = o->mask_h;
        if (o->mask_dir) {
            char mp[1300]; snprintf(mp, sizeof mp, "%s/f%06lld.pgm", o->mask_dir, (long long)k);
            if (bb_file_exists(mp)) { bbsi_err me = {0}; int w2, h2; uint8_t *nm = bbsi_pgm_read(mp, &w2, &h2, &me);
                if (!nm) { bbsi_seterr(e, me.code, "mask frame %lld: %s", (long long)k, me.msg); rc = me.code; break; }   /* malformed mask: fail, never guess */
                free(seqmask); seqmask = nm; seq_w = w2; seq_h = h2; }
            if (seqmask) { mk = seqmask; mkw = seq_w; mkh = seq_h; }   /* missing file: keep the previous mask (hold) */
        }
        double a = bb_now();
        bbsi_render_frame(r, t, &ov, mk, mkw, mkh, NULL);
        bbsi_composite_over(px, W * 4, &ov);
        rms += (bb_now() - a) * 1000;
        a = bb_now();
        av_frame_make_writable(yf);
        const uint8_t *sp[4] = {px}; int sl[4] = {W * 4};
        sws_scale(sws, sp, sl, 0, H, yf->data, yf->linesize);
        yf->pts = k;
        if (avcodec_send_frame(enc, yf) < 0 || write_packets(enc, oc, ovs, pk) < 0) { bbsi_seterr(e, BBSI_EIO, "encode failed"); rc = BBSI_EIO; break; }
        ems += (bb_now() - a) * 1000;
        /* interleave audio up to the current video time */
        if (A && aud_pump(A, oc, t + 500000, dur, 0) < 0) { bbsi_seterr(e, BBSI_EIO, "audio %s failed", A->desc); rc = BBSI_EIO; break; }
        st->frames++;
        if (o->progress) o->progress(o->user, t / 1e6, dur / 1e6);
    }
    if (!rc) { avcodec_send_frame(enc, NULL); if (write_packets(enc, oc, ovs, pk) < 0) { bbsi_seterr(e, BBSI_EIO, "encode flush failed"); rc = BBSI_EIO; } }
    if (!rc && A && aud_pump(A, oc, dur, dur, 1) < 0) { bbsi_seterr(e, BBSI_EIO, "audio %s flush failed", A->desc); rc = BBSI_EIO; }
    if (!rc && av_write_trailer(oc) < 0) { bbsi_seterr(e, BBSI_EIO, "mp4 trailer failed"); rc = BBSI_EIO; }
    avio_closep(&oc->pb);
    st->seconds = st->frames * (double)fr.den / fr.num; st->render_ms = rms; st->encode_ms = ems; st->decode_ms = v->decode_us / 1000.0;
    free(seqmask); av_packet_free(&pk); av_frame_free(&yf); sws_freeContext(sws); free(px); free(ov.rgba);
    avcodec_free_context(&enc); aud_close(A); avformat_free_context(oc); bbsi_video_close(v);
    if (rc) { remove(tmp); if (rc == BBSI_ECANCEL) bbsi_seterr(e, BBSI_ECANCEL, "export cancelled after %d frames; partial file removed", st->frames); return rc; }
    remove(out);
    if (bb_rename(tmp, out)) { bbsi_seterr(e, BBSI_EIO, "rename failed"); return BBSI_EIO; }
    return 0;
}
