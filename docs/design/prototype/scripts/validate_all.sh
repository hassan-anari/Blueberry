#!/bin/sh
# Full design-closure validation (design prototype only; not native CUI validation). Run from docs/design/prototype.
# Requires Node >= 18 and Playwright 1.48.0 + Chromium (python3 -m playwright install chromium). Exit 1 on any failure.
set -e
mkdir -p out/qa
node build.mjs --all-variants                                   # 254 pages (every surface x EN/FA x Dark/Light + min-size)
python3 scripts/qa_geometry.py --out out/qa/geometry.json        # A. geometry/layout (252 pages; libraries excluded)
python3 scripts/qa_contrast.py --out out/qa/contrast.json        # B. contrast (254 pages)
node build.mjs                                                  # default build = canonical set (110 pages)
python3 scripts/qa_routes.py --out out/qa/routes.json            # C. routing contract
python3 ../navigation/routes.py                                 #    regenerate matrix + sidebar check
node scripts/gen_docs.mjs                                       #    regenerate galleries/specs/traceability
python3 scripts/qa_requirements.py --out out/qa/requirements.json # E. requirements & traceability
python3 scripts/qa_links.py --out out/qa/links.json              # D. assets & internal links
rm -rf out/qa/render && python3 scripts/render.py --all --outroot out/qa/render
python3 scripts/qa_sync.py --render out/qa/render --out out/qa/sync.json   # F. canonical PNG == fresh render of this source
echo "ALL DESIGN VALIDATION PASSED"
