/* G-MEDIA private: helpers shared by probe and reader that need FFmpeg types. */
#ifndef BBM_FFINT_H
#define BBM_FFINT_H
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
const char *bbm_sample_format_name(int avfmt);
const char *bbm_layout_name(const AVChannelLayout *l);
void bbm_color_names(int prim, int trc, int mat, int range, const char **p, const char **t, const char **m, const char **r);
int bbm_stream_rotation(const AVStream *st);
int bbm_video_usable(const AVStream *st);
int bbm_audio_usable(const AVStream *st);
int bbm_vfr_decide(int64_t *pts, int n, AVRational tb);
#endif
