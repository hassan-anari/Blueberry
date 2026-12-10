/* PH03-W02-I01: stub configuration (BB_FETCH_DEPS=OFF, no SQLite) of the PROPOSED include/bbf/bbf_storage_revision.h:
 * every function answers exactly BBF_E_NOT_IMPLEMENTED, owned results are NULL, out-parameters cleared, never success. */
#include "bbf/bbf_storage_revision.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    bbf_error e;
    bbf_scope sc;
    bbf_rev_ref a, out;
    char st[16], op[37];
    memset(&sc, 0, sizeof sc);
    BBF_STRUCT_INIT_HEADER(a, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
    a.rev = 1;
    out.rev = 9;
    st[0] = 'x'; op[0] = 'x';
    CHECK(bbf_entity_revision_state(NULL, &sc, "brief", "x", &a, st, &e) == BBF_E_NOT_IMPLEMENTED && st[0] == 0);
    CHECK(bbf_entity_revision_get_json(NULL, &sc, "brief", "x", &a, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_entity_history_ex_json(NULL, &sc, "brief", "x", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_entity_head_check(NULL, &sc, "brief", "x", &a, &out, &e) == BBF_E_NOT_IMPLEMENTED && out.rev == 0);
    out.rev = 9;
    CHECK(bbf_entity_restore(NULL, &sc, "brief", "x", &a, &a, "actor", &out, op, &e) == BBF_E_NOT_IMPLEMENTED && out.rev == 0 && op[0] == 0);
    out.rev = 9; op[0] = 'x';
    CHECK(bbf_entity_undo(NULL, &sc, "brief", "x", &a, NULL, "actor", &out, op, &e) == BBF_E_NOT_IMPLEMENTED && out.rev == 0 && op[0] == 0);
    return CHECK_DONE("test_storage_revision_stub");
}
