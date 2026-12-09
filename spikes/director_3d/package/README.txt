Blueberry Director Lab - Phase 01R-B 3D previsualization feasibility prototype (unsigned, NOT a product build)
==========================================================================================================

What this is
  A portable Windows x64 folder. No installer, no admin rights, no Rust/Python/Blender/Unity/browser needed.
  - director_lab.exe   CUI desktop host (stand-in for Blueberry Core). It loads director_3d.dll when the 3D Director
                       opens; "Close 3D Director" unloads it and "Open 3D Director" loads it again on demand.
  - director_3d.dll    the optional 3D Director module: scene spec, procedural low-poly assets, CPU renderer,
                       storyboard / GLB export, simulated AI revision. Loaded and unloaded at run time.
  - d3dtool.exe        headless command-line tool: validation, renders, storyboards, GLB, self-tests, measurements.
  - scenes\            three built-in example scenes (talking head, cafe product demo, outdoor walk) - JSON spec v1.
  - locations\         photo-derived rooms: *.location.json (environment interpreted from photos by an AI model,
                       unedited, with provenance/confidence per value) + *.plan.json (manual shot plan on top).
                       3 owner reference rooms + White House Cabinet Room 1946 (2 public-domain photos).
  - refs\              reference photos: only the 2 public-domain Cabinet Room photos (see refs\README.txt, SOURCES.md).
                       The owner's 3 photos are NOT included (rights unverified); copy your own copies here to compare.
  - schemas\           location.schema.json - strict JSON Schema for AI-generated location layers.
  - PHOTO_TO_SCENE_AI_PROMPT.md  ready-to-use prompt: photos + this prompt -> any multimodal AI -> location JSON.
  - fixtures\          test fixtures: malformed scenes and location layers, Forma-modelled GLB, simulated AI inputs,
                       A/B/C/D renderer-comparison scenes.
  - fonts\             Vazirmatn (Persian) and Inter (English), SIL OFL 1.1.   licenses\  third-party notices.

Try it (owner validation guide: docs/phase01r/agent-b/WINDOWS_VALIDATION_GUIDE.md in the repository)
  1. Double-click director_lab.exe. The talking-head scene opens in the 3D viewport.
     Right-drag = orbit, middle-drag (or Ctrl+right-drag) = pan, wheel = zoom, left-click = select,
     left-drag on the selected item = move it on the floor plane (Shift = up/down), Q/E = rotate, arrows = nudge.
  2. Pick shots on the left; the 9:16 shot preview on the right follows every edit. Use Wide/Medium/Close-up,
     the camera move list and the time slider (Play) to see push-in / pull-out / pan / orbit / dolly.
  3. "Load approved script + AI scene proposal" then "Creator: I only have one ring light" runs the simulated
     AI revision (deterministic fixtures, no AI service is contacted).
  4. Export storyboard / GLB / camera PNG / scene JSON: files are written to the exports\ folder.
  5. "Close 3D Director" unloads director_3d.dll; the status line reports memory before/after.
  6. Quality toggle (viewport toolbar): 2x2 supersampled still for checking the look; leave it off while editing.
     Storyboard export always renders quality frames.
  7. Photo-derived rooms (left list): open a room, pick "Reference view", toggle "Reference photo" to compare.
     "Import location scene..." loads a location JSON (e.g. one an AI produced with PHOTO_TO_SCENE_AI_PROMPT.md);
     problems are listed with their exact JSON path and nothing is changed. A starter plan (presenter, phone on
     tripod, ring light, 3 shots) is added; move things and export as usual.

Automated tests: run_tests.cmd (writes test_output\). Exit code 0 = all self-tests passed.
Everything 3D here is a planning aid: approximate geometry, illustrative light, no lens or photometric accuracy.
Rooms built from a single photo are approximate (no metric accuracy); one real measurement improves scale.
