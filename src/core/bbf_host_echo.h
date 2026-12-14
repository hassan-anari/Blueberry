/* PH03-CR002-I01 (A-CORE): operation-specific request identity and result echo checks used by bbf_host_engine_call
 * (CONTRACT_DELTA §12.8, ACCEPTANCE_MATRIX VAL-03). Private to bbf_core; tests/interop/test_interop_validate.c runs
 * them over every op-* fixture pair and their mutations. Both run after schema validation of the same documents. */
#ifndef BBF_HOST_ECHO_H
#define BBF_HOST_ECHO_H
#include <stddef.h>
#include "../net/bbf_json.h"

/* request side, before the engine: BBF_OK, BBF_E_VERIFY (transcript digest), BBF_E_ARG (inconsistent identity) */
int bbf_host_req_identity(const char *cap, const char *op, const bj_val *input, char *msg, size_t mcap);
/* result side for a BBF_OK result: 1 consistent, 0 echo mismatch (msg names the member) */
int bbf_host_res_echo(const char *cap, const char *op, const bj_val *input, const bj_val *output, char *msg, size_t mcap);

#endif
