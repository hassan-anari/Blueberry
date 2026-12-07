# Blueberry — mandatory agent instructions

Owner-approved development policy, 2026-12-06. Applies to every development, feasibility, remediation and documentation task in this repository. Read these instructions before changing files. Read [Architecture Freeze](docs/freeze/README.md), [Phase 00](docs/phase00/README.md) and [current decisions](docs/phase00/DEVELOPMENT_DECISIONS.md); read the [approved visual direction](docs/design/VISUAL_DIRECTION.md) and [distribution/update contract](docs/design/DISTRIBUTION_AND_UPDATES.md) when working on UI, packaging, versioning or releases; use the task's frozen input revisions and explicit scope. More specific owner instructions govern the assigned task. Never treat a proposal or a feasibility result as release approval.

## Mandatory incremental GitHub checkpoints and recovery

- For a new task, create the assigned branch and open a Draft PR as early as the first source/plan checkpoint. For a continuation task, reuse the existing branch and Draft PR; verify remote HEAD and preserve existing commits. Do not start a parallel replacement branch.
- Commit and push recoverable work immediately, after each meaningful milestone, and at most every 10–15 minutes of active development where tool access permits. Push before expensive builds, dependency compilation, model conversion, benchmarks, long test runs, CI or major refactoring. Do not wait for passing tests or final reports. If a single operation will exceed this interval, checkpoint before starting it.
- Verify each checkpoint on GitHub (remote branch and commit SHA). A local commit is not a remote checkpoint. If push is blocked, report the exact error, preserve a safe patch/source export if available, and resolve publication before accumulating more work.
- Intermediate incomplete commits may use [skip ci] when CI is unnecessary; label them as unverified. This does not waive required checks. Run final required CI on the exact final executable source revision; document any later docs-only commits. Never bypass required checks to merge.
- Keep a durable HANDOFF.md in the assigned documentation directory. At each milestone record the checkpoint identifier (or last verified remote SHA), completed and pending work, exact commands, test outcomes, known failures, frozen inputs, CI/artifact links and exact next action. Use the actual remote SHA in PR metadata or the final handoff message after pushing; do not try to embed a commit's own SHA inside that commit.
- If an iteration, context, account or execution limit approaches, stop expanding scope, commit and push all recoverable changes, verify the remote checkpoint and leave a precise handoff. Do not assume a replacement agent can access a private sandbox. If recovery is impossible, explicitly distinguish reconstructed work from recovered work.
- Exclude credentials, private signing keys, secrets, generated model weights, downloaded dependencies, unnecessary binaries, build folders and private or unlicensed user/reference media. Retain source, lockfiles, reproducible scripts, tests and safe evidence. Use controlled artifacts for large generated outputs and record their hashes.
- Never force-push, discard legitimate commits, modify another agent's owned paths, merge, deploy, purchase resources or change main without explicit owner approval. A Draft PR is a checkpoint, not acceptance.

## Scope, evidence and CI discipline

- Cloud agent → GitHub branch/Draft PR → reproducible CI → owner review → explicit merge approval. The owner cannot rely on a local development build; Windows x64 portable artifacts are required for native GUI feasibility and applicable desktop milestones.
- Use isolated task paths and pinned dependencies. Reuse tested components and shared dependencies; avoid unrelated rewrites and unnecessary optimization loops. Do not implement future features or production infrastructure during feasibility unless expressly assigned.
- Batch related changes, compile inexpensive targets first, cache verified build inputs and avoid redundant expensive CI. Cancel only your own superseded runs; fail fast where safe. Do not weaken tests, silently skip mandatory cases or mark a mock as a live integration.
- Report PASS, FAIL, PARTIAL, BLOCKED and NOT RUN accurately. Distinguish source presence, native execution, synthetic fixtures, live provider calls, Windows CI and physical owner tests. Record exact source SHA, CI run/job URLs, artifact URLs and SHA-256, measurements, limitations and reproducible commands.
- Preserve project data and immutable referenced package versions. Use declarative data-only templates/assets; approved executable modules require a separate trust boundary. Keep credentials and owner media out of public commits and public artifacts. Validate scope, tenant/brand isolation and recovery before claiming production readiness.

## Product boundaries

- Native C99/CUI Windows-first, lightweight core, FA/EN UI, Persian-first V1, offline local processing where possible. Optional engines, models, templates and assets are loaded/downloaded on demand. See the current decision register for selection status and exceptions.
- No automatic new architecture selection, final UI redesign or production feature development from a feasibility result alone. Record decisions and open gates; ask for owner approval before changing approved scope.
