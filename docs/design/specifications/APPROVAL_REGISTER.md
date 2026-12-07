# Owner approval register

Source of truth: [../APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json). First owner review: `5b59797f22ae0556ffb1362d8235f1b29aa5b206`, 2026-12-07 — Batches 00–10 reviewed by owner. Final: 2026-12-08 — owner approved the final design outcome (recovery/closure task): the four corrected layouts (HOME-01, DIR-03, SUB-02, SOC-03) and the eight targeted regression corrections. Design frozen at the closure revision recorded in docs/design/HANDOFF.md.

- Only the owner approves. Agents never change a status to approved without an explicit owner instruction (the 2026-12-08 closure statuses were set on the owner's written approval).
- Canonical images are rendered from the canonical prototype source (prototype/) and must stay synchronized with it; superseded revisions remain reachable through Git history.
- The 2026-12-07 pilots (HOME-01, DIR-03, SUB-02) and the rejected SOC-03 render are historical references only (layouts/history/).
- Design approval is not implementation acceptance.

| Count | |
|---|---|
| Owner-approved desktop layouts | 46 |
| Owner-approved shared overlay families | 11 |
| Owner-approved component library references | 2 |
| Visually acceptable external surfaces, deferred | 4 |
| **Base design references** | 63 |
| Approved regression corrections (promoted) | 8 |

| Surface | Status | Note |
|---|---|---|
| AUTH-01 | Owner-approved | approved 2026-12-07 |
| AUTH-02 | Owner-approved | approved 2026-12-07 |
| AUTH-03 | Owner-approved | approved 2026-12-07 |
| AUTH-04 | Owner-approved | approved 2026-12-07 |
| HOME-01 | Owner-approved | approved 2026-12-08 · 2026-12-07 pilot superseded → redesigned in canonical system |
| PLAN-01 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: undo toast was off-screen in Persian (RTL transform); recentred in all variants |
| PLAN-02 | Owner-approved | approved 2026-12-07 |
| PLAN-03 | Owner-approved | approved 2026-12-07 |
| PLAN-04 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: Persian hook in details now right-aligned (dir=auto) — source/render drift in the approved PNG |
| PLAN-05 | Owner-approved | approved 2026-12-07 |
| BRAND-01 | Owner-approved | approved 2026-12-07 |
| BRAND-02 | Owner-approved | approved 2026-12-07 |
| BRAND-03 | Owner-approved | approved 2026-12-07 |
| BRAND-04 | Owner-approved | approved 2026-12-07 |
| DISC-01 | Owner-approved | approved 2026-12-07 |
| DISC-02 | Owner-approved | approved 2026-12-07 |
| DISC-03 | Owner-approved | approved 2026-12-07 |
| AGENT-01 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: progress bar inside list item was collapsed (now visible) |
| DIR-01 | Owner-approved | approved 2026-12-07 |
| DIR-02 | Owner-approved | approved 2026-12-07 |
| DIR-03 | Owner-approved | approved 2026-12-08 · 2026-12-07 pilot superseded → redesigned in canonical system |
| DIR-04 | Owner-approved | approved 2026-12-07 |
| DIR-05 | Owner-approved | approved 2026-12-07 |
| MEDIA-01 | Owner-approved | approved 2026-12-07 |
| MEDIA-02 | Owner-approved | approved 2026-12-07 |
| SUB-01 | Owner-approved | approved 2026-12-07 |
| SUB-02 | Owner-approved | approved 2026-12-08 · 2026-12-07 pilot superseded → redesigned in canonical system |
| SUB-03 | Owner-approved | approved 2026-12-07 |
| SUB-04 | Owner-approved | approved 2026-12-07 |
| SOC-01 | Owner-approved | approved 2026-12-07 |
| SOC-02 | Owner-approved | approved 2026-12-07 |
| SOC-03 | Owner-approved | approved 2026-12-08 · rejected render 5b59797 → repaired |
| AUTO-01 | Owner-approved | approved 2026-12-07 |
| AUTO-02 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: condition select overflowed the inspector (now truncates with ellipsis); EN Dark + EN Light |
| AUTO-03 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: DM preview image now honours its 180 px box (was cropped by an inline .thumb) |
| AUTO-04 | Owner-approved | approved 2026-12-07 |
| AUTO-05 | Owner-approved | approved 2026-12-07 |
| INBOX-01 | Owner-approved | approved 2026-12-07 |
| ANL-01 | Owner-approved | approved 2026-12-07 |
| ANL-02 | Owner-approved | approved 2026-12-07 |
| ANL-03 | Owner-approved | approved 2026-12-07 |
| SET-01 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: content-language select overflowed the left column (now contained) |
| SET-02 | Owner-approved | approved 2026-12-07 |
| SET-03 | Owner-approved | approved 2026-12-07 |
| SET-04 | Owner-approved | approved 2026-12-07 |
| SET-05 | Owner-approved | approved 2026-12-07 |
| OV-01 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: undo toast recentred (shared with PLAN-01 host) |
| OV-02 | Owner-approved | approved 2026-12-07 · regression correction approved 2026-12-08: undo toast recentred (shared with PLAN-01 host) |
| OV-03 | Owner-approved | approved 2026-12-07 |
| OV-04 | Owner-approved | approved 2026-12-07 |
| OV-05 | Owner-approved | approved 2026-12-07 |
| OV-06 | Owner-approved | approved 2026-12-07 |
| OV-07 | Owner-approved | approved 2026-12-07 |
| OV-08 | Owner-approved | approved 2026-12-07 |
| OV-09 | Owner-approved | approved 2026-12-07 |
| OV-10 | Owner-approved | approved 2026-12-07 |
| OV-11 | Owner-approved | approved 2026-12-07 |
| LIB-01-Dark | Owner-approved | approved 2026-12-07 |
| LIB-01-Light | Owner-approved | approved 2026-12-07 |
| WEB-01 | Visually acceptable — deferred | implementation and website development deferred |
| WEB-02 | Visually acceptable — deferred | implementation and website development deferred |
| OPS-01 | Visually acceptable — deferred | implementation and website development deferred |
| OPS-02 | Visually acceptable — deferred | implementation and website development deferred |
