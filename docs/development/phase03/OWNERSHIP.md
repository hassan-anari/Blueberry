# Phase 03 — path ownership

Status: **P03-BOOTSTRAP**. Same rules as `docs/development/phase02/OWNERSHIP.md` (most specific glob wins; unmatched
paths are A-owned until assigned; frozen inputs stay read-only). Phase 02 path map carries over; the rows below add or
change Phase 03 paths.

| Glob | Owner | Notes |
|---|---|---|
| `CMakeLists.txt`, `cmake/**`, `CMakePresets.json` | A | shared root build — changes only via A-owned CR |
| `.github/workflows/phase03-*.yml` | A | native CI; backend workflows coordinated with F |
| `include/bbf/**` | A | shared public ABI (contract 1.3.0 → additive Phase 03 minors) |
| `include/bbf/bbf_api.h` | A | PH03-CR-001 (adopted from `contracts/v1/native/bbf_api_client_v1.h`) |
| `src/core/**`, `src/platform/**`, `src/app/**`, `src/net/**` | A | core, platform, network/API client, composition |
| `tests/core/**`, `tests/contract/**`, `tests/net/**`, `tests/fixtures/test_module/**`, `tests/fixtures/net/**` | A | |
| `tools/ci/**` | A | |
| `docs/development/phase03/*.md`, `docs/development/phase03/contracts/**`, `.../agents/A-CORE/**` | A | |
| `src/ui/**`, `assets/ui/**`, `assets/i18n/**`, `tests/ui/**`, `.../agents/B-UI/**` | B | native UI, assets, localization |
| `src/storage/**`, `src/storage/migrations/**`, `tests/storage/**`, `.../agents/C-STORAGE/**` | C | incl. m0005+ |
| `src/packages/**`, `src/update/**`, `packaging/**`, `tests/packages/**`, `.../agents/D-PACKAGES/**` | D | incl. N-12 pm owner |
| `server/**`, `contracts/**`, `.github/workflows/server-*.yml`, `.../agents/F-SERVER/**` | F | backend and wire contracts |
| `tests/acceptance/**`, `docs/development/phase03/qa/**`, `.../agents/E-QA/**` | E | independent QA |
| `engines/**` | — | not opened in this phase task (Phase 05/06) |

Shared ABI rule: C and D may submit proposed declarations and implementation requirements as `[PH03][REQ]`; A owns the
resulting header change. `contracts/**` stays F-owned: A adopts `bbf_api_client_v1.h` by copying it into `include/bbf`
under a CR, never by editing the contract fixture.
