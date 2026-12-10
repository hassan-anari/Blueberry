/* PH05-M-ADOPT01 packaging helper: prints the module's describe() manifest (blueberry.engine_manifest.v1) exactly as the
 * engine returns it, so the signed engine.manifest.json packaged beside bb_director.dll is byte-identical to describe().
 * usage: dir_describe OUT.json */
#include "dir_engine.h"
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
    const bbf_module_desc *d = dir_engine_desc(); bbf_module_inst *m = NULL; const bbf_engine_v1 *e; char err[200], *j = NULL; FILE *f;
    if (argc != 2) { fprintf(stderr, "usage: dir_describe OUT.json\n"); return 2; }
    if (d->create(NULL, "", &m, err, sizeof err) != BBF_OK || !(e = (const bbf_engine_v1 *)d->query(m, BBF_CAP_DIRECTOR_V1)) || e->describe(m, &j) != BBF_OK) return 1;
    if (!(f = fopen(argv[1], "wb")) || fwrite(j, 1, strlen(j), f) != strlen(j) || fclose(f)) return 1;
    e->free_mem(j); d->destroy(m);
    return 0;
}
