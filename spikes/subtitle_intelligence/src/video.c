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
    /* a second demuxer for audio packets (stream copy, AAC only) */
    AVFormatContext *afc = NULL; int ai = -1;
    if (vi.has_audio && avformat_open_input(&afc, in, NULL, NULL) >= 0 && avformat_find_stream_info(afc, NULL) >= 0) {
        ai = av_find_best_stream(afc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
        if (ai >= 0 && afc->streams[ai]->codecpar->codec_id != AV_CODEC_ID_AAC) ai = -2;
    }
    char tmp[1300]; snprintf(tmp, sizeof tmp, "%s.partial.mp4", out);
    AVFormatContext *oc = NULL; avformat_alloc_output_context2(&oc, NULL, "mp4", tmp);
    if (!oc) { bbsi_seterr(e, BBSI_ECAP, "mp4 muxer missing"); bbsi_video_close(v); if (afc) avformat_close_input(&afc); return BBSI_ECAP; }
    int global = (oc->oformat->flags & AVFMT_GLOBALHEADER) != 0;
    AVCodecContext *enc = NULL;
    if (o->encoder && o->encoder[0]) enc = open_encoder(o->encoder, W, H, tb, fr, o->bitrate_kbps ? o->bitrate_kbps : 6000, global, st->encoder);
    for (int i = 0; !enc && ENC[i] && !(o->encoder && o->encoder[0]); i++) enc = open_encoder(ENC[i], W, H, tb, fr, o->bitrate_kbps ? o->bitrate_kbps : 6000, global, st->encoder);
    if (!enc) { bbsi_seterr(e, BBSI_ECAP, "no video encoder could be opened"); avformat_free_context(oc); bbsi_video_close(v); if (afc) avformat_close_input(&afc); return BBSI_ECAP; }
    AVStream *ovs = avformat_new_stream(oc, NULL); avcodec_parameters_from_context(ovs->codecpar, enc); ovs->time_base = enc->time_base;
    AVStream *oas = NULL;
    if (ai >= 0) { oas = avformat_new_stream(oc, NULL); avcodec_parameters_copy(oas->codecpar, afc->streams[ai]->codecpar); oas->codecpar->codec_tag = 0; oas->time_base = afc->streams[ai]->time_base; }
    if (avio_open(&oc->pb, tmp, AVIO_FLAG_WRITE) < 0 || avformat_write_header(oc, NULL) < 0) {
        bbsi_seterr(e, BBSI_EIO, "cannot write %s", tmp); avcodec_free_context(&enc); avformat_free_context(oc); bbsi_video_close(v); if (afc) avformat_close_input(&afc); return BBSI_EIO; }
    struct SwsContext *sws = sws_getContext(W, H, AV_PIX_FMT_RGBA, W, H, enc->pix_fmt, SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INP, NULL, NULL, NULL);
    const int *coef = sws_getCoefficients(SWS_CS_ITU709);
    sws_setColorspaceDetails(sws, coef, 1, coef, 0, 0, 1 << 16, 1 << 16);
    AVFrame *yf = av_frame_alloc(); yf->format = enc->pix_fmt; yf->width = W; yf->height = H; av_frame_get_buffer(yf, 32);
    uint8_t *px = (uint8_t *)malloc((size_t)W * H * 4);
    bbsi_frame ov = {W, H, W * 4, (uint8_t *)malloc((size_t)W * H * 4)};
    AVPacket *pk = av_packet_alloc(), *ap = av_packet_alloc();
    int64_t dur = vi.duration_us > 0 ? vi.duration_us : 1000000;
    int64_t nframes = av_rescale(dur, fr.num, (int64_t)fr.den * 1000000);
    int rc = 0; double rms = 0, ems = 0;
    int64_t apts_us = -1; int a_eof = ai < 0; uint8_t *seqmask = NULL; int seq_w = 0, seq_h = 0;
    for (int64_t k = 0; k < nframes; k++) {
        if (o->cancel && *o->cancel) { st->cancelled = 1; rc = BBSI_ECANCEL; break; }
        if (o->cancel_after_frames > 0 && k >= o->cancel_after_frames) { st->cancelled = 1; rc = BBSI_ECANCEL; break; }   /* test hook */
        int64_t t = av_rescale(k, (int64_t)fr.den * 1000000, fr.num);
        if (bbsi_video_frame_at(v, t, px, W * 4, NULL, e)) { rc = BBSI_EIO; break; }
        const uint8_t *mk = o->mask; int mkw = o->mask_w, mkh = o->mask_h;
        if (o->mask_dir) {
            char mp[1300]; snprintf(mp, sizeof mp, "%s/f%06lld.pgm", o->mask_dir, (long long)k);
            FILE *mf = bb_fopen(mp, "rb"); int w2, h2, mx;
            if (mf) { if (fscanf(mf, "P5 %d %d %d", &w2, &h2, &mx) == 3 && w2 > 0 && h2 > 0 && w2 <= 4096 && h2 <= 4096) { fgetc(mf);
                    if (!seqmask || seq_w != w2 || seq_h != h2) { free(seqmask); seqmask = (uint8_t *)malloc((size_t)w2 * h2); seq_w = w2; seq_h = h2; }
                    if (fread(seqmask, 1, (size_t)w2 * h2, mf) != (size_t)w2 * h2) memset(seqmask, 0, (size_t)w2 * h2); }
                fclose(mf); }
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
        while (!a_eof && (apts_us < 0 || apts_us <= t + 500000)) {
            if (av_read_frame(afc, ap) < 0) { a_eof = 1; break; }
            if (ap->stream_index != ai) { av_packet_unref(ap); continue; }
            apts_us = to_us(ap->pts, afc->streams[ai]->time_base);
            if (apts_us != AV_NOPTS_VALUE && apts_us > dur) { av_packet_unref(ap); continue; }
            av_packet_rescale_ts(ap, afc->streams[ai]->time_base, oas->time_base); ap->stream_index = oas->index; ap->pos = -1;
            av_interleaved_write_frame(oc, ap);
        }
        st->frames++;
        if (o->progress) o->progress(o->user, t / 1e6, dur / 1e6);
    }
    if (!rc) { avcodec_send_frame(enc, NULL); write_packets(enc, oc, ovs, pk); av_write_trailer(oc); }
    avio_closep(&oc->pb);
    st->seconds = st->frames * (double)fr.den / fr.num; st->render_ms = rms; st->encode_ms = ems; st->decode_ms = v->decode_us / 1000.0;
    free(seqmask); av_packet_free(&pk); av_packet_free(&ap); av_frame_free(&yf); sws_freeContext(sws); free(px); free(ov.rgba);
    avcodec_free_context(&enc); avformat_free_context(oc); bbsi_video_close(v); if (afc) avformat_close_input(&afc);
    if (rc) { remove(tmp); if (rc == BBSI_ECANCEL) bbsi_seterr(e, BBSI_ECANCEL, "export cancelled after %d frames; partial file removed", st->frames); return rc; }
    remove(out);
    if (bb_rename(tmp, out)) { bbsi_seterr(e, BBSI_EIO, "rename failed"); return BBSI_EIO; }
    if (ai == -2) bbsi_seterr(e, 0, "audio not AAC: dropped (re-encode not implemented in this spike)");
    return 0;
}
