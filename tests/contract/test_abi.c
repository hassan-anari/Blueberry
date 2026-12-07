/* Contract test: module ABI layout (binary compatibility with PR #9), struct-size/version negotiation, incompatible
 * rejection, capability table checks, real compile/link seam to the injectable test module. Owner: A-CORE (TB-003). */
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include <string.h>

const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
const bbf_module_desc *bb_test_module_variant(const char *name);

typedef struct v1_table { uint32_t abi, size; void (*a)(void); } v1_table;
typedef struct v1_1_table { uint32_t abi, size; void (*a)(void); void (*b_added_in_1_1)(void); } v1_1_table;

int main(void) {
    bbf_error e;
    const bbf_module_desc *d;
    bbf_module_inst *inst = NULL;
    /* ---- layout: field order and sizes identical to PR #9 bbf_module.h (pointer-size independent checks) */
    CHECK(offsetof(bbf_module_desc, abi) == 0 && offsetof(bbf_module_desc, size) == 4);
    CHECK(offsetof(bbf_module_desc, id) == 8);
    CHECK(offsetof(bbf_module_desc, version) == 8 + sizeof(void *));
    CHECK(offsetof(bbf_module_desc, core_api_min) == 8 + 2 * sizeof(void *));
    CHECK(offsetof(bbf_module_desc, provides) == 16 + 2 * sizeof(void *));
    CHECK(offsetof(bbf_module_desc, create) == 16 + 4 * sizeof(void *));
    CHECK(sizeof(bbf_module_desc) == 16 + 10 * sizeof(void *));
    CHECK(BBF_MODULE_DESC_MIN_SIZE == sizeof(bbf_module_desc));
    CHECK(offsetof(bbf_host_api, core_api) == 8);
    CHECK(offsetof(bbf_mod_resources, bytes_reserved) == 16);
    CHECK(BBF_MODULE_ABI == 1 && strcmp(BBF_MODULE_ENTRY_SYMBOL, "bbf_module_entry") == 0);

    /* ---- append-only struct field presence */
    {
        v1_1_table t11;
        v1_table *as_v1;
        BBF_STRUCT_INIT_HEADER(t11, v1_1_table, 1);
        CHECK(BBF_STRUCT_HAS(&t11, v1_1_table, b_added_in_1_1));
        t11.size = (uint32_t)sizeof(v1_table);                       /* producer compiled against 1.0 */
        CHECK(!BBF_STRUCT_HAS(&t11, v1_1_table, b_added_in_1_1));
        CHECK(BBF_STRUCT_HAS(&t11, v1_1_table, a));
        as_v1 = (v1_table *)(void *)&t11;
        CHECK(bbf_cap_table_check(as_v1, 1, sizeof(v1_table), &e) == BBF_OK);
        CHECK(bbf_cap_table_check(as_v1, 2, sizeof(v1_table), &e) == BBF_E_INCOMPATIBLE);
        CHECK(bbf_cap_table_check(as_v1, 1, sizeof(v1_1_table), &e) == BBF_E_INCOMPATIBLE);
        CHECK(bbf_cap_table_check(NULL, 1, sizeof(v1_table), &e) == BBF_E_UNAVAILABLE);
    }

    /* ---- negotiation against the test module (real link seam) */
    d = bbf_module_entry(BBF_MODULE_ABI);
    CHECK(d != NULL);
    CHECK_EQ_INT(bbf_module_negotiate(d, BBF_MODULE_ABI, BBF_CORE_API_VERSION, &e), BBF_OK);
    CHECK(e.code == BBF_OK);
    CHECK(bbf_module_entry(2) == NULL);                               /* module refuses an unknown host ABI */
    CHECK_EQ_INT(bbf_module_negotiate(bbf_module_entry(2), 2, BBF_CORE_API_VERSION, &e), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("abi2"), BBF_MODULE_ABI, 1, &e), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("core-future"), BBF_MODULE_ABI, 1, &e), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("core-future"), BBF_MODULE_ABI, 2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("core-inverted"), BBF_MODULE_ABI, 1, &e), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("truncated"), BBF_MODULE_ABI, 1, &e), BBF_E_INCOMPATIBLE);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("no-destroy"), BBF_MODULE_ABI, 1, &e), BBF_E_FORMAT);
    CHECK_EQ_INT(bbf_module_negotiate(bb_test_module_variant("bad-version"), BBF_MODULE_ABI, 1, &e), BBF_E_FORMAT);
    CHECK(strcmp(e.domain, "host") == 0 && e.message[0] != 0);

    /* ---- capability lookup through the negotiated descriptor (no host yet: direct, as A1's host will do) */
    CHECK(bbf_cap_list_contains(d->provides, "echo@1"));
    CHECK(!bbf_cap_list_contains(d->provides, "echo@2"));
    CHECK(!bbf_cap_list_contains(d->provides, "echo"));
    CHECK(bbf_cap_list_contains("media@1, asr@1 ,echo@1", "asr@1"));
    CHECK(!bbf_cap_list_contains("", "echo@1") && !bbf_cap_list_contains(NULL, "echo@1"));
    CHECK_EQ_INT(d->create(NULL, "", &inst, NULL, 0), BBF_OK);
    {
        typedef struct { uint32_t abi, size; char *(*echo)(bbf_module_inst *, const char *); void (*free_mem)(void *); } echo_v1;
        const echo_v1 *t = (const echo_v1 *)d->query(inst, "echo@1");
        CHECK(d->query(inst, "echo@2") == NULL);
        CHECK(bbf_cap_table_check(t, 1, sizeof(echo_v1), &e) == BBF_OK);
        if (t) {
            char *s = t->echo(inst, "سلام");                      /* UTF-8 crosses the boundary unchanged */
            CHECK(s && strcmp(s, "echo:سلام") == 0);
            t->free_mem(s);                                         /* provider-owned free */
        }
    }
    CHECK_EQ_INT(d->active_work(inst), 0);
    d->destroy(inst);

    /* ---- state vocabularies */
    CHECK(strcmp(bbf_cap_state_name(BBF_CAP_NOT_IMPLEMENTED), "NOT_IMPLEMENTED") == 0);
    CHECK(strcmp(bbf_cap_state_name(BBF_CAP_BLOCKED), "BLOCKED") == 0);
    CHECK(strcmp(bbf_cap_state_name(99), "UNKNOWN") == 0);
    CHECK(strcmp(bbf_mod_state_name(BBF_MOD_NOT_IMPLEMENTED), "NOT_IMPLEMENTED") == 0);
    CHECK(strcmp(bbf_mod_state_name(BBF_MOD_FAILED), "FAILED") == 0);

    /* ---- platform identity */
    CHECK(bbf_platform_init(&e) == BBF_OK && bbf_thread_is_main());
    CHECK(strcmp(bbf_platform_tag(), "unknown") != 0);
    CHECK(bbf_unix_ms() > 1700000000000LL);
    {
        double a = bbf_now(), b = bbf_now();
        CHECK(b >= a);
    }
    return CHECK_DONE("test_abi");
}
