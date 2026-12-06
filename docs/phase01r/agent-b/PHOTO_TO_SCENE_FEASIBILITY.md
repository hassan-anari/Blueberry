# PHOTO_TO_SCENE_FEASIBILITY — real location photos → editable 3D environment → cinematography plan
Revision 1.0.0 | 2026-12-06 | Phase 01R-B final validation, Agent B

**Evidence run:** Windows CI [47649776805](https://github.com/hassan-anari/Blueberry/actions/runs/47649776805) (commit `af4c247`, code = PR head).
Contract: [MULTIMODAL_SCENE_GENERATION_CONTRACT.md](MULTIMODAL_SCENE_GENERATION_CONTRACT.md) · prompt: [PHOTO_TO_SCENE_AI_PROMPT.md](PHOTO_TO_SCENE_AI_PROMPT.md).

## 1. Verdict
**Feasible as a planning workflow, not as measurement.** From one or two ordinary photos, a multimodal model following the prompt produced
location layers that validated first time, imported in 14–36 ms, and gave editable rooms whose layout (what is where, which wall has the windows,
circulation) matches the photos well enough to plan camera, presenter and light positions. Absolute dimensions are estimates (no metric claims),
depth from a single photo is the weakest value, and furniture is mapped to a finite asset vocabulary.

## 2. Categories (how each artefact was made)
| Category | What | Where |
|---|---|---|
| **Real photos** | 3 owner reference photos (single-photo cases; supplied by the owner, **rights unverified → not redistributed**, referenced by name + SHA-256 only) · 2 public-domain photos of one room (multi-photo case) | owner: delivered privately (`owner_private_pack.zip`, not in the repo) · `spikes/director_3d/refs/` + `refs/SOURCES.md` |
| **AI-generated (agent model)** | the 4 location layers (`generator.kind = "agent-multimodal-model"`): produced by the Hark agent's own multimodal model following PHOTO_TO_SCENE_AI_PROMPT.md v1 — not a third-party provider API; model identity not exposed; **unedited** | `spikes/director_3d/locations/*.location.json` |
| **Manual** | the shot plans (presenter, phone/camera tripod, ring light/softbox, 4 shots each) on top of each layer; the contract's minimal example | `locations/*.plan.json`; contract §8 |
| **Deterministic fixtures** | 17 invalid layers; boutique "ring light only" constraint | `fixtures/invalid_location/`, `fixtures/ai/boutique_constraint_ring_only.json` |
| **NOT RUN** | owner multi-photo case (no second owner view of the same room was available); any live third-party AI provider call; metric validation against a tape measure | — |

## 3. Workflow demonstrated
photo(s) → prompt → **location layer JSON** (observed / inferred / user-provided / unknown per value) → `Import Location Scene` (validate,
build room + objects, add starter plan) → editable 3D room in the viewport → shot plan (presenter, phone on tripod, ring light, wide/medium/close-up,
9:16 preview, camera move, blocking path) → storyboard export. Changing an equipment constraint edits only the plan
(`location_preserved_under_constraint`: 28 location objects identical by hash, layer JSON byte-identical; plan lights now 1 ring / 0 softbox).

## 4. Case A — multi-photo, public domain: White House Cabinet Room, 1946
| # | Required item | Result |
|---|---|---|
| 1 | Original photos | `refs/cabinet_room_1946_nara_199449.jpg`, `…_199450.jpg` — Abbie Rowe, 5 Nov 1946, U.S. National Archives (NARA 199449 / 199450), public domain (US federal work), Wikimedia Commons 1280 px thumbnails; URLs + SHA-256 in `refs/SOURCES.md` |
| 2 | Structured visual assessment | `assessment.summary/materials/lighting` in the layer (summary in §6 below) |
| 3 | Room boundaries & major objects | rectangular room, walls north/east/west modelled (south behind both cameras left open); 41 objects: conference table, carpet, 24 chairs, fireplace mantel (`box_generic`) + firebox (`wall_panel`), portrait (`picture_frame`), ship models (`product_box`), 2 door niches + NW arched doorway (`door`), 3 windows, 4 drapes (`wall_panel`), bowl pendant (`pendant_cone`) |
| 4 | Approximate dimensions | 7.4 × 10.6 × 4.2 m (W × D × H), *inferred*, scale from typical sizes (door niche 2.3 m, seat 0.46 m, table 0.76 m, ~0.62 m of table edge per chair), confidence 0.4 |
| 5 | Relative placement | table on the room axis, 9 chairs per long side + ends, fireplace wall north, windows east; p2 used to confirm table length, chair count and the window wall |
| 6 | Materials & colours | plaster walls, patterned carpet, dark polished wood, leather chairs; **photos are monochrome → every colour is inferred (confidence ≤ 0.4)** |
| 7 | Windows & light sources | 3 east windows (daylight, panel), bowl pendant over the table, two wall sconces (4 light sources) |
| 8 | Uncertain / occluded | 8 entries: south wall, ceiling height, a third window outside both frames, flags (no asset), table moulding/pedestal, table-top items, colours, overall scale |
| 9 | Validated scene JSON | `locations/supp_cabinet_room_1946.location.json` + `.plan.json` — `VALID` (CI `locations/validate.txt`), JSON Schema 0 errors (local) |
| 10 | Generated editable 3D scene | `d3dtool import-location` → `IMPORTED … photos=2 objects=41 starter_shots=3 in 35.77 ms` (CI); Lab `lab_19`, `lab_21` |
| 11 | Camera preview | 9:16 wide/medium/close-up, quality + interactive: `screenshots/final_validation/cabinet_room/s1_wide_9x16_*.png`, `s2_medium…`, `s3_closeup…` |
| 12 | Photo vs generated | `cabinet_room/photo_vs_scene_p1.png` (p1 vs the `photo_view` camera), `photo_p2_vs_diorama.png`, Lab reference panel `lab/lab_20_supp_cabinet_room_reference_panel_en.png` |

![Cabinet Room: photo p1 vs generated location (photo_view camera)](screenshots/final_validation/cabinet_room/photo_vs_scene_p1.png)

**Honest comparison (agent review):** layout, wall order, door/fireplace/portrait positions, window wall and the long table with two chair rows
match. Differences: the estimated photo viewpoint is too central and slightly high (the photo is taken left of the table axis, so the table runs
diagonally there); leather armchairs and wall-side club chairs become the generic `chair`; drapes are flat panels, the portrait a plain frame; ceiling and cornice
are not modelled; colours are guesses. This is the expected quality for planning, not a reconstruction.

## 5. Case B — single photo, three owner rooms (photos withheld)
Home office (16 objects), coffee shop (43 objects), clothing boutique (28 objects). All three layers validated first time, round-trip byte-identical
(`location_roundtrip[1-3]`), imported with a starter plan (home office 14.33 ms), and carry 8–9 uncertainty entries each. Renders and Lab
screenshots of these rooms exist in the CI evidence artifact (they contain **no photo pixels**), but they are not committed here; the
photo-vs-scene comparison sheets that *do* contain the owner's photos are only in the private pack. The Lab shows "Reference photo not present
(owner photos are not redistributed)…" until the owner copies the photos into `refs\` (WINDOWS_VALIDATION_GUIDE §5).

## 6. Per-room interpretation summary (from the layers; no photos)
### Home office with wall-to-wall bookshelf (owner reference 01)  (`owner_01_home_office`)

- Photos: `01_home_office.jpg` 1600x1067 sha256 `4057507ab9dd1802136dc66e9972fbdbcb753ccebb42fede0e4f8077b37380dc`
- Generator: agent-multimodal-model — Hark agent multimodal model (identity not exposed; not a third-party provider API) (PHOTO_TO_SCENE_AI_PROMPT.md v1). Manual corrections to the layer: none (unedited); the shot plan (`owner_01_home_office.plan.json`) is manual.
- Scale: assumed_typical_sizes (inferred, confidence 0.4): Ceiling height 2.7 m (typical), bookshelf rows ~0.27 m, desk height 0.74 m and depth ~0.95 m; horizon/vanishing point read from wall-floor and wall-ceiling lines.
- Room (approximate, not metric): 3.6 x 4.2 x 2.7 m (W x D x H); walls modelled: north, east, west; floor light oak planks, walls white plaster
- Objects: 16 (window x4, bookshelf x2, wall_panel x1, door x1, box_generic x1, desk x1, monitor x1, laptop x1, product_box x1, coffee_cup x1, office_chair x1, pendant_linear x1); light sources: 2 (daylight_east:window, pendant_light:pendant)
- Field provenance: inferred 40, observed 34, unknown 1; mean confidence 0.51 (min 0.20, max 0.80); user-provided: 0 (no measurements supplied)
- Summary (observed): Narrow study about 3.6 x 4.2 m. A floor-to-ceiling bookshelf covers the far wall. A large white desk on steel trestle legs stands mid-room with a monitor, a laptop on a stand and a black mesh office chair. Left wall: oak door, a glazed interior window into another library room, and an exposed board-formed concrete section near the far corner. Right wall: oak-framed full-height glazing above a deep white sill.
- Materials: Light oak plank floor, white plaster walls, board-formed concrete panel, oak door and window frames, white laminate desk top, chrome/steel legs, black mesh chair.
- Lighting: Strong daylight from the east glazing (overcast-bright, cool), soft fill from the white surfaces; a linear pendant above the desk appears off.
- Uncertain / occluded (8): **south wall**: Not visible (behind the camera); room depth behind the camera assumed ~0.5 m, wall left out. | **ceiling**: Ceiling not modelled; a second ceiling canopy near the camera may be another pendant or a cable rail (unclear). | **camera**: The photo uses perspective-corrected (shifted) framing: vanishing point at about 60% across / 40% down. A centred camera with the same lens shows a slightly different crop. | **desk**: Desk size from perspective (~1.6 x 0.95 m); could be 2.0 x 0.9 m. Its right end meets the window sill. | **desk top**: Papers, pens, cables, keyboard area and a small box omitted. | **interior window**: The room seen through the interior window is not modelled. | **east wall**: The nearest glazing panel and the sill continue out of frame; extent behind the camera unknown. | **whole room**: No measurement given: all sizes rest on typical furniture sizes and a 2.7 m ceiling (confidence ~0.4).
- Cinematography plan (manual): presenter `presenter` (1.74 m, talking, path 3 keys); camera body phone_on_tripod (9:16); lights: ring_key (ring); shots: s1_wide [wide, dolly, cam phone_cam], s2_medium [medium, static, cam phone_cam_medium], s3_closeup [closeup, push_in, cam phone_cam_closeup], s4_photo_view [custom, static, cam photo_view]

### Coffee shop with bar counter and banquette (owner reference 02)  (`owner_02_coffee_shop`)

- Photos: `02_coffee_shop.jpg` 900x600 sha256 `08c39c4fb113dafc847926675a3d00e2b03e2b5a92fa17a4e6d489df629ceda8`
- Generator: agent-multimodal-model — Hark agent multimodal model (identity not exposed; not a third-party provider API) (PHOTO_TO_SCENE_AI_PROMPT.md v1). Manual corrections to the layer: none (unedited); the shot plan (`owner_02_coffee_shop.plan.json`) is manual.
- Scale: assumed_typical_sizes (inferred, confidence 0.4): Bar counter height 1.0 m, door 2.0 m, cafe table 0.72 m, stool seat 0.65 m; horizon at ~1.4 m read from the counter-top edge.
- Room (approximate, not metric): 4.9 x 6.4 x 3.0 m (W x D x H); walls modelled: north, east, west; floor terracotta tiles, walls dark walnut panelling
- Objects: 43 (bar_stool x6, cafe_table x6, pendant_cone x5, banquette x4, bentwood_chair x4, box_generic x3, picture_frame x3, wall_cabinet x2, window x2, counter x1, shelf x1, vase_flowers x1, plant x1, coffee_cup x1, door x1, ac_unit x1, wall_panel x1); light sources: 4 (daylight_east:window, pendants_counter:pendant, pendants_tables:pendant, downlight:ceiling_spot)
- Field provenance: inferred 102, observed 84; mean confidence 0.51 (min 0.30, max 0.75); user-provided: 0 (no measurements supplied)
- Summary (observed): Long, narrow kissaten-style cafe about 4.9 x 6.4 m. A long wooden bar counter with six pedestal stools runs down the left side; behind it a back bar with louvred wall cabinets. On the right, a leather banquette under large windows faces a row of small square white-top tables with bentwood chairs. Cone pendants hang over the counter and the tables.
- Materials: Terracotta tile floor, dark walnut wall panelling, light wood counter top, brown leather upholstery, white table tops, woven brass/rattan lamp shades, white ceiling with recessed downlights.
- Lighting: Daylight from the east windows (bright, cool) mixed with warm 2700 K pendants and two warm wall sconces; recessed ceiling downlights.
- Uncertain / occluded (9): **south wall**: Entrance side behind the camera not visible; wall left out. | **ceiling**: Ceiling, recessed downlights and a large woven ceiling fixture at the top edge are not modelled (only the light they give). | **back bar**: The kitchen/back-bar area behind the counter is only partly visible; depth and fittings are guesses. | **counter**: The counter continues out of frame toward the camera; its near end is unknown. | **booth divider**: Turned spindles simplified to a panel; exact position along the banquette uncertain. | **east wall**: Two small wall sconces near the ceiling are omitted as geometry. | **counter top**: Jars, glasses, the coffee machine area and small decor items are omitted or simplified. | **tables**: Five tables assumed (four clearly visible); the nearest table is partly cut off. | **whole room**: No measurement given; sizes rest on typical bar/table/door heights (confidence ~0.35-0.5).
- Cinematography plan (manual): presenter `presenter` (1.7 m, talking, path 3 keys); camera body phone_on_tripod (9:16); lights: ring_key (ring); shots: s1_wide [wide, pan, cam phone_cam], s2_medium [medium, static, cam phone_cam_medium], s3_closeup [closeup, push_in, cam phone_cam_closeup], s4_photo_view [custom, static, cam photo_view]

### Clothing boutique, two concrete rooms (owner reference 03)  (`owner_03_clothing_boutique`)

- Photos: `03_clothing_boutique.jpg` 1280x872 sha256 `29ca1e729f94acca062848256536248d680e57db1d768d7addf41ad57d5e0f53`
- Generator: agent-multimodal-model — Hark agent multimodal model (identity not exposed; not a third-party provider API) (PHOTO_TO_SCENE_AI_PROMPT.md v1). Manual corrections to the layer: none (unedited); the shot plan (`owner_03_clothing_boutique.plan.json`) is manual.
- Scale: assumed_typical_sizes (inferred, confidence 0.4): Camera height ~1.5 m; rails 1.6 m; display tables 0.45-0.9 m; the opening header read at ~2.25 m; vertical FOV assumed ~60 deg.
- Room (approximate, not metric): 8.0 x 12.0 x 3.6 m (W x D x H); walls modelled: north, east, west; floor polished concrete, walls grey limewash plaster
- Objects: 28 (wall_segment x5, clothing_rack x5, box_generic x3, track_light x3, rock x2, display_table x2, window x2, picture_frame x1, rug x1, plant_large x1, wall_panel x1, mirror_round x1, product_box x1); light sources: 4 (daylight_east:window, track_spot_left:ceiling_spot, track_spot_mirror:ceiling_spot, poster_lightbox:practical)
- Field provenance: inferred 71, observed 57, unknown 1; mean confidence 0.49 (min 0.30, max 0.75); user-provided: 0 (no measurements supplied)
- Summary (observed): Large minimal boutique about 8 x 12 m in grey limewash/concrete. A thick partition with a wide opening divides a front room (rug, black-garment rail, large poster lightbox) from a back room with clothing rails along the left, a tall plant, a round mirror in a back-wall niche with two rocks, stone display tables in the middle and a long T-rail of garments on the right.
- Materials: Polished grey concrete floor, grey limewash plaster walls, stone slab display tables (onyx/travertine, white marble, dark green marble), steel garment rails, cream patterned wool rug, black track spots.
- Lighting: Even daylight from tall windows on the right of the back room plus black track spotlights; the poster is likely a lightbox. Soft, low-contrast shadows.
- Uncertain / occluded (9): **south wall**: Front-room wall behind the camera and the shop entrance are not visible. | **ceiling**: Ceilings not modelled; back-room ceiling height (~3.6 m) inferred from track lights. | **west wall, back room**: An arched doorway/alcove at the far left with a plant beyond is only partly visible; not modelled. | **north wall**: The mirror sits in a recessed niche; recess depth unknown, drawn as a flat lighter panel. | **east wall**: The right side of the back room (windows, pillar) is partly hidden by the T-rail and poster; window count/size uncertain. | **poster**: The printed photograph on the poster is not reproduced (flat tone). | **rails**: Individual garments, hangers and colours are generic; red shoes, sneakers and small accessories omitted. | **whole room**: Room depth (~12 m) depends on an assumed 60 deg vertical field of view; could be +/-25%. | **floor**: Floor grilles near the partition omitted.
- Cinematography plan (manual): presenter `presenter` (1.72 m, talking, path 3 keys); camera body camera_on_tripod (9:16); lights: softbox_key (softbox); shots: s1_wide [wide, push_in, cam main_cam], s2_medium [medium, static, cam main_cam_medium], s3_closeup [closeup, static, cam main_cam_closeup], s4_photo_view [custom, static, cam photo_view]

### White House Cabinet Room, 1946 (multi-photo, public domain)  (`supp_cabinet_room_1946`)

- Photos: `cabinet_room_1946_nara_199449.jpg` 1280x1030 sha256 `c5678d5980981415e12dd53886d210200a850b0aef976b2c4e51e0649263ef31`; `cabinet_room_1946_nara_199450.jpg` 1280x1029 sha256 `f6cba996fa083b7b61dea2eb613609a487e6f1d6bc9ccc21fdc940d49f8e6e0c`
- Generator: agent-multimodal-model — Hark agent multimodal model (identity not exposed; not a third-party provider API) (PHOTO_TO_SCENE_AI_PROMPT.md v1). Manual corrections to the layer: none (unedited); the shot plan (`supp_cabinet_room_1946.plan.json`) is manual.
- Scale: assumed_typical_sizes (inferred, confidence 0.4): Door niche 2.3 m high, armchair seat 0.46 m, table height 0.76 m, about 0.62 m of table edge per chair (9 chairs per long side).
- Room (approximate, not metric): 7.4 x 10.6 x 4.2 m (W x D x H); walls modelled: north, east, west; floor patterned wall-to-wall carpet with darker border, walls painted plaster with cornice
- Objects: 41 (chair x24, wall_panel x5, door x3, window x3, table x1, rug x1, box_generic x1, picture_frame x1, product_box x1, pendant_cone x1); light sources: 4 (daylight_east:window, bowl_pendant:pendant, sconce_w:lamp, sconce_e:lamp)
- Field provenance: inferred 107, observed 70, unknown 4; mean confidence 0.49 (min 0.20, max 0.60); user-provided: 0 (no measurements supplied)
- Summary (observed): Formal rectangular meeting room about 7.4 x 10.6 m with a high ceiling. A long rectangular conference table runs north-south down the middle with about 20 high-back leather armchairs (9 per side plus the ends). The north wall has a white marble fireplace with a large portrait above, ship models on the mantel and two recessed door niches either side; arched openings sit at the north-west and north-east corners. The east wall has tall curtained windows with a flag stand; upholstered club armchairs line the east and west walls.
- Materials: Light plaster walls and ornate cornice, light patterned carpet with a darker border, dark polished wood table (mahogany inferred), dark leather chairs with brass nail-head trim, heavy patterned drapes. Photos are monochrome: every colour is inferred.
- Lighting: Strong daylight from the east windows (overexposed in p2), a ceiling bowl pendant over the table, and wall sconces on the side walls near the north end; flat fill from the light walls.
- Uncertain / occluded (8): **south wall**: Behind both cameras: not visible in any photo; left open. | **whole room**: Monochrome photos: all colours (wood, leather, carpet, drapes) are inferred, confidence <= 0.4. | **ceiling**: Ceiling, cornice detail and ceiling height only partly visible; 4.2 m is an estimate. | **east wall**: p2 shows two curtained windows plus the NE arch; a third window farther south is out of both frames (not added). | **east wall**: Flag stands and the US flag are not modelled (no library asset). | **table**: Table drawn as a plain rectangle; the photographed table has moulded edges and a pedestal base. | **table top**: Telephones, ashtrays, blotters, inkwells and papers omitted. | **whole room**: No measurement given; all sizes rest on typical furniture sizes (confidence ~0.4). Enter a known measurement to rescale.
- Cinematography plan (manual): presenter `presenter` (1.75 m, talking, path 3 keys); camera body phone_on_tripod (9:16); lights: ring_key (ring); shots: s1_wide [wide, dolly, cam phone_cam], s2_medium [medium, static, cam phone_cam_medium], s3_closeup [closeup, push_in, cam phone_cam_closeup], s4_photo_view [custom, static, cam photo_view]


## 7. Performance on the photo rooms (Windows CI; single thread)
| Room | world tris | scene gen (cold) | viewport 1280×720 interactive / quality | 9:16 preview interactive / quality | storyboard (quality) |
|---|---|---|---|---|---|
| owner home office | 20 930 | 10.0 ms | 55.4 / 215.8 ms | 112.3 / 516.0 ms | 4.27 s (7 frames) |
| owner coffee shop | 30 676 | 11.4 ms | 85.4 / 337.2 ms | 76.8 / 399.6 ms | 3.59 s (7) |
| owner clothing boutique | 33 862 | 19.4 ms | 117.0 / 540.4 ms | 69.4 / 349.6 ms | 2.73 s (6) |
| Cabinet Room 1946 | 29 956 | 11.2 ms | 109.4 / 439.9 ms | 69.6 / 353.8 ms | 3.13 s (7) |
Source `evidence_final/bench_ci.json`. Import + starter plan: 14.33 ms (home office), 35.50 ms (Cabinet Room) (`selftest.txt`).

## 8. Limits and what would improve accuracy
* **No metric accuracy from one photo.** Depth depends on the assumed field of view (the boutique layer itself states ±25 %). One user
  measurement (`scale.method = "user_measurement"`) rescales consistently; a second photo raises confidence (Cabinet Room).
* Rectangular rooms only; irregular plans need `wall_segment` pieces. No ceilings.
* Closed asset vocabulary (51 ids) → substitutions; v1.1 candidates: armchair, sofa, fireplace.
* The `photo_view` camera is an estimate; framing comparisons are qualitative.
* The model can still mis-place objects; the honesty fields make that visible but do not prevent it — the creator is expected to drag things
  into place in the Lab (edits are written back with provenance kept).
* NOT RUN: owner multi-photo room; any third-party provider; tape-measure validation.
