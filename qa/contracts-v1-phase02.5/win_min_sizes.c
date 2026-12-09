/* QA (E) delta: Windows x64 target, cross-compile only (not executed). Pins the manifest table_min_size values
 * (64/40/32) as compile-time asserts on the mingw-w64 x86_64 target, which the candidate checks only on Linux at run time. */
#include <stddef.h>
#include "bbf/bbf_contract.h"
#include "bbf/bbf_core.h"
#include "../../contracts/v1/native/bbf_interop_v1.h"
#define CT(n, c) typedef char qa_ct_##n[(c) ? 1 : -1]
CT(ptr64, sizeof(void *) == 8);
CT(media_min_64, BBF_MEDIA_V1_MIN_SIZE == 64);
CT(asr_min_40, BBF_ASR_V1_MIN_SIZE == 40);
CT(engine_min_32, BBF_ENGINE_V1_MIN_SIZE == 32);
CT(pcm_src, sizeof(bbf_pcm_source_v1) == 40);
int main(void) { return 0; }
