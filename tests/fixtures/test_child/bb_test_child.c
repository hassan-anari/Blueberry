/* Test child for activation/launcher tests (A-CORE). Never staged. Appends one line describing how it was started to
 * the file after --log, then exits with the code after --exit (default 0). No dependencies. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    const char *log = NULL, *ver = "-";
    int i, code = 0, trial = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--log") && i + 1 < argc) log = argv[++i];
        else if (!strcmp(argv[i], "--exit") && i + 1 < argc) code = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bb-version") && i + 1 < argc) ver = argv[++i];
        else if (!strcmp(argv[i], "--bb-trial")) trial = 1;
    }
    if (log) {
        FILE *f = fopen(log, "a");
        if (f) { fprintf(f, "version=%s trial=%d\n", ver, trial); fclose(f); }
    }
    return code;
}
