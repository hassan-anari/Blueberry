# Golden frame references (I-SUBTITLE, PH06-I01)

`windows-x64.json`: SHA-256 of the premultiplied BGRA8 buffer of each V01 frame (key = `<doc>_<WxH>_<template>_c<cue>`),
as rendered by the Windows x64 CI build (MinGW-w64 UCRT64 locked toolchain, static text stack from `deps/deps.lock`).
Compared by selftest test V02 (`bbsub_harness selftest ... windows-x64.json`).

Accepted from CI run 48361003523 (source `a1f4062c9507b143c577b4a2fbde51d6ef020fa4`) only after:
1. technical validation `check_frames.py` 18/18 (transparency, ink ratio, safe area, colour, own PNG decoder);
2. independent cross-stack comparison: the same 18 frames rendered on Linux arm64 with the distribution's FreeType
   2.13.3 / HarfBuzz 10.2.0 / FriBidi 1.0.16 are byte-identical (IoU 1.000, mean |dA| 0.00);
3. visual review of both contact sheets and full-resolution crops (TEST_EVIDENCE.md §4 records what was checked and
   the two by-design observations: the animated-pill shot is captured mid-glide; phrase-stacking alternates sides).
Regenerating this file requires the same three steps; never copy hashes from a run without them.
