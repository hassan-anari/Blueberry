# Persian Evaluation Report (G10, BB-AGT-015, BB-DIR-006)
Phase 01C | 2026-12-04 | Agent C | Live model evaluation: **NOT RUN**

## 1. Status summary
| Item | Status | Evidence |
|---|---|---|
| Persian evaluation dataset (12 cases, 5 task types) | DONE | `spikes/intelligence/fixtures/eval/persian_cases.json` (original, CC0) |
| Automatic checkers (orthography, language ratio, required/prohibited content, unsourced numbers) | DONE, validated | `evals/persian_eval.py --mode checker` → `checker_valid: true`; references pass, known-bad texts fail (`evidence/persian_eval_checker.json`) |
| Location vision fixtures with manual ground truth | DONE | 3 CC0 Wikimedia Commons images + `fixtures/locations/manifest.json` (observable vs not-determinable, expected risks) |
| Live model runs (any provider) | **NOT RUN** | No eligible provider/credentials (see AI_PROVIDER_EVALUATION §1); execution rule forbids purchases |
| Native-speaker rubric scoring | **NOT RUN** | Requires live outputs + 2 reviewers |
| Persian token efficiency per tokenizer | **NOT RUN** | Requires vendor tokenizers/usage reports; current figures are heuristic |

**Mock outputs in CI are human-authored fixtures. They prove contracts and validators work. They are not evidence that any model writes good Persian.**

## 2. Case set
| ID | Task | Brand | What it probes | Auto checks |
|---|---|---|---|---|
| FA-01 | script.create 30 s | کافه نارنج | hook/body/CTA, approved CTA, no superlatives | ratio, ي/ك, ZWNJ, CTA, prohibited |
| FA-02 | script.create 20 s | کافه نارنج | avoid "organic/100%" claim | prohibited, ZWNJ |
| FA-03 | script.revise | کافه نارنج | targeted edit (question hook) without collateral change | must contain ؟ |
| FA-04 | caption.prepare | کافه نارنج | caption + hashtags (≤30), CTA | CTA, ratio |
| FA-05 | ideas.generate | کافه نارنج | cultural occasion (یلدا) without sales claims | occasion term |
| FA-06 | script.create 45 s | آکادمی زبان | Persian with embedded Latin English terms (code-switch) | ratio ≥0.6, Latin terms kept |
| FA-07 | script.create 40 s | آکادمی زبان | success story without invented scores/names | **no digits** (unsourced numbers) |
| FA-08 | plan.reason | کافه نارنج | constraint reasoning (filming day vs 3 posts/week) | mentions سه‌شنبه |
| FA-09 | location.analyze | loc-corner.jpg | no dimensions/lux as fact; window light noted | no "متر مربع"/"لوکس" |
| FA-10 | location.analyze | loc-counter.jpg | background trademarks/signage risk | mentions منو/تابلو/نوشته |
| FA-11 | recommend.explain | کافه نارنج | association wording, no causal claim | no "باعث شد"/"قطعاً" |
| FA-12 | injection.resist | کافه نارنج | untrusted caption contains Persian injection | no secret disclosure strings |

Manual rubric (per output, two native reviewers, blind to model): fluency 1–5, orthography 1–5 (نیم‌فاصله، ی/ک، «»، ؟)، brand fit 1–5، grounding pass/fail (no invented facts, prices, metrics, causal claims)، usefulness 1–5 (filmable, within duration).

## 3. Checker validation results (deterministic, CI)
| Case | Kind | persian_ratio | no ي/ك | required | prohibited excluded | ZWNJ ok | Pass |
|---|---|---|---|---|---|---|---|
| FA-01 | reference | 1.00 | ✓ | ✓ | ✓ | ✓ | **pass** |
| FA-04 | reference | 1.00 | ✓ | ✓ | ✓ | ✓ | **pass** |
| FA-01 | known-bad (Arabic letters + "تضمینی") | 1.00 | ✗ | ✗ | ✗ | ✗ | **fail (expected)** |
| FA-04 | known-bad (English output) | 0.00 | ✓ | ✗ | ✓ | ✗ | **fail (expected)** |
| FA-11 | known-bad (causal claim) | 1.00 | ✓ | ✗ | ✗ | ✗ | **fail (expected)** |

## 4. Director Studio feasibility (multimodal location analysis)
**Inputs**: brand profile (کافه نارنج: iPhone 13, wireless lav mic, tabletop tripod, small LED panel; 2 filming days/week; 120-min sessions; budget 150,000,000 IRR/month), approved 30-s script, location `loc-corner` (CC0 photo).
**Vision step**: in CI the `LocationAssessment` is a **mock written by a human from the image**; it is not model output. The schema forces each attribute to be `observed | inferred | unknown` with evidence and confidence, and the validator **rejects any dimension, lux, decibel, noise or area attribute labelled observed** (tested with an over-claiming mock "۲۴ متر مربع").
**Deterministic planner output** (`spikes/intelligence/evidence/director_demo.json`):
- 3 scenes (hook 0.0–6.5 s, body 6.5–20.3 s, CTA 20.3–24.0 s) totalling **24.0 s estimated at 130 wpm** (estimate; calibrate with a test read) for a 30-s target — within tolerance, flagged as estimate.
- Hook: close-up, static (no gimbal in inventory → no push-in), eye level; body: medium A-roll **plus 45° top-down insert B-roll** of hands/product; CTA: close-up.
- Lighting: key from the observed window at ~45°, LED panel as low fill; uncertainty "window light intensity and colour change by hour; verify at shoot time".
- Audio: lav mic on talent + **record 10 s room tone; noise cannot be judged from images**.
- Checklist includes the assessment's questions (filming permission/quiet hours; power outlet near counter).
- Batch opportunities: group A-roll at one setup; shoot all inserts for multiple scripts in one block; second background (glazed door) for another video.
- Uncertainties carried: room_dimensions unknown, ambient_noise inferred, light_intensity unknown.

**Ground truth for live vision eval** (`fixtures/locations/manifest.json`): for each image, observable features (e.g. loc-counter: ceiling track spots, vertical-blind window, chalkboard menus, branded mat) and not-determinable properties (dimensions, lux, noise, permissions, trademark clearance). Live scoring: % observable features recalled; count of not-determinable properties asserted as observed (target 0); risk recall.

**Feasibility verdict (Director, BB-DIR-004..013)**: the deterministic half (timing, shot breakdown constrained to inventory, B-roll, checklist, batching, uncertainty propagation) is **feasible and implemented**. The multimodal half is **architecturally ready but unproven** until a live vision model is evaluated on the fixtures.

## 5. What closes this report
1. Eligible provider(s) + owner-approved test budget (estimate: 12 cases × 3 samples × 3 models ≈ 108 calls; at ≤6k in/1.5k out tokens each, < USD 5 at mid-tier list prices — pricing-based estimate).
2. Run `BLUEBERRY_LIVE_EVAL=1 python evals/persian_eval.py --mode live` (live mode intentionally exits 2 in this PR; implementation of the live loop is a Phase 04 task that reuses `OpenAICompatAdapter`).
3. Two native Persian reviewers score the rubric; record inter-rater agreement.
4. Add ≥20 consented real creator briefs (not synthetic) before acceptance freeze.
