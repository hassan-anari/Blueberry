/* Conservative per-operation memory estimates for the shared admission (BB-CORE-RA01). Owner: A-CORE. Internal.
 *
 * Every figure is taken from accepted, recorded evidence already in this repository - none is a new benchmark - and is
 * rounded UP. Where a source writes "MB" the figure is read as MiB (the larger unit), which can only over-estimate.
 * No GPU memory figure exists in the evidence, so none is claimed: uses_gpu is a flag. See
 * docs/development/product/bb-core-ra01/ADMISSION_MODEL.md section 4 for the full derivation and what is NOT covered.
 * Changing a figure needs new accepted evidence; Semantic's own figures (RA-3) belong to PH06-SEM-ACT01. */
#ifndef BBF_ADMISSION_ESTIMATES_H
#define BBF_ADMISSION_ESTIMATES_H

/* Media -> PCM -> ASR transcription on the product host (one job: Media decode + ASR engine + its pinned model).
 * Largest recorded figure: H-ASR TEST_EVIDENCE.md, "60-min Q170 peak private 267.9 MB (sampled, in-suite process)".
 * (For comparison: GH-MEDIA-ASR run 48585386164 peak WS 126 MiB for 1 200 s via Media, the 128 MiB "concurrent ASR"
 * allowance of J-MODEL03_CRITERIA.md; Media decode alone peaks at 53.5 MiB, G-MEDIA TEST_EVIDENCE.md.) */
#define BBF_ADM_EST_ASR_TRANSCRIBE_MIB 268

/* Director Studio scene session (heavy engine, GPU backend when selected), open until close.
 * Largest recorded figure: M-DIRECTOR GPU_ADOPTION_M_GPU01.md section 4.2, run 48591720667, "per-session peak flat
 * (264-285 MB)". (Gate figures on the installed package: private bytes peak 99.4 MB, TEST_EVIDENCE.md.) */
#define BBF_ADM_EST_DIRECTOR_SESSION_MIB 288

/* retained-session keys (module, key) used by the wired paths */
#define BBF_ADM_KEY_ASR_MODEL "asr.model"            /* module.asr: the pinned model the instance keeps until unload */
#define BBF_ADM_KEY_DIRECTOR_SESSION "director.session"   /* bb.director: the open scene session until close/unload */
#endif
