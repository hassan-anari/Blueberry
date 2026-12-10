# PH04-AB-QA03 — Visual acceptance matrix (real integrated Agent UI, connected, candidate `e28d330`)

Source of every capture: the real product shell + real composition + real backend (MockProvider) on the Windows
runner over TLS (QA run 48600853312 job 149346484495; CP1 re-run 48602660197 job 149353091799, the source of the curated copies), rendered by the shell's headless CUI path
(the frame function the Win32 window draws). Not preview fixtures, except the S-series (INT01-O1 deterministic
reproduction, labelled fixture transport). File names: `<group>/<state>_<lang>-<theme>_<w>x<h>[_<scale>].png`;
curated copies in `evidence/screens/`, the full set (152 per run) and `SHA256SUMS-png.txt` in the run artifacts.

Looks: **EL** EN-LTR-Light · **ED** EN-LTR-Dark · **FL** FA-RTL-Light · **FD** FA-RTL-Dark.
Verdicts: PASS · **DEF** defect (finding id) · LOW · NV not verified · — not captured.

## A. Populated states × looks (1600×1000 unless noted)

| State (group) | EL | ED | FL | FD | 1280×720 (4 looks) | Notes |
|---|---|---|---|---|---|---|
| Q1 bidi conversation (Persian/English, numbers, URL, filename, code, ids) | DEF F02 | DEF F02 | DEF F02 | DEF F02 | yes, + 125 % / 150 % ×2 sizes | bytes exact; chrome mirrored; message line order wrong (F02.1-4) |
| Q1b bidi order probe | DEF F02 | DEF F02 | DEF F02 | DEF F02 | yes | last line LTR/left-aligned; after-span order; `B13B19` overlap; `(3 posts` |
| Q2 streaming mid-stream (run RUNNING) | PASS | PASS | PASS | PASS | FD | switching looks during the stream kept the text and the stream |
| Q2 complete, long, scrolled | PASS* | PASS* | PASS* | PASS* | yes | scrollbar visible; *message text subject to F02 |
| Q3 versions 2/2 + device-local note | PASS | PASS | PASS | PASS | yes | selector arrows mirrored in FA |
| Q4 failed after partial, Retry offered | PASS | PASS | PASS | PASS | yes | partial kept; notice + Retry |
| Q4 after Retry (new attempt failed again) | PASS | PASS | PASS | PASS | — | never shown as success |
| Q5 running, Stop offered / stopped (cancelled) | PASS | PASS | PASS | PASS | — | |
| Q6 local action awaiting confirmation | PASS | PASS | PASS | PASS | yes (O3: card header scrolled, buttons visible) | Open primary, Don't open secondary, mirrored |
| Q6 succeeded, "Result recorded by the server" | PASS | PASS | PASS | PASS | — | |
| Q7 refused, "Not available in this build" | PASS | PASS | PASS | PASS | yes | no Open offered |
| Q12 effect_unknown after restart, "May have run…" | PASS | PASS | PASS | PASS | yes | warning badge, no Open |
| Q8 composer multiline draft after 4 look switches | PASS | PASS | PASS | PASS | — | per-line direction; draft byte-identical before/after |
| Q0 refused before sync / after sync / after next send | DEF F01 | DEF F01 | DEF F01 | DEF F01 | — | "Sending…" / «در حال ارسال...» persists |
| S1-S4 deterministic INT01-O1 (fixture transport) | DEF F01 | DEF F01 | DEF F01 | DEF F01 | — | P2 control (existing conversation) correct |
| Q11 conversation menu / tooltip | NV | NV | NV | NV | — | O4: menu locator miss; EN tooltip capture only |

## B. Requirement checklist

| Requirement | Result | Evidence |
|---|---|---|
| Layout mirroring, directional icons | PASS | Q10: search field centre EN 409 ↔ FA 1191 (1600 − 409), composer centre 906 ↔ 694; Back arrow, sidebar collapse chevron, version arrows mirrored in FA captures |
| Persian typography, shaping, alignment, readability | PASS shaping/typography; **DEF** alignment of wrapped Markdown lines (F02.1) | Q1/Q1b |
| Mixed Persian/English bidi text | **DEF** F02 | Q1b |
| Numbers, URLs, filenames, code blocks, ids in RTL | bytes PASS (Q1 tokens exact; code block LTR); visual **DEF** F02.2-4 | Q1, Q1b |
| Composer input, caret, selection, multiline | PASS (EN/FA; visual caret movement in RTL); LOW O1 same-frame ordering | Q8, qa_composer_probe A-I |
| Conversation list, bubbles, version selectors, streaming | PASS (bubble text subject to F02) | Q2, Q3 |
| Confirmation cards, approval controls, refusal, retry, cancellation, effect_unknown | PASS | Q4-Q7, Q12 |
| Menus, dialogs, tooltips | NV connected (O4); preview evidence QA #70 OV-04/06/09 | — |
| Scrollbars | PASS (long transcript scroll) | Q2 complete-long |
| Focus order | PASS: 44 named Tab stops EN and FA, 0 unnamed | Q9 |
| Theme contrast, spacing, clipping, overflow | PASS on inspected captures (no clipping at 1280×720 or 150 %); F02.3 overlap | contact sheets |
| Runtime language/theme switching keeps draft and conversation state | PASS (draft identical, conversation and message count unchanged, stream continued) | Q8, Q2 |
| 1280×720 and 1600×1000 in all four looks | PASS captured (Q1, Q2, Q3, Q4, Q6, Q7, Q12) | §A |
| DPI 100 / 125 / 150 % | renderer scale PASS (Q1 at both sizes, all looks); Windows OS / per-monitor DPI **NV** (hosted runner Hyper-V 1024×768, default DPI) | §A |
| Narrator, physical keyboard, IME, per-monitor DPI | **NV** — owner physical checks | — |

Automated accessibility evidence here: a11y tree names, RTL flags (64 RTL nodes in FA, 0 in EN), focus walk. It is not
a Narrator result.
