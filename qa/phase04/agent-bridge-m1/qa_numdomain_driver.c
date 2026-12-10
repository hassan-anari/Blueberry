/* PH04-AB-M1-QA02 (owner: E-QA): desktop side of the Agent number domain (QA-M1-F04 correction).
 * stdin: one JSON document per line; stdout: "<rc> <sha256-or-->" from bb_ag_jcs_sha256_agent (0 ok, -2 unsafe, -1 bad). */
#include <stdio.h>
#include <string.h>
#include "bb_agent.h"
int main(void) {
    static char line[1 << 20];
    while (fgets(line, sizeof line, stdin)) {
        char out[BB_AG_SHA];
        size_t n = strlen(line);
        int rc;
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        memset(out, 0, sizeof out);
        rc = bb_ag_jcs_sha256_agent(line, n, out);
        printf("%d %s\n", rc, rc == 0 ? out : "-");
    }
    return 0;
}
