/* PH04-AB-M1-QA01 (owner: E-QA): reads one JSON document per line from stdin and prints, per line,
 *   OK <sha256-of-JCS> <hex-of-JCS-bytes>   or   ERR
 * using the desktop's own canonicaliser (src/ui/agent/bb_agent_jcs.c, bb_ag_jcs / bb_ag_jcs_sha256) at the exact
 * reviewed source. With argument "--request" each line is a whole LocalActionRequest and the driver prints
 *   PARSE <bbf code> <digest the desktop recomputed or ->
 * through bb_br_request_parse (the path the controller uses). Used by qa_digest_parity.py (F-M1-02). */
#include "bb_agent.h"
#include "bb_bridge.h"
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char line[1 << 20];
int main(int argc, char **argv) {
    int req = argc > 1 && !strcmp(argv[1], "--request");
    while (fgets(line, sizeof line, stdin)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (req) {
            bb_br_request r;
            bbf_error e;
            int rc;
            memset(&r, 0, sizeof r);
            memset(&e, 0, sizeof e);
            rc = bb_br_request_parse(line, n, &r, &e);
            printf("PARSE %d %s\n", rc, rc == BBF_OK ? r.digest : "-");
            if (rc == BBF_OK) bb_br_request_free(&r);
        } else {
            size_t ol = 0;
            char sha[BB_AG_SHA];
            char *c = bb_ag_jcs(line, n, &ol);
            if (!c || bb_ag_jcs_sha256(line, n, sha) != 0) { printf("ERR\n"); free(c); continue; }
            printf("OK %s ", sha);
            for (size_t i = 0; i < ol; i++) printf("%02x", (unsigned char)c[i]);
            printf("\n");
            free(c);
        }
        fflush(stdout);
    }
    return 0;
}
