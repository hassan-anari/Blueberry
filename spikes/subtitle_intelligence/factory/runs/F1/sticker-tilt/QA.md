# sticker-tilt QA (Template Factory step 6/7)
- v1.0.0 = raw AI output (raw_output.json): schema VALID on first attempt.
- Automated preview check: PASS (words drawn, 0 missing glyphs, inside safe area).
- Human review (agent acting as reviewer, not the owner): REJECTED for readability — the brief asked for a sticker behind
  every word, but the renderer's `bg.word_pill` is drawn only behind the active word (documented renderer semantics), so
  the other words were dark text directly on video.
- v1.0.1 = manual revision of the AI output (white text + dark stroke for non-active words). Provenance method
  "ai-assisted" (validator enum: manual|ai-assisted|ai-generated). A per-word sticker for every word would need a new renderer primitive
  (e.g. `bg.every_word_pill`) → renderer update, not a template change.
