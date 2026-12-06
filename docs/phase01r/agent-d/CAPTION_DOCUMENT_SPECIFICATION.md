# Caption document specification — `blueberry.caption/1`

Implementation: `spikes/subtitle_intelligence/src/doc.c` (parse/serialize/validate/edit), `src/semantic.c` (analysis, merge).
Tests: `tests/bbsi_tests.c` groups `DOC-*`, `EDIT-*`, `OVERRIDE-*`, `REVISIONS`, `SEM-*`, `SNAP-*`, `VAL-DOC-*`.

## 1. Principles

1. **The transcript is never changed by analysis.** Semantic providers write only `analysis.words[id]`; recognised text,
   original text and timestamps are owned by import + explicit user edits (`SEM-NEVER-CHANGES-WORDS-OR-TIMES`).
2. **Three independent per-word quantities**, never merged:
   `asr_conf` (acoustic confidence from tinyasr, `null` if the engine gave none), `analysis.semantic` (importance 0..1 from a
   semantic provider), and `overrides` (user-selected highlight / emphasis). Visual emphasis is *derived* from these at layout time
   and is not persisted as truth (`DOC-ASR-CONF-SEPARATE`, `SEM-SEPARATE-FROM-CONF`).
3. **Integer microseconds** for all times (timebase 1/1 000 000) — no float drift between preview, export and SRT/ASS (`DOC-TIMES-INTEGER-US`).
4. **Stable ids**: `w000001…` words, `s0001…` segments. Ids are never reused, even after delete/join; `next_word_seq` only grows
   (`DOC-IDS-STABLE`, `EDIT-NO-ID-REUSE`).
5. **Deterministic serialisation**: save → load → save is byte-identical (`DOC-ROUNDTRIP-BYTE-IDENTICAL`, `DOC-ROUNDTRIP-AFTER-EDITS`).
6. **Template version pinning**: a document references exactly one `id` + `version` + `sha256`; a reference without an exact version is invalid
   (`DOC-TEMPLATE-NEEDS-VERSION`). Installing a newer version never changes a pinned project (Factory `V-03`).

## 2. Top-level layout

| Key | Content |
|---|---|
| `schema` | `"blueberry.caption/1"` (other values rejected: `DOC-REJECT-SCHEMA`) |
| `document_id`, `content_id` | derived from the source transcription SHA-256 (`doc-<16 hex>`) |
| `revision` | monotonically increasing; one revision per edit or analysis |
| `media` | `uri`, `sha256`, `duration_us`, `timebase`, `frame_rate{num,den}`, `width`, `height`, `vfr` |
| `language`, `direction` | `fa` / `rtl` by default |
| `source` | ASR provenance: `engine` (tinyasr), `package_id`, `package_version`, `word_timestamps` (`native`), `sha256` of the imported JSON |
| `segments[]` | `id`, `start_us`, `end_us` |
| `words[]` | transcript (below) |
| `next_word_seq` | next id number |
| `analysis` | `provider`, `provider_version`, `words{id:{semantic,tags,sentence,phrase}}` |
| `overrides.words` | `{id:{highlight:0/1, emphasis:0..1}}` |
| `presentation` | `template{id,version,sha256}`, `params{}`, `position{anchor,x,y}`, `subject_mask` |
| `render` | output `width`, `height`, `frame_rate`, `renderer` version string |
| `revisions[]` | `rev`, `op`, `author` (`system`/`user`), `detail` JSON |

### Word

`id`, `text` (current), `orig` (ASR text, `""` for inserted words), `start_us`, `end_us`, `orig_start_us`, `orig_end_us`, `seg`,
`origin` (`asr|insert|split|join|replace`), `joined_into`, `asr_conf`, `deleted` (soft delete keeps mapping).

## 3. Edit rules (deterministic)

| Operation | Rule | Test |
|---|---|---|
| replace | text changes, timing unchanged, `semantic` of that word becomes stale (−1) | `EDIT-REPLACE-KEEPS-TIME` |
| insert after | gap ≥ 120 ms → new word fills the gap; else previous word split at its midpoint; at start: `[max(0,next−300 ms), next.start]` | `EDIT-INSERT-*` |
| delete / restore | soft delete; id and times kept | `EDIT-DELETE-SOFT` |
| split | interval divided proportionally to code-point length; first part keeps the id | `EDIT-SPLIT-PROPORTIONAL` |
| join | A keeps id, spans `[A.start, B.end]`, text = A+B; B soft-deleted with `joined_into` | `EDIT-JOIN-UNION` |
| highlight override | −1 clear / 0 off / 1 on, survives every re-analysis | `OVERRIDE-HIGHLIGHT`, `SEM-RECOMPUTE-KEEPS-OVERRIDES` |

Original ASR text is always preserved in `orig` (`EDIT-ORIGINAL-TEXT-PRESERVED`). Every edit appends a revision (`REVISIONS`).

## 4. Persian text handling

- Analysis key (`bbsi_fa_key`): Arabic → Persian letters (ي→ی, ك→ک), digits → Latin, tatweel/harakat removed, **ZWNJ kept**.
  Normalisation is used only for analysis; displayed text is never rewritten.
- ZWNJ/half-space: `bbsi_fa_zwnj_suggest` produces suggestions only (never auto-applied). Words containing ZWNJ are one word (`SHAPING-ZWNJ-ONE-WORD`).
- Digits: display-time transform only (`keep|persian|latin`), context aware since 01R-D continuation: tokens containing Latin letters
  (`MP4`, `1080p`) and numbers next to Latin words (`iOS 18`) keep their digits (`TYPO-DIGITS-LATIN-TERMS-KEPT`).
- Mixed Persian/English: words are tagged `LATIN`/`MIXED`; bidi runs are resolved per phrase (`BIDI-MIXED-LTR-ISLAND`).

## 5. Semantic integrity across threads (continuation addition)

The Lab analyses an immutable clone (`bbsi_doc_clone`) on a worker. `bbsi_doc_merge_semantic(live, snapshot)` copies only
`semantic/tags/provider` for words whose id **and** text still match; edited or deleted words are counted *stale* and left
un-scored (`semantic = −1`) so the UI shows "re-analyse"; a result whose `document_id` differs (document replaced) is discarded
(`SEM-MERGE-SNAPSHOT`, `SEM-STALE-AFTER-EDIT`, `SEM-REPLACED-DOC-DISCARDED`).

## 6. Long text and the ShenavaSanj tokenizer

ShenavaSanj was trained with `max_length=64`; its position table has 512 entries. libbbsi never truncates: words are packed into
windows of ≤ 62 sub-words (+CLS/SEP = 64) with ≥ 16 sub-words of left context overlap; each word takes its score from the first window
where it is not inside the overlap. The committed reference shows why: a 203-word text scores only 55 words with upstream `max_length=64`
truncation (`results/shenavasanj/reference_summary.json → long_text`). The native WordPiece tokenizer produces ids and word maps identical to the
HF tokenizer for all 115 evaluation texts (`ci/tokenizer_parity.py`).

## 7. Validation limits (hostile input)

Duplicate ids (O(n log n) check), non-monotonic starts, negative or > 24 h times, NaN/out-of-range scores, dimensions > 16384 (media) /
8192 (output), fps > 1000, documents > 64 MiB, > 200 000 words, malformed JSON → rejected with an error, never a crash (`VAL-DOC-*`).
