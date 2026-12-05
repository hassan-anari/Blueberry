#!/usr/bin/env python3
"""Generates packs/catalog.json (Phase 01R-A spike catalog). Every file is pinned by URL revision + SHA-256 + size.
Weights are downloaded from their upstream on demand (or imported from a local copy); none are bundled."""
import json, os

T = "70dc7786290e6481693242ab9f296b6e446576e1"
GH = f"https://raw.githubusercontent.com/dkaraush/tinyasr/{T}/models"
HF = "https://huggingface.co/Reza2kn"
RZ, PZ = "a13172bd81cbed1319b92034f4703731334a6340", "c117db9bdefffcb4b522917e57a5f9338ce80e78"
WH = "5359861c739e955e79d9a303bcbc70fb988958b1"
OS_ALL = ["windows-x64", "linux-x64", "linux-arm64"]


def f(name, url, sha, size, **kw):
    return dict(name=name, url=url, sha256=sha, bytes=size, **kw)


def pkg(**kw):
    files = kw["files"]
    kw.setdefault("download_bytes", sum(x["bytes"] for x in files))
    kw.setdefault("kind", "asr-model")
    kw.setdefault("language", ["fa"])
    kw.setdefault("engine_abi", 1)
    kw.setdefault("compat", {"os": OS_ALL, "min_core_api": 1})
    return kw


caps_tz = {"full_file": True, "streaming": True, "segment_ts": True, "word_ts": "native", "confidence": False, "punctuation": True, "numbers": "digits (written form)"}
caps_ctc = {"full_file": True, "streaming": True, "segment_ts": True, "word_ts": "ctc_aggregated", "confidence": False, "punctuation": True, "numbers": "spoken form (ITN in display layer)"}
vad_gz = f("silero_vad.onnx.gz", f"{GH}/silero_vad.onnx.gz", "4f4fd094f7d05a852d037c5c190c91fd2c0b87047f4f788da63ad7322e7fbc13", 1936861)
tok = lambda repo, rev: f("tokens.txt", f"{HF}/{repo}/resolve/{rev}/tokens.txt", "8e192963f6e666dfa5721e5cbd4710bc1ef592460a45f08cefc94b2db16a6954", 12236)
P = []
P.append(pkg(package_id="asr.fa.tinyasr-en-fa", version="2026.12.05-70dc778", engine="tinyasr", model_format="TZF (int4/int8)", precision="int4",
             license="GPL-3.0-or-later (engine and weights)", redistribution="GPL-3.0-or-later; downloaded from upstream, not bundled",
             source={"repo": "https://github.com/dkaraush/tinyasr", "revision": T, "training_data": "YODAS v3 (CC BY 3.0) primarily, per upstream README"},
             files=[f("en-fa.tzf.gz", f"{GH}/en-fa.tzf.gz", "026ec5da9f9eede7619f2c18e1fe2766a389dd6368f998572d2edc7cb9e36411", 30111631), vad_gz],
             installed_bytes=32048492, runtime_dependencies=["engine:tinyasr abi 1"], capabilities=caps_tz,
             engine_config={"model": "tinyasr en-fa (60M Zipformer2 RNN-T, int4)", "asr": "en-fa.tzf.gz", "vad": "silero_vad.onnx.gz", "language": "fa"}))
for v, rev, sha in (("1.5", "1ffa079afe0f093ce9074f1a5cebf8b7101d9813", "e04254685527e8d8a708d0cfd2e0dc18d1a589a002e9beb898057c6904dfd78a"),
                    ("1.6", "ba40e475ebb59484ef5ffbfdd7cb030848525e34", "df181fd7664592c013d0b8346f41331be16c50ddc7ddea8c38bbc3abe9965fc1")):
    repo = f"Shenava-Rizeh-v{v}"
    P.append(pkg(package_id=f"asr.fa.shenava-rizeh-v{v}-tzf", version=f"{v}-{rev[:7]}", engine="tinyasr", model_format="TZF3 (int4/int8)", precision="int4",
                 license="GPL-3.0-or-later", redistribution="GPL-3.0-or-later; downloaded from upstream, not bundled",
                 source={"repo": f"{HF}/{repo}", "revision": rev, "base": "fine-tune of tinyasr en-fa, 50/50 weight average",
                         "training_data": "~149 h teacher-labelled Persian (Telegram audiobooks, Tarjoman, NasleMana) per model card" + ("; + Ganjoor recitations" if v == "1.6" else "")},
                 files=[f(f"shenava-rizeh-v{v}.tzf", f"{HF}/{repo}/resolve/{rev}/shenava-rizeh-v{v}.tzf", sha, 34619127),
                        f("silero_vad.onnx", f"{HF}/{repo}/resolve/{rev}/silero_vad.onnx", "f6f4407b41e05e277e7f5cfd9b9ae957b1dfe763c6076a934734c0b448e09b31", 2204103)],
                 installed_bytes=36823230, runtime_dependencies=["engine:tinyasr abi 1"], capabilities=caps_tz,
                 engine_config={"model": f"Shenava Rizeh v{v} (tinyasr fine-tune, no LM)", "asr": f"shenava-rizeh-v{v}.tzf", "vad": "silero_vad.onnx", "language": "fa"}))
