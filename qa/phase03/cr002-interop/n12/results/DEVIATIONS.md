# Deviations from PROTOCOL.md (recorded, PROTOCOL.md not edited)

1. **S1 architecture.** PROTOCOL.md describes S1 as "QA sandbox, Linux x64, 2 vCPU". The environment record taken
   *before* the runs (`S1/env.txt`, `uname -m`) shows the sandbox is **Linux aarch64** (2 vCPU, 7 GB). It was only noticed
   after the 20 runs completed. All 20 S1 outcomes are kept exactly as produced. Consequence: S1 is a matched
   baseline/candidate comparison on a 2-vCPU Linux machine, but it is **not x64 evidence**; it is reported separately
   and never pooled with S2–S4. (The implementer's "Linux 2-vCPU sandbox" architecture is not recorded in TEST_EVIDENCE.)
   For the same reason, QA's local ABI probe executions are aarch64 and are not used as x64 ABI evidence; the x64
   ABI results come only from the QA workflow (GitHub ubuntu-24.04 and windows-2025 runners).
