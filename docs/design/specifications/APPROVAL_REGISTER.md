# Owner approval register

Source of truth: [../APPROVAL_REGISTER.json](../APPROVAL_REGISTER.json). Reviewed baseline `5b59797f22ae0556ffb1362d8235f1b29aa5b206`; 2026-12-07 — Batches 00–10 reviewed by owner.

- Only the owner approves. Agents never change a status to approved.
- Approved images are kept byte-identical; a fix to an approved screen is rendered separately for targeted re-review.
- The 2026-12-07 pilots (HOME-01, DIR-03, SUB-02) are historical references, superseded by corrected proposals.

| Count | |
|---|---|
| Owner-approved desktop layouts | 42 |
| Owner-approved shared overlay families | 11 |
| Owner-approved component library references | 2 |
| Corrected desktop layouts pending owner re-review | 4 |
| Visually acceptable external surfaces, deferred | 4 |
| Approved surfaces with a QA fix awaiting targeted re-review | 8 |

| Surface | Status | Note |
|---|---|---|
| AUTH-01 | Owner-approved |  |
| AUTH-02 | Owner-approved |  |
| AUTH-03 | Owner-approved |  |
| AUTH-04 | Owner-approved |  |
| HOME-01 | **Corrected — pending owner re-review** | Pilot superseded; redesigned in canonical system |
| PLAN-01 | Owner-approved | targeted re-review: undo toast was off-screen in Persian (RTL transform); recentred in all variants |
| PLAN-02 | Owner-approved |  |
| PLAN-03 | Owner-approved |  |
| PLAN-04 | Owner-approved | targeted re-review: Persian hook in details now right-aligned (dir=auto) — source/render drift in the approved PNG |
| PLAN-05 | Owner-approved |  |
| BRAND-01 | Owner-approved |  |
| BRAND-02 | Owner-approved |  |
| BRAND-03 | Owner-approved |  |
| BRAND-04 | Owner-approved |  |
| DISC-01 | Owner-approved |  |
| DISC-02 | Owner-approved |  |
| DISC-03 | Owner-approved |  |
| AGENT-01 | Owner-approved | targeted re-review: progress bar inside list item was collapsed (now visible) |
| DIR-01 | Owner-approved |  |
| DIR-02 | Owner-approved |  |
| DIR-03 | **Corrected — pending owner re-review** | Pilot superseded; redesigned in canonical system |
| DIR-04 | Owner-approved |  |
| DIR-05 | Owner-approved |  |
| MEDIA-01 | Owner-approved |  |
| MEDIA-02 | Owner-approved |  |
| SUB-01 | Owner-approved |  |
| SUB-02 | **Corrected — pending owner re-review** | Pilot superseded; redesigned in canonical system |
| SUB-03 | Owner-approved |  |
| SUB-04 | Owner-approved |  |
| SOC-01 | Owner-approved |  |
| SOC-02 | Owner-approved |  |
| SOC-03 | **Corrected — pending owner re-review** | SOC-03 rejected (broken layout) — repaired |
| AUTO-01 | Owner-approved |  |
| AUTO-02 | Owner-approved | targeted re-review: condition select overflowed the inspector (now truncates with ellipsis); EN Dark + EN Light |
| AUTO-03 | Owner-approved | targeted re-review: DM preview image now honours its 180 px box (was cropped by an inline .thumb) |
| AUTO-04 | Owner-approved |  |
| AUTO-05 | Owner-approved |  |
| INBOX-01 | Owner-approved |  |
| ANL-01 | Owner-approved |  |
| ANL-02 | Owner-approved |  |
| ANL-03 | Owner-approved |  |
| SET-01 | Owner-approved | targeted re-review: content-language select overflowed the left column (now contained) |
| SET-02 | Owner-approved |  |
| SET-03 | Owner-approved |  |
| SET-04 | Owner-approved |  |
| SET-05 | Owner-approved |  |
| OV-01 | Owner-approved | targeted re-review: undo toast recentred (shared with PLAN-01 host) |
| OV-02 | Owner-approved | targeted re-review: undo toast recentred (shared with PLAN-01 host) |
| OV-03 | Owner-approved |  |
| OV-04 | Owner-approved |  |
| OV-05 | Owner-approved |  |
| OV-06 | Owner-approved |  |
| OV-07 | Owner-approved |  |
| OV-08 | Owner-approved |  |
| OV-09 | Owner-approved |  |
| OV-10 | Owner-approved |  |
| OV-11 | Owner-approved |  |
| LIB-01-Dark | Owner-approved |  |
| LIB-01-Light | Owner-approved |  |
| WEB-01 | Visually acceptable — deferred | implementation and website development deferred |
| WEB-02 | Visually acceptable — deferred | implementation and website development deferred |
| OPS-01 | Visually acceptable — deferred | implementation and website development deferred |
| OPS-02 | Visually acceptable — deferred | implementation and website development deferred |
