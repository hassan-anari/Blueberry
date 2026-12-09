# Template Factory workflow

Goal: ship new caption looks continuously as **data** (declarative packages) to an already-installed, unchanged application.
Tools (all in artifact C, no Python needed for the validator/packager): `bbsi validate`, `bbsi pkg manifest|verify`,
`bbsi render` (Persian previews), `bbsi export-mp4` (clips), `bbsi catalog-build` (publish), `bbsi catalog …` (client operations).
Python is used only by optional batch tooling (`templates/render_previews.py`, `ci/*.py`).

## Pipeline

```
trend register row ─► brief (factory/briefs/Bn-*.txt)
   ─► author: manual JSON | AI-assisted | AI-generated (TEMPLATE_GENERATION_AI_PROMPT.md)
   ─► bbsi validate        (strict schema, capability whitelist, bounded numbers, data-only files)
   ─► bbsi pkg manifest    (sha256 of every file)
   ─► Persian preview      (render_previews.py: 4 frames + custom params + mixed script; words drawn, 0 missing glyphs, safe area)
   ─► human review         (approve / reject with reason; a rejection creates a NEW version, never edits the published one)
   ─► bbsi catalog-build   (publish; refuses to change an existing id@version)
   ─► client: refresh → install (hash-verified) → activate → use; projects stay pinned to their version
```

## Provenance classes (kept distinct)

| Class | Meaning | Examples |
|---|---|---|
| `manual` | hand-written JSON | the 19 initial templates (`templates/build_initial.py`, written by the previous agent) |
| `ai-generated` | raw LLM output accepted unchanged after automatic validation + review | typewriter-lower-third 1.0.0, gradient-rise 1.0.0 (run F1) |
| `ai-assisted` | LLM output revised by a human/agent before acceptance | sticker-tilt 1.0.1; gradient-rise 1.1.0 (update demo) |
| automatically validated | a *gate*, not an authoring class: every package above passed `validate` + preview checks | all |

The run-F1 LLM was the previous implementation agent itself following the prompt in-session (recorded in each package's
`provenance.ai_model`); no external generation API was called. This is honest AI generation but not an independent model run.

## Review example preserved: sticker-tilt

`factory/runs/F1/sticker-tilt/QA.md`: v1.0.0 (raw AI output) was schema-valid and passed automatic checks but was **rejected** in
review because non-active words were dark text directly on video (the brief asked for a sticker behind every word, which no
primitive provides). v1.0.1 is the revised, accepted package; the per-word sticker for every word is logged as a renderer
feature request (`bg.every_word_pill`), demonstrating the rule: new combinations ship as data, new effects need a renderer update.

## Acceptance demonstration (`ci/factory_e2e.py`)

For each of `typewriter-lower-third`, `sticker-tilt`, `gradient-rise`, starting from a freshly staged portable Lab:

| Step | Check id |
|---|---|
| 1 build | done by CI/`package/stage.sh` before the script |
| 2 record executable hashes | `F-02-EXE-HASH-RECORDED` |
| 3 import authored package into a factory workspace | (copy) |
| 4 validate + manifest + verify | `F-04-VALIDATE` |
| 5 Persian preview frames (words drawn, 0 missing glyphs) | `F-05-PREVIEW` |
| 6 publish into the Lab's test catalog | `F-06-PUBLISH` |
| 7 the **existing** Lab executable refreshes the catalog | `F-07-REFRESH` (Lab `--auto` with `BB_LAB_TEMPLATE=id@version`) |
| 8 install (hash-verified) | `F-08-INSTALL` |
| 9 customise a colour parameter | `F-09-CUSTOMISE` |
| 10 apply to the caption document, save, reload pinned | `F-10-APPLY+PIN`, `F-10b-PROJECT-PINS-VERSION` |
| 11 export MP4 (audio preserved) | `F-11-EXPORT-MP4` |
| 12 executables byte-identical | `F-12-EXE-HASH-UNCHANGED` |

Versioning: `V-01` publish gradient-rise 1.1.0 next to 1.0.0 · `V-02` install + activate 1.1.0 · `V-03` the project pinned to 1.0.0 renders a
byte-identical frame after the update · `V-04` rollback to 1.0.0 · `V-05` republishing changed content as 1.0.0 is refused (immutable) ·
`V-06` missing version is an explicit error · `V-07` installed templates usable with no catalog source (offline).
Catalog features: `C-01` search · `C-02` category filter · `C-03` preview media + renderer compatibility metadata · `C-04` installed/active/favourite status.

Local sandbox result: 36/36 (+ catalog checks added after); Windows CI result: see GATE_REGISTER.md.

## Publication instructions (owner)

1. Put the package folder (template.json + fonts + preview.png) under a workspace dir.
2. `bbsi validate DIR\template.json` → `bbsi pkg manifest DIR` → `bbsi render DOC DIR\template.json out\p --times 1200,3000 --size 540x960`.
3. Review the preview; on change bump `version`.
4. `bbsi catalog-build WORKSPACE CATALOG_DIR` (CATALOG_DIR is what the app reads: `<SubtitleLab>\catalog` or a mirrored static HTTP folder).
5. In the Lab: Templates → refresh → Install → Use this version.