for pid, repo, rev, fn, sha, size, prec, extra in (
        ("asr.fa.shenava-rizeh-v1.0-tract-int4", "Shenava-Rizeh-v1.0-tract-streaming", RZ, "model.int4.onnx", "2cbebb39be531e04f0f31b15f7053365ac9941080c7f7ad5c98d6e0aa7638770", 40031087, "int4 (MatMulNBits Q4_0, weight-only)", {}),
        ("asr.fa.shenava-rizeh-v1.0-tract-int8", "Shenava-Rizeh-v1.0-tract-streaming", RZ, "model.int8.onnx", "a28e1de1d53db6ef182d2d8c18e69b20500db40a5a3760dc51e1db6cb9484377", 48980059, "int8 (MatMulInteger)", {}),
        ("asr.fa.shenava-rizeh-v1.0-tract-fp32", "Shenava-Rizeh-v1.0-tract-streaming", RZ, "model.onnx", "b85e38bb247e0e6e2aa1ff75d53d634e625f92d463ba0ff3791814d5babbbe09", 116760182, "fp32 (reference for quantisation parity)", {}),
        ("asr.fa.shenava-rizeh-pizeh-v1.0-tract-int4", "Shenava-Rizeh-Pizeh-v1.0-tract-streaming", PZ, "model.int4.onnx", "ec25ee0bab9a61f865b441a95b368c7a078677d11bd3e1b8321f3af2dab7b260", 14481231, "int4 (MatMulNBits Q4_0, weight-only)", {"layers": 12, "d_model": 144})):
    P.append(pkg(package_id=pid, version=f"1.0-{rev[:7]}", engine="tract-ctc", model_format="ONNX (NeMo FastConformer cache-aware streaming CTC, [70,1] context)", precision=prec,
                 license="Apache-2.0 per model card at this revision (card listed CC-BY-NC-4.0 before 2026-08-03; parent training-data rights unverified)",
                 redistribution="NOT redistributed by Blueberry: downloaded from upstream on demand (commercial distribution permission is an open gate)",
                 source={"repo": f"{HF}/{repo}", "revision": rev, "parent": "Reza2kn/Shenava-Rizeh-v1.0 (32M)" if "pizeh" not in pid else "Reza2kn/Shenava-Rizeh-Pizeh-v1.0 (6.9M)",
                         "training_data": "parent card lists visualears-persian-asr-16k, visualears-golden-6669, fleurs-fa-benchmark (overlap risk with FLEURS)"},
                 files=[f(fn, f"{HF}/{repo}/resolve/{rev}/{fn}", sha, size), tok(repo, rev)], installed_bytes=size + 12236,
                 runtime_dependencies=["engine:tract-ctc abi 1"], capabilities=caps_ctc,
                 engine_config=dict({"model": f"{repo} {fn}", "onnx": fn, "tokens": "tokens.txt"}, **extra)))
P.append(pkg(package_id="engine.vosk-runtime-win64", kind="engine-runtime", language=[], version="0.3.45", engine="vosk", model_format="native library (libvosk.dll + MinGW runtime DLLs)", precision="n/a",
             license="Apache-2.0 (Vosk, Kaldi); GCC runtime library exception (libstdc++/libgcc/winpthread)", redistribution="allowed; downloaded on demand",
             source={"repo": "https://github.com/alphacep/vosk-api", "revision": "v0.3.45 release asset"},
             files=[f("vosk-win64-0.3.45.zip", "https://github.com/alphacep/vosk-api/releases/download/v0.3.45/vosk-win64-0.3.45.zip", "f1dcc9cca460630f81ea8f71794f69c80bed6556d2a4e6237b5785e1d2dff34b", 14882445, extract="zip")],
             installed_bytes=70283103, compat={"os": ["windows-x64"], "min_core_api": 1}, runtime_dependencies=[], capabilities={}, engine_config={}))
