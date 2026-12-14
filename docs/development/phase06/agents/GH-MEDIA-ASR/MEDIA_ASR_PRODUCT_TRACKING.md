# Media/ASR product tracking (finite): PH06-GH-INT01 handoff

This is a closed-ended list. Adding an item requires a recorded owner decision. Nothing here is implemented by PH06-GH-INT01, and the Job Center is not implemented in this task.

Every item pins packages by `(package_id, version, manifest_sha256)` from `integrations/media_asr/tests/pins.json` → `issued`.

**Acceptance for every UI item covers all four configurations: EN/LTR Light, EN/LTR Dark, FA/RTL Light, FA/RTL Dark.** It needs screenshots or recorded evidence for each, plus keyboard and screen-reader checks.

| ID | Item | Done when | Status |
|---|---|---|---|
| MA-01 | Media asset import and verified package availability | Import uses `media@1` through the package manager; runtime.ffmpeg-min 8.1.4-bb.4 and module.media 1.1.1 are verified by pinned manifest before use; a missing or unverified package is shown, never silently substituted | OPEN |
| MA-02 | Transcription job creation | A job is created from an imported asset with an exact model pin (MA-04) and an explicit language/model; Media→PCM→ASR uses module.asr 1.1.0; invalid input is refused before the job starts | OPEN |
| MA-03 | Job Center progress, cancellation and recovery | Progress is per job; cancel during open, decode and transcribe is honoured (C06 / `BBF_CANCELLED`); after a restart, interrupted jobs are shown as interrupted, with an explicit retry; no orphaned leases (T14) | OPEN |
| MA-04 | Exact model selection and pinning | The user picks an installed model by name and version; the job records `(package_id, version, manifest_sha256)`; an unavailable pin gives `NOT_FOUND`, never a substitute (T03b); model removal while leased gives BUSY (T14); the download size is shown before any optional install | OPEN |
| MA-05 | Absolute transcript timing and provenance | Word and segment times are absolute to the source media; the transcript stores provenance (asset digest, media, runtime, ASR and model pins, job id, time); the provenance is visible in the UI | OPEN |
| MA-06 | Transcript handoff to Subtitle Studio | The transcript opens in Subtitle Studio (#91 SS-01/SS-02) with word timing and provenance kept; re-transcription does not overwrite user overrides (SS-03) | OPEN |
| MA-07 | BUSY, NOT_FOUND, VERIFY and cancellation presentation | Each state has distinct, localized EN and reviewed FA text, an icon and an action; no state is shown as a generic error | OPEN |
| MA-08 | EN/FA × Light/Dark acceptance | MA-01..MA-07 are evidenced in all four configurations, and RTL layout, bidi in file names and transcripts, and number formatting are verified | OPEN |

Out of scope: production signing and activation (#80 R-1, N-12), model redistribution (G11), physical-hardware performance, and public release.
