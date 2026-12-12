/* Incremental text/event-stream byte parser (internal). Owner: A-CORE. PH03-CR-001.
 * Same rules as tools/contracts/refmodel.py SseParser (WHATWG event-stream with Blueberry's stricter bounds):
 *   - bytes in any chunking (a 1-byte split of every UTF-8 sequence and of CRLF gives the same frames);
 *   - line terminators LF, CRLF and CR (a CR at the end of a chunk waits for the next byte);
 *   - a UTF-8 BOM is stripped from the first line only; each line is validated as UTF-8 (invalid -> stream error);
 *   - a line longer than line_max, or an event whose data exceeds event_max -> stream error "oversized";
 *   - ':' comment lines are heartbeats; "data" lines join with '\n'; "event" sets the type (default "message");
 *     "id" sets the last event id (kept across events; ignored when it contains NUL); "retry" is ignored;
 *   - a blank line dispatches the event when it has data; at end of stream an unterminated line/event is discarded.
 * Memory: two buffers bounded by line_max and event_max, allocated once. */
#ifndef BBF_SSE_H
#define BBF_SSE_H
#include "bbf/bbf_core.h"

enum { BBF_SSE_OK = 0, BBF_SSE_ERR_OVERSIZED = 1, BBF_SSE_ERR_UTF8 = 2, BBF_SSE_STOPPED = 3 };

/* returns 0 to continue, non-zero to stop the parser (BBF_SSE_STOPPED) */
typedef int (*bbf_sse_frame_fn)(void *user, const char *id, const char *event, const char *data, size_t len);

typedef struct bbf_sse_parser {
    size_t line_max, event_max;
    char *line; size_t line_len;
    char *data; size_t data_len; int has_data;
    char event[64]; int event_bad;
    char id[32]; int has_id, id_bad;
    int pending_cr, first, error;
    unsigned comments;
    bbf_sse_frame_fn fn;
    void *user;
} bbf_sse_parser;

int bbf_sse_init(bbf_sse_parser *p, size_t line_max, size_t event_max, bbf_sse_frame_fn fn, void *user);
void bbf_sse_free(bbf_sse_parser *p);
/* BBF_SSE_OK or the sticky error */
int bbf_sse_feed(bbf_sse_parser *p, const char *buf, size_t n);
/* end of stream: a trailing CR completes its line; anything unterminated is discarded */
int bbf_sse_end(bbf_sse_parser *p);
#endif