P.append(pkg(package_id="engine.vosk-runtime-linux-aarch64", kind="engine-runtime", language=[], version="0.3.45", engine="vosk", model_format="native library (libvosk.so)", precision="n/a",
             license="Apache-2.0", redistribution="allowed; downloaded on demand (development hosts only)",
             source={"repo": "https://github.com/alphacep/vosk-api", "revision": "v0.3.45 release asset"},
             files=[f("vosk-linux-aarch64-0.3.45.zip", "https://github.com/alphacep/vosk-api/releases/download/v0.3.45/vosk-linux-aarch64-0.3.45.zip", "45e95d37755deb07568e79497d7feba8c03aee5a9e071df29961aa023fd94541", 2367582, extract="zip")],
             installed_bytes=0, compat={"os": ["linux-arm64"], "min_core_api": 1}, runtime_dependencies=[], capabilities={}, engine_config={}))
P.append(pkg(package_id="asr.fa.vosk-small-fa-0.42", version="0.42", engine="vosk", model_format="Kaldi nnet3 + HCLr/Gr FST (small, dynamic graph)", precision="float (Kaldi)",
             license="Apache-2.0 (alphacephei model list)", redistribution="allowed; downloaded on demand",
             source={"repo": "https://alphacephei.com/vosk/models", "revision": "vosk-model-small-fa-0.42.zip (Last-Modified 2024-10-26), pinned by SHA-256"},
             files=[f("vosk-model-small-fa-0.42.zip", "https://alphacephei.com/vosk/models/vosk-model-small-fa-0.42.zip", "977cb5faa538f3a835ccfd35f5f6d8284b5c450b89c700b9bd4736b66536ad46", 53431220, extract="zip")],
             installed_bytes=101461593, runtime_dependencies=["engine:vosk abi 1", "package:engine.vosk-runtime-win64 (Windows)"],
             capabilities={"full_file": True, "streaming": True, "segment_ts": True, "word_ts": "native", "confidence": True, "punctuation": False, "numbers": "spoken form"},
             engine_config={"model": "vosk-model-small-fa-0.42", "model_subdir": "vosk-model-small-fa-0.42",
                            "runtime_package_windows": "engine.vosk-runtime-win64", "runtime_subdir_windows": "vosk-win64-0.3.45",
                            "runtime_package_linux": "engine.vosk-runtime-linux-aarch64", "runtime_subdir_linux": "vosk-linux-aarch64-0.3.45"}))
P.append(pkg(package_id="asr.fa.whisper-large-v3-turbo-q5_0", version="v3-turbo-q5_0-5359861", engine="whisper.cpp", model_format="ggml", precision="q5_0",
             license="MIT (OpenAI Whisper weights, ggml conversion)", redistribution="allowed; downloaded on demand",
             source={"repo": "https://huggingface.co/ggerganov/whisper.cpp", "revision": WH},
             files=[f("ggml-large-v3-turbo-q5_0.bin", f"https://huggingface.co/ggerganov/whisper.cpp/resolve/{WH}/ggml-large-v3-turbo-q5_0.bin", "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2", 574041195)],
             installed_bytes=574041195, runtime_dependencies=["engine:whisper.cpp abi 1"],
             capabilities={"full_file": True, "streaming": False, "segment_ts": True, "word_ts": "token", "confidence": True, "punctuation": True, "numbers": "digits"},
             engine_config={"model": "whisper large-v3-turbo q5_0", "ggml": "ggml-large-v3-turbo-q5_0.bin"}))
P.append(pkg(package_id="media.ffmpeg-lgpl-win64", kind="media-runtime", language=[], version="n8.1.4-btbn-2026-12-03", engine="none", model_format="FFmpeg executable + shared libraries (LGPL build)", precision="n/a",
             license="LGPL-2.1-or-later / LGPL-3.0 build; patent questions per Phase 01A ADR-A05", redistribution="third-party build, downloaded on demand",
             source={"repo": "https://github.com/BtbN/FFmpeg-Builds", "revision": "autobuild-2026-12-03-12-48"},
             files=[f("ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip", "https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-12-03-12-48/ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip",
                      "9b5b520180e6b356a4b8d56ec350fb48d6bb648caaedc5a156dfdbba8a0b5f1f", 81589122, extract="zip", strip_dir="ffmpeg-n8.1.4-win64-lgpl-shared-8.1")],
             installed_bytes=0, compat={"os": ["windows-x64"], "min_core_api": 1}, runtime_dependencies=[], capabilities={"video_audio_extraction": True}, engine_config={}))
here = os.path.dirname(os.path.abspath(__file__))
json.dump({"catalog_version": 1, "generated_by": "packs/make_catalog.py",
           "note": "Phase 01R-A spike catalog. Weights are downloaded from upstream at pinned revisions and SHA-256 verified; none are bundled.",
           "packages": P}, open(os.path.join(here, "catalog.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(len(P), "packages")
