/* Host-side JSON Schema validation of engine requests and results (native contract 1.5.0, PH03-CR-002 I01).
 * Owner: A-CORE. Internal (not public ABI).
 * Validates against the contracts/v1 schemas embedded at build time (cmake/BBEmbedSchemas.cmake: common.v1.json and
 * schemas/native/ *.json, byte-identical copies). Implements the keyword set those schemas use (draft 2020-12 subset):
 * type, enum, const, properties, required, additionalProperties, items, minItems, maxItems, uniqueItems, minLength,
 * maxLength (code points), pattern (unanchored search, Python `re` semantics for the constructs used: classes, ranges,
 * groups, alternation, {m,n} ? * +, \uXXXX, ^, $ - where `$` also matches before a final "\n", exactly like the
 * reference model's jsonschema/re), minimum, maximum, exclusiveMinimum, exclusiveMaximum, minProperties,
 * maxProperties, allOf, anyOf, oneOf, not, if/then/else, $ref (relative file + JSON pointer). Annotations and unknown
 * keywords are ignored, as by the reference model. Parity with tools/contracts (jsonschema 4.23.0) is checked over every
 * native fixture by tests/interop/test_interop_validate.c. */
#ifndef BBF_JSCHEMA_H
#define BBF_JSCHEMA_H
#include "bbf/bbf_core.h"
#include "../net/bbf_json.h"

/* ref: "native/engine.v1.json#/$defs/EngineRequest". BBF_OK = valid; BBF_E_ARG = invalid (msg: first failure with its
 * instance path); BBF_E_NOT_FOUND = unknown schema/ref; BBF_E_INTERNAL = out of memory / recursion limit. Thread: any. */
int bbf_jschema_validate(const char *ref, const bj_val *instance, char *msg, size_t cap);
/* the same for a JSON text (BBF_E_FORMAT when it does not parse) */
int bbf_jschema_validate_text(const char *ref, const char *json, size_t len, char *msg, size_t cap);
/* Python-re-compatible search of pattern in UTF-8 s (1 match, 0 no match, <0 unsupported pattern) */
int bbf_jschema_regex_search(const char *pattern, const char *s, size_t n);
#endif
