/* A-CORE private RFC 8785 (JCS) digest and canonical equality over the strict reader's values (src/net/bbf_json.h).
 * Used by bbf_host_engine_call for operation-specific identity echoes (CONTRACT_DELTA §12.8): subtitle@1 compose
 * transcript_sha256 = SHA-256(JCS(transcript)), and canonical equality of echoed objects (StyleRef, PackagePin).
 * Same number rules as the storage canonicaliser (src/storage/bb_stg_json.c) and tools/contracts/contractlib.py:
 * integer literals keep their exact decimal digits ("-0" -> "0"), any other number is an IEEE double written with
 * ECMAScript Number::toString; object members sorted by UTF-16 code units. Core cannot link bb_storage (layering),
 * so the algorithm is repeated here; tests/interop/test_interop_validate.c checks both against the Python reference. */
#ifndef BBF_JCS_H
#define BBF_JCS_H
#include "../net/bbf_json.h"

/* lowercase hex SHA-256 of JCS(v). BBF_OK, BBF_E_ARG (NULL), BBF_E_FORMAT (non-finite number), BBF_E_NOMEM */
int bbf_jcs_sha256(const bj_val *v, char out[65]);
/* owned canonical text (bbf_free); NULL on error */
char *bbf_jcs_text(const bj_val *v);
/* 1 when both are present and have identical canonical forms */
int bbf_jcs_equal(const bj_val *a, const bj_val *b);

#endif
