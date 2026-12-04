# Whisper models (not bundled)

Models are downloaded separately (size, and so the app never ships weights it does not need).
Weights: OpenAI Whisper, MIT license, ggml conversions from huggingface.co/ggerganov/whisper.cpp
at revision 5359861c739e955e79d9a303bcbc70fb988958b1. Every file is SHA-256 verified.

| File | Size | SHA-256 | Use |
|---|---:|---|---|
| ggml-base-q8_0.bin | 82 MB | c577b9a86e7e048a0b7eada054f4dd79a56bbfa911fbdacf900ac5b567cbb7d9 | smoke test only (Persian quality is poor) |
| ggml-small-q8_0.bin | 264 MB | 49c8fb02b65e6049d5fa6c04f81f53b867b5ec9540406812c643f177317f779f | low-end candidate |
| ggml-large-v3-turbo-q5_0.bin | 574 MB | 394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2 | quality candidate |

Install: right-click models\download_models.ps1 -> "Run with PowerShell" (downloads into models\,
verifies the hash, deletes any file that does not match). Or download manually from
https://huggingface.co/ggerganov/whisper.cpp/tree/5359861c739e955e79d9a303bcbc70fb988958b1
and place the .bin in the models folder. bb_lab picks the first present of:
large-v3-turbo-q5_0, small-q8_0, small, base-q8_0, base.

Command line:  bbasr.exe transcribe models\ggml-small-q8_0.bin input16k.wav words.tsv --threads 4
(make the WAV with: bbmedia.exe extract-audio your_video.mp4 input16k.wav)
