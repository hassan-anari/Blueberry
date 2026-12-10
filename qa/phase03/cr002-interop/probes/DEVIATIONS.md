# Deviations from probes/PROTOCOL.md (recorded; PROTOCOL.md not edited)

1. Run 48506881223: the Linux x64 job ran as declared (fixed once, pre-fix once; results in `results/linux-x64/`).
   The Windows job stopped in its PowerShell preparation step (`git -C cand archive -o scratch.zip` wrote the archive
   inside `cand/`, so `Expand-Archive scratch.zip` found nothing) — before any build and before any probe execution.
   The corrected job is executed once on a commit marked `[qa-followup:close-wait-windows]`; only that job runs on it.
   The Linux results are not repeated.
