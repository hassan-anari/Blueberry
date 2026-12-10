# File-level handoff to the Media owner (PH06-GH02, corrected in PH06-GH-R03)

The Media→ASR integration branch does not edit `phase06/media`. The accepted Media sources (PR #39 head `56f7a924`,
tested `63c67513`) were incorporated into `phase06/media-asr-integration` unchanged; the CR-002 plan 4.1 engine delta is
applied there in exactly these files, for the Media owner to adopt (or replace) on the Media branch. Current version:
**module.media 1.1.1** (1.1.0 was the Stage 1 checkpoint identity, superseded when F-GH02-1 changed the module bytes;
the version 1.1.0 is retired and never reused).

The whole delta: `git diff 63c67513 3ed2ee57 -- engines/media` (6 files, +38/−19). PH06-GH-R03 adds no engine change.

| File | Change |
|---|---|
| `engines/media/src/bbm_internal.h` | `BBM_MODULE_ID` "module.media" (1.5.0 pm: engine manifest module_id = package id = descriptor id); `BBM_VERSION` 1.1.1; `#include "bbf/bbf_interop.h"` (1.5.0 header); `bbm_cancel()` declaration |
| `engines/media/src/bbm_reader.c` | reader field `cancelled`; `irq.extra = &r->cancelled` (FFmpeg interrupt); `epoch_cancelled()` also reads the flag; `bbm_cancel()` (atomic store only) |
| `engines/media/src/bbm_reader.c` (finding F-GH02-1) | `open()` interrupted by `cancel_all()`/`cancel()` returned `BBF_E_FORMAT` (run 48575872079 C05); now `BBF_CANCELLED`. Windows regression: adoption case C06 (PH06-GH-R03) |
| `engines/media/src/bbm_module.c` | table size `BBF_MEDIA_V1_1_SIZE`, member `t_cancel` (not counted in `calls`: callable while the owner thread is inside a call) |
| `engines/media/packaging/engine_manifest.json` | module_id module.media, version 1.1.1, `table_min_size` 72, feature `reader_cancel`, `optional_packages` [] (runtime is a load-time exact dependency) |
| `engines/media/harness/bbm_host.h` | include `bbf/bbf_interop.h` |
| `engines/media/harness/bbm_tests.c` | descriptor id/version expectation module.media 1.1.1 |

Packaging:
* The 1.5.0 package manager reads the signed engine manifest as payload `engine.manifest.json` (pre-1.5 packages carried
  `engine_manifest.json`).
* `integrations/media_asr/packaging/reissue_media.py` reuses `engines/media/packaging/make_packages.py` `build_package()`
  unmodified. `bb_media.dll` is linked with `-Wl,--no-insert-timestamp` and is byte-reproducible.
* Issued identity (PH06-GH-R03, C-1): module.media 1.1.1 = manifest `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18`,
  archive `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4`, `bb_media.dll`
  `70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3`, issued by run 48585386164 @ `3ed2ee57`. Its manifest
  and NOTICE name that issuing revision and run; `reissue_media.py` refuses any other DLL or manifest bytes under 1.1.1.
  A changed `bb_media.dll` needs a new module.media version.
