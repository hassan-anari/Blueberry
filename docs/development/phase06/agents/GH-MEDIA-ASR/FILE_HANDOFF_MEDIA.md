# File-level handoff to the Media owner (PH06-GH02 Stage 1)

The Media→ASR integration branch does not edit `phase06/media`. The accepted Media sources (PR #39 head `56f7a924`,
tested `63c67513`) were incorporated into `phase06/media-asr-integration` unchanged; the CR-002 plan 4.1 engine delta is
applied there in exactly these files, for the Media owner to adopt (or replace) on the Media branch:

| File | Change |
|---|---|
| `engines/media/src/bbm_internal.h` | `BBM_MODULE_ID` "module.media" (1.5.0 pm: engine manifest module_id = package id = descriptor id); `BBM_VERSION` 1.1.0; `#include "bbf/bbf_interop.h"` (1.5.0 header); `bbm_cancel()` declaration |
| `engines/media/src/bbm_reader.c` | reader field `cancelled`; `irq.extra = &r->cancelled` (FFmpeg interrupt); `epoch_cancelled()` also reads the flag; `bbm_cancel()` (atomic store only) |
| `engines/media/src/bbm_module.c` | table size `BBF_MEDIA_V1_1_SIZE`, member `t_cancel` (not counted in `calls`: callable while the owner thread is inside a call) |
| `engines/media/packaging/engine_manifest.json` | module_id module.media, version 1.1.0, `table_min_size` 72, feature `reader_cancel`, `optional_packages` [] (runtime is a load-time exact dependency) |
| `engines/media/harness/bbm_host.h` | include `bbf/bbf_interop.h` |

Packaging: `integrations/media_asr/packaging/reissue_media.py` reuses `engines/media/packaging/make_packages.py`
`build_package()` unmodified. `diff 63c67513 <this branch> -- engines/media` shows the whole delta.
| `engines/media/harness/bbm_tests.c` | descriptor id/version expectation module.media 1.1.0 |

Packaging: the 1.5.0 package manager reads the signed engine manifest as payload `engine.manifest.json` (pre-1.5 packages carried `engine_manifest.json`).
| `engines/media/src/bbm_reader.c` (finding F-GH02-1) | `open()` interrupted by `cancel_all()`/`cancel()` returned `BBF_E_FORMAT` (seen in run 48575872079 C05: reader B opened while the process-wide stop landed); now `BBF_CANCELLED` |
