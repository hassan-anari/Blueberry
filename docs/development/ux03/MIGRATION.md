# BB-UX03 — consumer migration instructions

Applies to every branch that consumes the shared UI kit / shell from `phase03/integration` after BB-UX03 is integrated.
All three corrections are **source-compatible**: nothing a consumer calls today changes signature, and no consumer has to
change to keep working. No contract, route, saved-state, engine or design-token change.

## 1. Shared navigation sidebar — keyboard reveal (`src/ui/bb_shell.c`)

**What changed.** A sidebar row that receives *keyboard* focus (Tab / Shift+Tab, focus ring visible) is scrolled into the
`sidebar-nav` viewport with a 4 px margin, once per focus change. At 1280×720 this brings Packages and Settings into view
(before: rows at y = 711–751 / 753–793 under a viewport ending at 615 (expanded) or 656 (rail)).

**Unchanged.** Pointer focus (a click) never scrolls; a wheel scroll after the reveal is not pulled back; the expanded
sidebar, the collapsed rail (`ui.sidebar_collapsed`) and the automatic focused-editor rail (DIR-03 / SUB-02 below 1600 px)
behave as before; `ui.sidebar_collapsed` is never written by the reveal. Sidebar ids (`sidebar`, `sidebar-nav`,
`nav-<key>`) are unchanged; the list column inside the scroll now carries the id `sidebar-nav-list` (layout unchanged).

**Consumer action.** None. Feature pages need no code. Media's page-local reveal (`bb_media_content_after`, MEDIA-02
content only) is independent and stays. Harnesses that recorded I05-F1 / PH07-PUB-QA01 ("Packages/Settings below the
fold") may now assert the rows are in view; Media's `sidebar_view` geometry stays valid.

## 2. Capability notice / region accessibility (`bb_capability_notice`, `bb_region_unavailable`)

**What changed (L-1).** `bb_capability_notice` no longer annotates "the previous component" (`bb_a11y(sh, 0, …)`). Its
outer box (`notice`, inside the caller's id) is its own accessible element:
- no action and no Details → role **Text** (UIA `Text`), Name = title, Value = the sentence;
- with an action or a Details disclosure → role **Group** (UIA `Group`), Name = title; the action button and Details
  remain separate, focusable children with their own names.

`bb_region_unavailable` had the same defect through the notice it embeds (it renamed the control drawn before the region,
or nothing). Its frame is now a named **Group** (Name = the region title) that contains the notice element. Layout and
pixels are unchanged (an id on an existing box adds no layout node).

**Consumer action.** None required. Existing workarounds stay valid and harmless:
- Director `ds_notice` (`src/ui/bb_shell_director.c`, PR #86): the 1×1 id'd anchor canvas drawn before each notice no
  longer receives any annotation; unannotated, unfocusable and textless, it is not in the UIA tree.

**When a workaround may be removed (safe-removal conditions).** Remove `ds_notice`'s anchor (call `bb_capability_notice`
directly) only when **all** hold on the owner's branch:
1. the branch contains the BB-UX03 kit change (merge-base includes the UX03 integration commit);
2. the owner's UIA walk of the affected screens (DIR-03: header Save, GPU notice, light note, demoted / protected /
   approved notices; asset-library region) shows each preceding control with its own name and each notice as its own
   Text/Group element named by its title (`named == focusable` still holds);
3. the owner accepts the 1 px + one gap layout shift that removing the anchor causes (the anchor is 1×1 px in a column
   with a gap) — or keeps the anchor; keeping it costs nothing.
Until then: keep the anchor. BB-UX03 does not edit Director or Subtitle files.

Owners who added their own anchors or id'd wrappers before notices (none found on Publishing #120, Analytics #123,
Discovery #121, Media #117/#101 at the time of writing) follow the same conditions.

## 3. Portrait thumbnail — explicit uncropped 9:16 (`bb_thumb_tile`)

**What changed (L-2).** Two fields appended to `bb_thumb` (zero = previous behaviour):

```c
bb_thumb t = { .kind = BB_THUMB_SCENE, .aspect = BB_ASPECT_9_16, .title = name, .width = 200,
               .frame = BB_THUMB_FRAME_FULL_9_16,          /* the whole 9:16 frame, never cropped */
               .frame_height = 184.0f * 1.2f };            /* optional: fixed box height so rows align */
```
- `frame = BB_THUMB_FRAME_DEFAULT` (0): unchanged — a 9:16 frame is clamped to 1.2:1 (cropped).
- `frame = BB_THUMB_FRAME_FULL_9_16`, `frame_height = 0`: frame is tile-inner-width × 16/9 (uncropped).
- `frame = BB_THUMB_FRAME_FULL_9_16`, `frame_height > 0`: the box is that tall; the 9:16 image area is centred in it
  (letterboxed on the neutral surface), never wider than the tile. Use the height of the other tiles in the row
  (`bb_thumb_frame_geom(&default_tile).box_h`) to keep rows even.
- Other aspects ignore the option. `bb_thumb_frame_geom(&t)` returns the box and image size a tile will draw.
- The poster texture should be the 9:16 render itself; it is drawn at the image size, uncropped.

**Consumer action.** Optional adoption by the owners, in their own branches:
- Director (#86): its own uncropped 9:16 shot-strip card may be replaced by `bb_thumb_tile` with `FULL_9_16` when the owner
  chooses (shot name as `title`, FOV / aspect as `subtitle`). Not changed by BB-UX03.
- Subtitle (#93): template samples already use `bb_template_tile` (always 9:16, uncropped); project thumbnails may use
  `FULL_9_16`. Not changed by BB-UX03.
Positional (non-designated) initializers of `bb_thumb` keep compiling (fields are appended at the end).
