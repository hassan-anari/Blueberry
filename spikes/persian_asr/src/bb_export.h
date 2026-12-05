#ifndef BB_EXPORT_H
#define BB_EXPORT_H
#include "bb_asr.h"
int bb_export_txt(const bb_asr_result *r, const char *path);
int bb_export_srt(const bb_asr_result *r, const char *path, int max_chars, double max_s);
/* extra_json: optional metrics object (WER/CER/timing) to embed; may be NULL */
int bb_export_json(const bb_asr_result *r, const char *path, const char *extra_json);
char *bb_result_json(const bb_asr_result *r, const char *extra_json); /* malloc'd */
const char *bb_word_ts_name(bb_word_ts_kind k);
#endif
