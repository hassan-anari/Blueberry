# I-SUBTITLE — Subtitle Engine (`bb.subtitle`, capability `subtitle@1`)

Owner: I-SUBTITLE (PH06-I01). Paths: `engines/subtitle/`, this directory. Engineering build; not activated in the
product, not a release.

## 1. Artifacts
| Artifact | What | Shipped |
|---|---|---|
| `bb_subtitle.dll` | the module; exports only `bbf_module_entry` (module ABI 1); imports only Windows system DLLs; text stack static | `bb.subtitle` native package |
| `bb_subtitle_compositor` | static library, shared compositor (`COMPOSITOR_INTERFACE.md`) | linked into the module (and a future `render@1`) |
| `bbsub_harness.exe` | engineering host + regression suite + timing/visual harness + bench | never in a package |
| `font.base` 1.0.0, `bb.tpl.core` 1.0.0 | data packages (fonts, declarative templates) | separate data packages (F11) |

Build: `engines/subtitle/CMakeLists.txt` (standalone, not part of the root build: the lightweight core never links the
text stack). Text stack: `deps/build_textdeps.sh` + `deps/deps.lock` (PR #4/#8 pins). CI: `.github/workflows/phase06-subtitle.yml`.

## 2. ABI and lifecycle (I1)
- `bbf_module_entry` → descriptor (`id bb.subtitle`, `version 1.0.0`, `provides subtitle@1`), host ABI negotiation
  (foreign host ABI refused, `BBF_E_INCOMPATIBLE`), one instance per process (second `create` refused, `BBF_E_STATE`).
- Capability table `bbf_engine_v1` (size-gated, `size >= BBF_ENGINE_V1_MIN_SIZE`), operations exactly
  `BBF_SUBTITLE_OPS`: `compose`, `render_preview`, `import_srt`, `export_srt`, `export_ass`, `export_vtt`.
- `describe()` returns the EngineManifest (`engines/subtitle/engine_manifest.json` is byte-for-byte that manifest;
  CI checks equality and schema validity).
- `run(request, local_paths, progress)`: `blueberry.engine_request.v1` → `blueberry.engine_result.v1`. Request and
  input are strictly validated (unknown/duplicate keys, types, ranges); errors map to `bbf_status` truthfully
  (`BBF_E_FORMAT` malformed JSON/UTF-8, `BBF_E_ARG` schema/semantic, `BBF_E_UNSUPPORTED` capability/size,
  `BBF_E_NOT_FOUND` font/template, `BBF_E_VERIFY` transcript hash, `BBF_E_FORBIDDEN` output-path policy, `BBF_E_IO`,
  `BBF_CANCELLED`, `BBF_E_TIMEOUT`).
- Cancellation: host `progress->cancel` flag, polled between cues/words and inside rendering; `deadline_ms` checked
  at the same points. A cancelled/expired write leaves nothing under the final name.
- Memory: results are producer-owned (`free_mem`), foreign/double frees ignored, `active_work` counts unreleased
  results and running calls; `destroy` requires `active_work == 0`.

## 3. Compose (I2) — Transcript → SubtitleDocument
Rules-only, deterministic, offline. Input `SubtitleComposeInput`; the transcript's SHA-256(JCS) is recomputed and must
equal `transcript_sha256`; `media.asset_id/asset_sha256` must equal `transcript.source` (IR-03).
- Every cue word is a transcript word with id, text, start/end copied verbatim (`origin "asr"`); no word, timing or
  confidence is created; the transcript is never modified (P12 checks request bytes unchanged).
- A cue never spans two segments; at most `rules.max_lines` lines of `rules.max_chars_per_line` *display* characters
  (greedy wrap, words never split); ≤ 64 words; closes after sentence-final punctuation (`. ! ? ؟ … ۔`) or before a
  pause ≥ 700 ms.
- Cue start = first word start; end = max(last word end, start + `min_cue_us`, start + chars / `max_cps`), clipped to
  the next cue's start but never before its own last word end; cues never overlap and have positive duration.
- `Cue.direction` from the transcript direction and strong characters; `emphasis = 0`, `highlight = false` (IR-01).
- Identity: `document_id`/`content_id` from the request; `transcript {transcript_id, sha256}`; media/language/
  `style_ref`/`style`/`rules` copied verbatim. Manual edits (replace/insert/delete/split/join) are expressible in the
  contract and render/export (P15).

## 4. render_preview (I3)
One transparent PNG of the cues visible at `at_us`, through the shared compositor, at the requested size
(16..8192). Output written per `OutputFile` policy: absolute local path only (relative, `..`, UNC, device names,
missing directory, wrong extension, directory target refused), temp file in the destination directory, re-read and
verified (size + SHA-256) before rename; result carries `sha256`, `size`, `width`, `height`. Same request twice ⇒
identical bytes. Template resolution: `style_ref` id/version, used only when SHA-256(template.json) equals
`template_sha256` (IR-04).

## 5. Templates (I6)
Declarative `blueberry.template/1` in data packages; primitives and capability whitelist in `bbsc_template.c`
(`COMPOSITOR_INTERFACE.md §5`). Inventory in `bb.tpl.core` 1.0.0:

| Template | Version | Status in this build |
|---|---|---|
| bb.karaoke, bb.word-pop, bb.animated-pill, bb.neon-glow, bb.viral-bold, bb.phrase-stacking, bb.kinetic-energy, bb.layered, bb.clean-education, bb.outline | 1.0.0 | load, render, animate (M01) |
| community.sticker-tilt | 1.0.1 | load, render, animate (M01) |
| bb.product-price | 1.0.0 | **refused** (`semantic.price`, IR-01) |
| bb.subject-depth | 1.0.0 | **refused** (`effect.behind_subject`, no subject mask in contract) |

Parameters are bounded and typed (M02); script keys, unknown/undeclared primitives and oversized documents are
refused (M03); the installed template is used through the module pinned by SHA-256 (M04).

## 6. Interchange (I5) — documented losses
No text format reproduces the native compositor; losses are deliberate:
| Format | Keeps | Loses |
|---|---|---|
| SRT export | cue timing (ms, truncated), text lines | style, word timing, highlight, animation |
| WebVTT export | timing, lines, word timestamps (`<00:00:01.000>`), highlight class + colours (`STYLE`), anchor (cue settings) | font weight precision, outline/shadow detail, blur, template animation |
| ASS export | style (font, size, colours, outline/box, shadow offset, bold, alignment, margins), highlight colour, lines; times in cs | word-timing animation, template animation, exact weight, blur, emphasis scaling |
| SRT import | timed text only → `SubtitleImportSrtOutput` cues + warnings | — (no words, no identity: the result is not a SubtitleDocument) |

SRT import: encodings `utf-8`, `auto` (UTF-8 / UTF-16LE/BE BOM / CP1256 detection); warnings `bad_timestamp`,
`empty_cue`, `too_many_lines`, `overlap_trimmed`, `encoding_replaced`; out-of-order cues are sorted. Export refuses
documents with a non-null `style_override` (IR-05). Times stay non-overlapping after truncation. ASS output is
re-parsed and rendered with libass 0.17.4 in the harness (X suite).

## 7. Typography and timing (I4/I7)
Typography suite T01–T10 (joining forms, ZWNJ, diacritics, mixed RTL/LTR order, digits/punctuation, wrapping in the
safe area for 1080×1920 and 1920×1080, highlight colour, anchors, stroke/shadow/background premultiplied, font
fallback, unknown font refused). Timing suite K01–K05 (seek determinism forward/backward for static and two animated
templates, monotonic media-clock playback without input events, cancellation + scene reuse). Visual V01/V02
(representative Persian frames, contact sheets, golden hashes — `TEST_EVIDENCE.md`). This is the *rendering* side of
TB-015; the playback timeline itself belongs to the shell.

## 8. Not in scope / not done
No semantic model, no `render@1`, no video decode, no product activation, no production signing, no change to
contracts, root build or other agents' paths (the CI workflow file is the one owner-requested addition outside
`engines/subtitle/`).
