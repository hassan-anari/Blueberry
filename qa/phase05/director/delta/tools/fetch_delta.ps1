# PH05-M-QA02 (QA-owned): download the EXACT reviewed package artifacts of run 48372999699 (tested executable 757e2da) and
# verify zip SHA-256 = GitHub digest = the digest recorded here, the producing run, its head SHA, and every file against the
# artifact's SHA256SUMS.txt; then the two DLL hashes named in the delta review brief.
param([string]$Repo, [string]$Out = "art", [string]$Ev = "ev")
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force $Out, $Ev | Out-Null
$T = "757e2da0a37efa19cf375346f1fcf5704809a813"; $R = 48372999699
$list = @(
  @{ id = 16316469747; name = "director-engine-cpu-win64"; digest = "b1da8d14e6c57ac917a82f7cf546458e190b18e42c9360a0e1738835dc05a98f" },
  @{ id = 16318254435; name = "director-asset-packs";      digest = "204a0d48bd9654d4bc28bc1cdec28bd81c864db3dccb0f3a54f72b1569385948" },
  @{ id = 16320115770; name = "director-gpu-r3d-win64";    digest = "cf1cbc425bdb6b24e5f41be627eefb005da74b562c3c611b08c1d7b915d2a6f5" }
)
foreach ($a in $list) {
  $m = Invoke-RestMethod -Headers @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = "application/vnd.github+json" } "https://api.github.com/repos/$Repo/actions/artifacts/$($a.id)"
  curl.exe -sSfL -H "Authorization: Bearer $env:GH_TOKEN" -H "Accept: application/vnd.github+json" -o "$($a.id).zip" "https://api.github.com/repos/$Repo/actions/artifacts/$($a.id)/zip"
  $z = (Get-FileHash "$($a.id).zip" -Algorithm SHA256).Hash.ToLower()
  $ok = ($z -eq $a.digest) -and ($m.digest -eq "sha256:$($a.digest)") -and ($m.name -eq $a.name) -and ($m.workflow_run.id -eq $R) -and ($m.workflow_run.head_sha -eq $T)
  "{0} {1} {2} run {3} head {4} zip {5} github {6}" -f $(if ($ok) { "PASS" } else { "FAIL" }), $a.id, $m.name, $m.workflow_run.id, $m.workflow_run.head_sha, $z, $m.digest | Tee-Object -Append "$Ev/artifact_verification.txt"
  if (-not $ok) { throw "artifact $($a.id) provenance/digest mismatch" }
  Expand-Archive -Force "$($a.id).zip" "$Out/$($a.name)"
}
$run = Invoke-RestMethod -Headers @{ Authorization = "Bearer $env:GH_TOKEN" } "https://api.github.com/repos/$Repo/actions/runs/$R"
"run $($run.id) $($run.name) $($run.event) $($run.conclusion) head $($run.head_sha) attempt $($run.run_attempt)" | Tee-Object -Append "$Ev/artifact_verification.txt"
if ($run.conclusion -ne "success" -or $run.head_sha -ne $T) { throw "producing run is not a success at the tested SHA" }
foreach ($d in "director-engine-cpu-win64", "director-asset-packs", "director-gpu-r3d-win64") {
  Push-Location "$Out/$d"
  foreach ($l in Get-Content SHA256SUMS.txt) { $h, $f = $l -split '\s+', 2; if (Test-Path $f) { if ((Get-FileHash $f -Algorithm SHA256).Hash.ToLower() -ne $h) { throw "$d/$f hash" } else { "PASS $d/$f $h" | Tee-Object -Append "../../$Ev/artifact_verification.txt" } } }
  Pop-Location
}
New-Item -ItemType Directory -Force x | Out-Null
Expand-Archive -Force "$Out/director-engine-cpu-win64/bb.director-0.5.2.zip" x/cpu
Expand-Archive -Force "$Out/director-gpu-r3d-win64/bb.director.gpu.r3d-0.5.2.zip" x/gpu
$c = (Get-FileHash x/cpu/bb_director.dll -Algorithm SHA256).Hash.ToLower(); $g = (Get-FileHash x/gpu/bb3d_gpu_r3d.dll -Algorithm SHA256).Hash.ToLower()
"bb_director.dll $c (brief 3bb1853fafc9bb81300d478c01698812496afa9914163e0c3392f7c25d82f96d)`nbb3d_gpu_r3d.dll $g (brief b4e80240a81852f2edb1d4cb9e1951074329ae54ccf351a773e4d27170b856c5)" | Tee-Object -Append "$Ev/artifact_verification.txt"
if ($c -ne "3bb1853fafc9bb81300d478c01698812496afa9914163e0c3392f7c25d82f96d" -or $g -ne "b4e80240a81852f2edb1d4cb9e1951074329ae54ccf351a773e4d27170b856c5") { throw "DLL hash differs from the reviewed identity" }
"PASS exact reviewed DLLs" | Tee-Object -Append "$Ev/artifact_verification.txt"
