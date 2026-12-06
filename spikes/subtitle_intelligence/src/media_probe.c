/* Verification helpers for exported media (Phase 01R-D validation; runs on the delivered FFmpeg build, no ffprobe needed).
 *  bbsi_media_probe_json : streams, codecs, durations, frame counts, first/last video pts
 *  bbsi_media_avsync     : on the synthetic flash/beep fixture, measures video flash time vs. audio beep onset per event */
#include "bbsi.h"
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static double ts_s(int64_t t, AVRational tb) { return t == AV_NOPTS_VALUE ? -1 : t * av_q2d(tb); }

int bbsi_media_probe_json(const char *path, char *out, size_t cap) {
    AVFormatContext *fc = NULL;
    if (avformat_open_input(&fc, path, NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0) { snprintf(out, cap, "{\"error\":\"cannot open\"}"); if (fc) avformat_close_input(&fc); return BBSI_EIO; }
    long long vfr = 0, afr = 0; int64_t vfirst = AV_NOPTS_VALUE, vlast = AV_NOPTS_VALUE, alast = AV_NOPTS_VALUE, afirst = AV_NOPTS_VALUE, alast_dur = 0;
    int vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0), ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    AVPacket *p = av_packet_alloc();
    while (av_read_frame(fc, p) >= 0) {
        if (p->stream_index == vi) { vfr++; if (vfirst == AV_NOPTS_VALUE || p->pts < vfirst) vfirst = p->pts; if (vlast == AV_NOPTS_VALUE || p->pts > vlast) vlast = p->pts; }
        else if (p->stream_index == ai) { afr++; if (afirst == AV_NOPTS_VALUE) afirst = p->pts; alast = p->pts; alast_dur = p->duration; }
        av_packet_unref(p);
    }
    av_packet_free(&p);
    AVRational vtb = vi >= 0 ? fc->streams[vi]->time_base : (AVRational){1, 1}, atb = ai >= 0 ? fc->streams[ai]->time_base : (AVRational){1, 1};
    snprintf(out, cap, "{\"duration_s\":%.3f,\"video\":%s%s%s,\"video_packets\":%lld,\"video_first_s\":%.4f,\"video_last_s\":%.4f,"
             "\"audio\":%s%s%s,\"audio_packets\":%lld,\"audio_first_s\":%.4f,\"audio_end_s\":%.4f,\"audio_rate\":%d,\"audio_channels\":%d}",
             fc->duration > 0 ? fc->duration / 1e6 : -1,
             vi >= 0 ? "\"" : "", vi >= 0 ? avcodec_get_name(fc->streams[vi]->codecpar->codec_id) : "null", vi >= 0 ? "\"" : "", vfr, ts_s(vfirst, vtb), ts_s(vlast, vtb),
             ai >= 0 ? "\"" : "", ai >= 0 ? avcodec_get_name(fc->streams[ai]->codecpar->codec_id) : "null", ai >= 0 ? "\"" : "", afr, ts_s(afirst, atb),
             alast == AV_NOPTS_VALUE ? -1 : ts_s(alast + alast_dur, atb),
             ai >= 0 ? fc->streams[ai]->codecpar->sample_rate : 0, ai >= 0 ? fc->streams[ai]->codecpar->ch_layout.nb_channels : 0);
    avformat_close_input(&fc);
    return 0;
}

