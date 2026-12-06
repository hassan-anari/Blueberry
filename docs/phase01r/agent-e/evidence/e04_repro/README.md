# E04 crash reproduction (Phase 01R-E remediation pass 3)

`repro_e04.c` replays the exact E04 call sequence of `bbf_e2e.c` @ 83b5894 against the core library with a builtin
module (no engine needed): submit job -> `bbf_registry_unload(id, 50)` -> second submit -> `bbf_job_wait`.

Linux arm64, GCC 14.2, core @ 83b5894 (unmodified), 3 runs, identical:

```
require -> 0x...
unload(50) during job -> OK (0); job ran=0 done=1 result=CANCELLED
second submit -> (nil)
Segmentation fault   (exit 139)
```

Same core after the remediation (job API NULL-safe):

```
unload(50) during job -> OK (0); job ran=0 done=1 result=CANCELLED
second submit -> (nil)
not reached            (exit 0: bbf_job_wait(NULL) returns 0 instead of dereferencing NULL)
```

Confirmed failure path (matches the Windows log of run 47659556266 line for line: "unload refused ... (OK)",
"transcription in 0.00 s", CER 1.000, then exit 139):
1. `bbf_registry_unload` is cancel-and-unload, not a busy probe. The first ASR job was still QUEUED, so its cancel flag
   was set before it started; the worker completed it as BBF_CANCELLED without calling the job function (0.00 s, no JSON).
2. Jobs drained immediately, so the unload SUCCEEDED (status OK): `destroy()` ran, `bbf_asr.dll` was unmapped.
3. `bbf_registry_submit` for the MP4 job returned NULL (module not loaded).
4. `bbf_job_wait(NULL, ...)` dereferenced NULL -> access violation -> exit 139.
The ASR capability pointer and instance were also stale after step 2 (later `asr->unload_model(ai)` would have used them).
