# PH06-GH02 ASR adoption + Media->PCM->ASR (product host) - 17/17 PASS

| Case | Status | Title | Details |
|---|---|---|---|
| T00 | PASS | module.asr 1.1.0 and the unchanged model packages install through the 1.5.0 package manager (optional packages, local import only); accepted pre-1.5 module.asr 1.0.1 refused | {'runtime.ffmpeg-min@8.1.4-bb.4': 'BBF_OK', 'module.media@1.1.1': 'BBF_OK', 'module.asr@1.1.0': 'BBF_OK', 'bb.asr.fa.shenava-rizeh-v1.5@1.5.0': 'BBF_OK', 'bb.asr.fa.tinyasr-en-fa@2026.12.5': 'BBF_OK', 'bb.asr.fa.shenava-rizeh-v1.6@1.6.0': 'BBF_OK'}; 1.0.1 -> BBF_E_CONFLICT (module.asr@1.0.1 is below the installed floor 1.1.0: unauthorised downgrade refused) |
| T01 | PASS | signed asr binding: asr@1 operations transcribe + list_models, feature pinned_model, consumes asr-model | {"package_id": "module.asr", "version": "1.1.0", "module_id": "module.asr", "module_abi": 1, "core_api_min": 1, "core_api_max": 1, "provides": [{"id": "asr@1", "table_abi": 1, "table_min_size": 40, "operations": ["transcribe", "list_models"], "features": ["word_timing_native", "cancel", "progress",  |
| T02 | PASS | list_models through the host asset services: exactly the three installed packs at their active versions | rc 0 models {'bb.asr.fa.shenava-rizeh-v1.5': '1.5.0', 'bb.asr.fa.shenava-rizeh-v1.6': '1.6.0', 'bb.asr.fa.tinyasr-en-fa': '2026.12.5'} |
| T03 | PASS | ASR-alone references through the host (clean WAVs, exact model pins): all transcribed; model lease held while loaded and released at unload | ref_sp:0/146w, ref_sp_off:0/146w, ref_gap3:0/73w, ref_gap15:0/73w, ref_gap300:0/73w, ref_ovl:0/73w, ref_slice:0/54w, ref_slice_off:0/33w, ref_sp_v16:0/146w, ref_sp_enfa:0/145w |
| T03b | PASS | pinned model identity: wrong manifest SHA-256 -> VERIFY/NOT_FOUND, missing version -> NOT_FOUND, unknown package -> UNAVAILABLE/NOT_FOUND (never substituted); unpinned uses the active version with identical output | 4 controls |
| T04 | PASS | WAV through host media@1 -> adapter -> host asr@1 (pinned v1.5): PCM identical, transcript identical to the reference | rc 0 words 146 identical=True idle=True  |
| T05 | PASS | +12.345 s media start: start_us 12345000, every word time = reference + 12 345 000 us | start_us 12345000 words 146 |
| T06 | PASS | gaps 3/15/300 s and overlap: transcript identical to the reference over the expected continuous timeline | 4 runs identical |
| T07 | PASS | seeked subranges: media-time words identical to the slice references, inside the range | 2 runs identical |
| T08 | PASS | lossy AAC (audio +0.6 s) / Opus: WER vs clean-PCM transcript <= 0.15 (codec effect), timing offset preserved within 40 ms | sp_aac.mp4: WER 0.007 shift 618000.0 us/146w; sp_opus.webm: WER 0.096 shift 0.0 us/132w |
| T09 | PASS | installed package selection: pinned v1.6 and tinyasr-en-fa each give the transcript of their own reference | 2 models identical |
| T10 | PASS | cancellation during transcription: job flag (adapter + progress->cancel) and per-reader media@1 cancel -> BBF_CANCELLED, no transcript, both modules drain and unload, model lease released | flag 1; per-reader gate 0 rc 1 cancel->end 16.287 ms |
| T11 | PASS | errors: no audio -> UNAVAILABLE; truncated/unopenable/corrupt -> partial/FORMAT, no crash; injected media BBF_E_IO propagated by asr@1 (validated error result) | 5 controls |
| T12 | PASS | two concurrent transcription jobs on one host: A cancelled per reader, B's transcript identical to the reference | A 1, B 0 identical=True |
| T13 | PASS | 3 x (require media+asr -> transcribe -> unload both): identical transcripts, model lease held while loaded and 0 after, both DLLs unmapped, runtime process-pinned | leases [1, 1, 1]->[0, 0, 0], asr ['BBF_OK', 'BBF_OK', 'BBF_OK'], quarantined [0, 0, 0] |
| T13b | PASS | no quarantine: every asr@1 result of this run passed the host's schema/echo validation | quarantine counters 0 across all runs |
| P01 | PASS | 20 min: product-host Media->ASR transcript identical to ASR alone over the same PCM; overhead <= 1.10x (GH01: 1.003x) | 1200 s audio, RTF alone 0.01736, via Media 0.01676, overhead 0.9659x, peak WS 126 MiB |