/* events: video frames whose mean luma (centre region) jumps above 128; audio onsets where |x| first exceeds 0.2 after >=0.3 s of quiet */
int bbsi_media_avsync(const char *path, char *out, size_t cap) {
    AVFormatContext *fc = NULL; AVCodecContext *vd = NULL, *ad = NULL; double vt[64], at[64]; int nv = 0, na = 0;
    if (avformat_open_input(&fc, path, NULL, NULL) < 0 || avformat_find_stream_info(fc, NULL) < 0) { snprintf(out, cap, "{\"error\":\"cannot open\"}"); return BBSI_EIO; }
    const AVCodec *vc = NULL, *ac = NULL;
    int vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, &vc, 0), ai = av_find_best_stream(fc, AVMEDIA_TYPE_AUDIO, -1, -1, &ac, 0);
    if (vi < 0 || ai < 0 || !vc || !ac) { snprintf(out, cap, "{\"error\":\"need decodable audio and video\"}"); avformat_close_input(&fc); return BBSI_ECAP; }
    vd = avcodec_alloc_context3(vc); avcodec_parameters_to_context(vd, fc->streams[vi]->codecpar); vd->pkt_timebase = fc->streams[vi]->time_base; avcodec_open2(vd, vc, NULL);
    ad = avcodec_alloc_context3(ac); avcodec_parameters_to_context(ad, fc->streams[ai]->codecpar); ad->pkt_timebase = fc->streams[ai]->time_base; avcodec_open2(ad, ac, NULL);
    AVPacket *p = av_packet_alloc(); AVFrame *f = av_frame_alloc(); int vprev = 0; double quiet_since = 0, last_loud = -10; int eof = 0;
    while (!eof) {
        if (av_read_frame(fc, p) < 0) { eof = 1; avcodec_send_packet(vd, NULL); avcodec_send_packet(ad, NULL); }
        else if (p->stream_index == vi) avcodec_send_packet(vd, p);
        else if (p->stream_index == ai) avcodec_send_packet(ad, p);
        av_packet_unref(p);
        while (avcodec_receive_frame(vd, f) == 0) {
            double t = ts_s(f->best_effort_timestamp, fc->streams[vi]->time_base); long long s = 0; int n = 0;
            for (int y = f->height / 4; y < f->height * 3 / 4; y += 4) for (int x = f->width / 4; x < f->width * 3 / 4; x += 4) { s += f->data[0][(size_t)y * f->linesize[0] + x]; n++; }
            int on = n && s / n > 128; if (on && !vprev && nv < 64) vt[nv++] = t; vprev = on; av_frame_unref(f);
        }
        while (avcodec_receive_frame(ad, f) == 0) {
            double t0 = ts_s(f->best_effort_timestamp, fc->streams[ai]->time_base); int sr = f->sample_rate;
            for (int i = 0; i < f->nb_samples; i++) {
                double x = 0;
                if (f->format == AV_SAMPLE_FMT_FLTP || f->format == AV_SAMPLE_FMT_FLT) x = ((float *)f->data[0])[f->format == AV_SAMPLE_FMT_FLT ? i * f->ch_layout.nb_channels : i];
                else if (f->format == AV_SAMPLE_FMT_S16P || f->format == AV_SAMPLE_FMT_S16) x = ((int16_t *)f->data[0])[f->format == AV_SAMPLE_FMT_S16 ? i * f->ch_layout.nb_channels : i] / 32768.0;
                else if (f->format == AV_SAMPLE_FMT_S32P || f->format == AV_SAMPLE_FMT_S32) x = ((int32_t *)f->data[0])[f->format == AV_SAMPLE_FMT_S32 ? i * f->ch_layout.nb_channels : i] / 2147483648.0;
                double t = t0 + (double)i / sr;
                if (fabs(x) > 0.2) { if (t - last_loud > 0.3 && na < 64) at[na++] = t; last_loud = t; }
            }
            (void)quiet_since; av_frame_unref(f);
        }
    }
    size_t o = (size_t)snprintf(out, cap, "{\"video_events\":%d,\"audio_events\":%d,\"offsets_ms\":[", nv, na); double mx = 0;
    int n = nv < na ? nv : na;
    for (int i = 0; i < n && o < cap; i++) { double d = (at[i] - vt[i]) * 1000; if (fabs(d) > mx) mx = fabs(d); o += (size_t)snprintf(out + o, cap - o, "%s%.1f", i ? "," : "", d); }
    if (o < cap) snprintf(out + o, cap - o, "],\"max_abs_offset_ms\":%.1f}", mx);
    av_frame_free(&f); av_packet_free(&p); avcodec_free_context(&vd); avcodec_free_context(&ad); avformat_close_input(&fc);
    return n > 0 ? 0 : BBSI_EMISSING;
}
