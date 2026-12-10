# Evidence — BB-UX01

## compare/
Same-viewport side-by-side: approved reference (left, `docs/design/layouts/…`) vs actual product capture (right).
Each image header names the files and the capture backend:
- `win32` — real Windows window captured by the product's own Win32 self-test / window suites on GitHub-hosted Windows runners.
- `headless` — software render without a window. Used only where no real-window capture exists; a limitation, not equivalent evidence.

Images are downscaled to 960×600 per side (JPEG q82) to keep the branch small. Full-resolution originals are in the
Actions artifacts listed in `PROVENANCE.tsv` (artifact retention applies).

## annotated/
Actual capture at full resolution with numbered deviation boxes (red = DESIGN-BLOCKER, orange = HIGH, blue = MEDIUM/LOW)
and the deviation list on the right. Box positions are approximate region markers.

## Reproduce
`mkcmp.sh` and `annot.py` + `annot.json` regenerate both sets from the unzipped artifacts.
