# PH09-REL-I01 controlled release fixtures

CONTROLLED ENGINEERING FIXTURES — not a publication, not a release, unsigned.

- `github-releases.sample.json`: the GitHub REST "list releases" shape the core updater (`src/update/bbf_update.c`)
  reads, with the stable-channel cases it must ignore (draft, pre-release, non-SemVer tag). Asset URLs point at the
  loopback fixture host `http://127.0.0.1/repo` used by `tests/packages` (never github.com, never live).
- CI (`.github/workflows/phase09-release.yml`) regenerates the same shape for the REAL built N and N+1 bundles with
  `tools/release/bbrel.py fixture` and uploads it as the separate artifact `blueberry-ph09-release-fixture-*`:
  `releases.json`, `v<ver>/blueberry-update-windows-x64.json` (update-manifest.v1, exact bytes the installer
  verified) and `v<ver>/Blueberry-core-windows-x64-<ver>.zip` (update payload). The `.sig` asset is listed but NOT
  produced: production trust roots are empty (trust-policy.md, PH02-DEC-009); signing is an open release gate.
- Live GitHub Releases discovery, publication and signing are owner/release gates (DISTRIBUTION_AND_UPDATES D03/D04,
  G11/G13), not part of this fixture.
