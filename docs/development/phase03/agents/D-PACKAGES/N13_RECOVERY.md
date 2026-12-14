# N-13 — existing-profile Packages `BBF_E_FORMAT`: classification, reproduction status and recovery

Owner: D-PACKAGES. Source of the finding: G3 final acceptance N-13 and the disposition register §4 (owner manual
evidence on `b9f91f3`: existing engineering profile → Packages `BBF_E_FORMAT`, Update `BBF_E_UNAVAILABLE`; fresh profile
→ every service `BBF_OK`).

## 1. Reproduction status (exact)

| Item | Status |
|---|---|
| Owner's actual profile | **NOT REPRODUCED — evidence unavailable.** No file from the owner's `packages\` folder, update state or log was available to D. Nothing below claims the owner's failure was reproduced. |
| Classes that produce exactly "Packages `BBF_E_FORMAT` + Update unavailable" | **Reproduced with synthetic fixtures** (`test_pkg_n13`, real storage backend), see §2 |
| Primary candidate | **Phase 01 unified-foundation prototype `packages.db`** — reproduced from the prototype's exact schema text: `bbf_pkg_open` → `BBF_E_FORMAT` "packages.db is not a Blueberry package registry" (storage `migrate()`, user_version 0 with tables). Consistent with "engineering profile works only fresh"; **unconfirmed** until the owner report (§4) shows `classification: foreign_prototype`. |

Why it is the primary candidate: the prototype (`spikes/unified_foundation`, commit `841f03f`, PR #9 head `e078bf7`)
resolves its data root exactly like Phase 02+ (`%LOCALAPPDATA%\Blueberry`, sub-roots `user packages shared cache temp logs
backups` — `bbf_util.c` vs `src/platform/bbf_fs.c`) and opens `<root>\packages\packages.db` with its own SQLite schema
(`meta, installed, active, pins, txlog`, `user_version` never set). The interim-JSON Phase 02 builds never touch
`packages.db`, so such a file survives until the first build with real storage (`68d1314`+) refuses it. Every Phase
02 registry format (interim `registry.json`/`journal.json`, `packages.db` schema 1, 2, 3) is verified to open; the
schema-step SQL text (whose SHA-256 is checked at every open) is byte-identical across `c6b979c`, `68d1314`, `707ef64`
and the baseline, so a checksum mismatch cannot come from an earlier Phase 02 build.

## 2. Classification of every startup `BBF_E_FORMAT` (actual code paths)

| Class | Artifact and cause (code) | Status at `bbf_pkg_open` (real storage) | Fixture | Result |
|---|---|---|---|---|
| foreign_prototype | `packages.db` from the Phase 01 prototype (storage `migrate`: v0 + tables) | `BBF_E_FORMAT` | exact schema `n13/spike_r1e_packages_schema.sql` | reproduced |
| older_supported | `packages.db` schema 1 (`c6b979c`) / schema 2 (`68d1314`) | `BBF_OK` (migrated after verified backup) | exact `n13/pkgreg_schema{1,2}_*.sql` | opens |
| older_supported | interim `registry.json` + non-empty `journal.json` array (D `cc866e8`..`52d9d2b`) | `BBF_OK` (journal recovered, imported once) | shape written by those commits | opens |
| newer_unsupported | `packages.db` user_version > 3 | `BBF_E_INCOMPATIBLE` (quarantine, never FORMAT) | synthetic | refused untouched |
| corrupt | `packages.db` not SQLite | `BBF_E_FORMAT` (storage configure) | synthetic | untouched |
| corrupt | `registry.json` not a JSON object, import not yet decided | `BBF_E_FORMAT` (storage import) | synthetic torn write | untouched |
| corrupt | `journal.json` not an array | `BBF_E_FORMAT` (D, write-ahead log never discarded) | synthetic | untouched |
| incomplete | `packages.db` truncated (size not whole pages) / `-wal` without db | error, never reset | synthetic | untouched |
| unknown | SQLite v0 with unrelated tables | `BBF_E_FORMAT` | synthetic | untouched |
| stale_binding | `update-state.json` restore step without `packages_root` (D `b9d824b` format) | composition quarantines the registry; Packages shows the updater's `BBF_E_FORMAT` | shape written by `b9d824b` | plan kept, clear message |
| stale_binding | update state not an object | same (quarantine, `BBF_E_FORMAT`) | — | diagnosis only |

Composition note (A, `src/app/bbf_app.c`): Packages shows `e.code` of `bbf_pkg_open`, or, in a quarantined run, the
status of `bbf_update_resume_restore`; Update is `BBF_E_UNAVAILABLE` whenever there is no package manager. Both paths
match the owner's observation, which is why `update-state.json` is part of the diagnosis.

## 3. What changed (D-owned code only)

- `src/packages/pkg_diagnose.c`: read-only classification from file contents (SQLite header and page-1 schema text read
  as bytes; never through SQLite; nothing written, locked or deleted). A failed `bbf_pkg_open` appends
  `[registry: <class> in <artifact>; existing files left untouched]` to the error message and logs the full diagnosis
  JSON (`bbf_log`, domain `pkg`), so the startup report and the log name the cause.
- Explicit set-aside (`bbf_pkg__set_aside_registry`, proposed public as CR-D1): only for `foreign_prototype`, `corrupt`,
  `unknown`; the caller must confirm the class the user was shown; refused while a manager is open on the root; the
  blocking files are **renamed** into `packages\recovered\<ms>-<class>\` beside `RECOVERY.json` (names, sizes, SHA-256,
  full diagnosis), never deleted; a failed rename rolls back the earlier ones; supported/newer registries are never
  moved; installed payloads in `store\` are not touched. The next open then behaves like a fresh profile.
- `src/update/bbf_update.c`: the pre-v1.3.0 restore step and unknown step kinds now say what they are; the plan is kept
  unchanged (fail closed). No automatic repair: the build cannot know which packages root an old step meant.
- Not changed: storage (C), composition and UI. No automatic reset, migration of prototype data, or deletion exists.

## 4. Owner-side diagnostic procedure (needed to confirm the actual profile)

1. Close every Blueberry window.
2. Run the read-only script (Windows PowerShell 5.1+ or PowerShell 7):
   `powershell -ExecutionPolicy Bypass -File docs\development\phase03\agents\D-PACKAGES\n13_profile_diagnose.ps1`
   (portable build: add `-ProfileRoot "<exe folder>\BlueberryData"`; add `-AppRoot "<install folder>"` to include the
   updater state). It writes `blueberry-n13-report-<time>.json` to the Desktop and prints the classification.
3. Send that JSON. It holds names, sizes, hashes, SQLite header fields, the classification and matching log lines —
   no file contents, no media, no credentials.

Decision table for the owner:

| Classification | Meaning | Action |
|---|---|---|
| `foreign_prototype` | prototype data, no compatibility promise | keep it (Packages stays unavailable on this profile), or set it aside: with Blueberry closed, rename `packages\packages.db` (and `-wal`/`-shm` if present) into a new folder `packages\recovered\manual-<date>\`. Never delete. Once CR-D1 is adopted this is one confirmed action in the app. |
| `corrupt` / `unknown` | damaged or foreign registry | restore `packages.db` from a backup if available; otherwise set aside as above (also `registry.json`/`journal.json` when they are the named artifact) |
| `incomplete` | interrupted copy/move | restore the missing file; otherwise set aside manually |
| `newer_unsupported` | written by a newer build | run that build; never modified here |
| `stale_binding` | pending updater restore / old plan | send the report; do not edit `update-state.json` by hand |
| `older_supported` / `current` / `fresh` | not the cause | send the report and the startup `--status` output; the cause is elsewhere (N-13 stays open) |

Script validation: executed with PowerShell 7.4.6 (Linux arm64, sandbox) on synthetic profiles — foreign prototype,
corrupt `registry.json`, pre-v1.3.0 restore plan, schema-1 registry — classifications identical to `test_pkg_n13`.
Windows PowerShell 5.1 execution: NOT RUN.
