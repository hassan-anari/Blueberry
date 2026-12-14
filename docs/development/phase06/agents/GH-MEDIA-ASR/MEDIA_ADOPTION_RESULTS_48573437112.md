# PH06-GH02 Media adoption (product host) - 28/28 PASS

| Case | Status | Title | Details |
|---|---|---|---|
| A00 | PASS | new immutable identities install through the 1.5.0 package manager; accepted pre-1.5 identities are refused | imports [('runtime.ffmpeg-min@8.1.4-bb.4', 'BBF_OK'), ('module.media@1.1.0', 'BBF_OK')]; 8.1.4-bb.3 -> BBF_E_CONFLICT (runtime.ffmpeg-min@8.1.4-bb.3 is below the installed floor 8.1.4-bb.4: unauthorised downgrade refused); 1.0.2 -> BBF_E_CONFLICT |
| A01 | PASS | signed binding: media@1 table_min_size 72 with feature reader_cancel | {"id": "media@1", "table_abi": 1, "table_min_size": 72, "operations": [], "features": ["probe", "decode_video", "decode_audio", "resample", "hw_decode", "reader_cancel"]} |
| A02 | PASS | load path: nothing mapped before; host leases runtime.ffmpeg-min 8.1.4-bb.4 and maps all six libraries from the verified store before bb_media.dll (also from the store); table is media@1 minor 1 | before {'avutil_mapped': 0, 'media_mapped': 0}, mapping {"runtime_version": "8.1.4-bb.4", "runtime_libraries": {"avutil-60.dll": "D:\\a\\Blueberry\\Blueberry\\adopt\\pkgroot\\packages\\store\\runtime.ffmpeg-min\\8.1.4-bb.4\\payload\\bin\\avutil-60.dll", "swresample-6.dll": "D:\\a\\Blueberry\\Blueberry\\adopt\\pkgroot\\packages\\store\\runtime.ffmpeg-min\\8.1.4-bb.4\\payload\\bin\\swresample-6.dll" |
| M01 | PASS | WAV through host-loaded media@1 + adapter: PCM identical to the file | delivered 1741440/1741440, mismatches 0, idle True |
| M02 | PASS | media pull sizes 160 / 997 / 4800 / 480000: identical PCM | 160: 10885 calls ok=True; 997: 1851 calls ok=True; 4800: 436 calls ok=True; 480000: 81 calls ok=True |
| M03 | PASS | nonzero media start (+12.345 s): start_us 12345000, PCM identical (timestamp identity) | start_us 12345000, mismatches 0 |
| M04 | PASS | sp_aac.mp4: decoded and resampled to 16 kHz mono, start_us from the first buffer (600000) | start_us 578000, delivered 1741824 (~1741440) |
| M05 | PASS | sp_opus.webm: decoded and resampled to 16 kHz mono, start_us from the first buffer (0) | start_us 0, delivered 1741440 (~1741440) |
| M06 | PASS | sp_gap3.mkv: PCM == expected continuous timeline (gaps exact silence at true media time, overlap removed) | delivered 1008000 (ref 1008000), gaps 0, silence 0, mismatches 0 |
| M07 | PASS | sp_gap15.mkv: PCM == expected continuous timeline (gaps exact silence at true media time, overlap removed) | delivered 1200000 (ref 1200000), gaps 1, silence 240000, mismatches 0 |
| M07b | PASS | sp_gap300.mkv: PCM == expected continuous timeline (gaps exact silence at true media time, overlap removed) | delivered 5760000 (ref 5760000), gaps 1, silence 4800000, mismatches 0 |
| M08 | PASS | sp_ovl.mkv: PCM == expected continuous timeline (gaps exact silence at true media time, overlap removed) | delivered 960000 (ref 960000), gaps 0, silence 0, mismatches 0 |
| M09 | PASS | seek to media subrange [20500000, 55250000) us of sp_ref.wav: exact samples, start_us, hint, range end | start_us 20500000, delivered 556000 (expect 556000) |
| M10 | PASS | seek to media subrange [15000000, 40000000) us of sp_off.mkv: exact samples, start_us, hint, range end | start_us 15000000, delivered 400000 (expect 400000) |
| M11 | PASS | 16 kHz index ramps (offset 3.5 s, 5 s gap, 12 s gap, 0.2 s overlap) x pulls 0/7/4800: every sample == oracle | 15 runs exact |
| M12 | PASS | Media QA DA4/DB1 overlap fixtures (unmodified QA generator) x 4 pulls: exact outside +-4 ms of overlap points, ovgap 12 s gap silence | 20 runs exact |
| M13 | PASS | no audio stream: bb_mpcm_open -> BBF_E_UNAVAILABLE, nothing leaked | rc_adapter -24 |
| M14 | PASS | truncated / unopenable / corrupt sources: partial data or BBF_E_FORMAT, no crash, accounts drain |  |
| M16 | PASS | injected media@1 BBF_E_IO after 5 pulls: delivered samples kept, error propagated, nothing leaked | engine -2, delivered 20800 |
| C01 | PASS | job flag cancel after 10 s of PCM: BBF_CANCELLED, host job result CANCELLED, accounts drain | engine 1 job 1 frames 160000 |
| C02 | PASS | per-reader cancel (host-gated media@1.cancel) during 30 s pulls: BBF_OK from the gate, job CANCELLED within 250 ms, reader stays cancelled (sticky) | gate 0, engine 1, cancel->end 3.169 ms, after 1 |
| C03 | PASS | control: flag-only cancel with the same pulls also ends CANCELLED (bounded by one pull), per-reader cancel not used | engine 1, cancel->end 10.233 ms (per-reader C02: 3.169 ms) |
| C04 | PASS | concurrent readers: A cancelled per reader, B unaffected (PCM byte-identical, BBF_OK) | A 1 (gate 0), B 0 delivered 1741440 mismatches 0 |
| C05 | PASS | process-wide stop (host unload request: job cancel + cancel_all) cancels every reader; never used for one job | A 1 B 1 (B open 0 adapter 1 engine -1000) |
| L01 | PASS | 5 x (require -> job -> unload): identical PCM, new load generation each time, module unmapped, runtime process-pinned, memory flat | loads [1, 2, 3, 4, 5], ws MiB [11.1, 11.4, 11.4, 11.6, 11.7], after host free {'avutil_mapped': 1, 'media_mapped': 0} |
| L02 | PASS | unload requested while a job runs: job cancelled, accounts drain, destroy + unmap (no crash, no leak) | unload 0, engine 1, after {'state': 'INSTALLED', 'version': '1.1.0', 'loads': 1, 'unloads': 1, 'jobs_active': 0, 'quarantined': 0, 'message': ''} |
| L03 | PASS | runtime removal while the loaded module holds its load-time lease: refused (BBF_E_BUSY or dependency) | {'rc': 'BBF_E_BUSY', 'message': 'runtime.ffmpeg-min is in use (runtime or asset lease held by a loaded module): unload it first; nothing changed'} |
| L04 | PASS | tampered runtime library in the verified store: load-time lease refused (BBF_E_VERIFY, version marked broken), module FAILED and not mapped, capability then unavailable | {'flip': 0, 'load': 'BBF_E_VERIFY', 'load_message': 'module.media: runtime.ffmpeg-min@8.1.4-bb.4: bin/swscale-9.dll does not match the signed inventory (version marked broken)', 'require': 'BBF_E_UNAVAILABLE', 'message': 'no installed provider for media@1', 'media': {'state': 'FAILED', 'version': '1.1.0', 'loads': 0, 'unloads': 0, 'jobs_active': 0, 'quarantined': 0, 'message': 'runtime.ffmpeg-min@ |
