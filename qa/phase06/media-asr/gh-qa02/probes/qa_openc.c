/* PH06-GH-QA02 targeted probe F-GH02-1: cancel_all() landing while media@1.open() is blocked inside
 * avformat_open_input/find_stream_info (FIFO-fed source) must return BBF_CANCELLED, not BBF_E_FORMAT/IO.
 * Controls: same FIFO fully fed with no cancel -> BBF_OK; cancel_all() BEFORE open -> open works (epoch snapshot). */
#include "bbm_host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>
static const char *g_src; static const char *g_fifo; static int g_head, g_hold_ms, g_drip;
static void writer(void *a) {
    (void)a; FILE *f = fopen(g_src, "rb"); int fd = open(g_fifo, O_WRONLY); char b[65536]; size_t n, tot = 0;
    n = fread(b, 1, (size_t)g_head, f); write(fd, b, n); tot += n;
    bbm_sleep_ms(g_hold_ms);
    while ((n = fread(b, 1, g_drip ? 256 : sizeof b, f)) > 0) { if (write(fd, b, n) < 0) break; tot += n; if (g_drip) bbm_sleep_ms(2); }
    close(fd); fclose(f);
}
typedef struct { bbm_host *h; int rc; char err[512]; double ms; } op;
static void opener(void *a) {
    op *o = (op *)a; bbf_media_reader *r = NULL; double t0 = bbm_now_ms();
    o->rc = o->h->media->open(o->h->inst, g_fifo, 0, &r, o->err, sizeof o->err);
    o->ms = bbm_now_ms() - t0;
    if (r) o->h->media->close(r);
}
static int run(bbm_host *h, int cancel, int head, const char *label) {
    op o; memset(&o, 0, sizeof o); o.h = h; g_head = head; g_hold_ms = cancel ? 600 : 0; g_drip = cancel;
    unlink(g_fifo); mkfifo(g_fifo, 0600);
    bbm_thread *w = bbm_thread_start(writer, NULL), *t = bbm_thread_start(opener, &o);
    if (cancel) { bbm_sleep_ms(250); h->desc->cancel_all(h->inst); }
    bbm_thread_join(t); bbm_thread_join(w);
    printf("{\"case\":\"%s\",\"cancel_during_open\":%d,\"head_bytes\":%d,\"rc\":%d,\"ms\":%.1f,\"err\":\"%s\",\"active_work\":%d}\n",
           label, cancel, head, o.rc, o.ms, o.err, h->desc->active_work(h->inst));
    return o.rc;
}
int main(int argc, char **argv) {
    bbm_host h; char err[512]; int fails = 0, rc;
    signal(SIGPIPE, SIG_IGN); setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 4) return 2;
    g_src = argv[2]; g_fifo = argv[3];
    memset(&h, 0, sizeof h);
    if (bbm_host_load(&h, argv[1], NULL, err, sizeof err) != BBF_OK) { printf("load failed: %s\n", err); return 2; }
    printf("{\"module\":\"%s %s\"}\n", h.desc->id, h.desc->version);
    rc = run(&h, 0, 64, "control_no_cancel");            fails += rc != BBF_OK;
    rc = run(&h, 1, 64, "cancel_in_open_head64");        fails += rc != BBF_CANCELLED;
    rc = run(&h, 1, 4096, "cancel_in_open_head4096");    fails += rc != BBF_CANCELLED;
    h.desc->cancel_all(h.inst);
    rc = run(&h, 0, 64, "after_cancel_all_open_works");  fails += rc != BBF_OK;
    rc = bbm_host_unload(&h, NULL);                      fails += rc != BBF_OK;
    printf("{\"unload\":%d,\"verdict\":\"%s\"}\n", rc, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
