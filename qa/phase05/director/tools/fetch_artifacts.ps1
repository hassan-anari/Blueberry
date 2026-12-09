# PH05-M-QA01: download the reviewed run's artifacts (and the superseded 8912a46 ones used as negative controls), verify
# each zip against the digest GitHub recorded AND against the digest QA recorded when it first downloaded them, check the
# producing run and head SHA, and extract to art/<name>. Output: ev/artifact_verification.txt. Requires GH_TOKEN (actions:read).
param([string]$Repo, [string]$Out = "art", [string]$Ev = "ev")
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force $Out, $Ev | Out-Null
$list = @(
  @{ id = 16302699748; name = "director-engine-cpu-win64";          run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "60b7c6ed31a0f07cf6592ecd246ee4ce1c328d0b13039baaa9be6632697abc49" },
  @{ id = 16303298835; name = "director-asset-packs";               run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "d18060eaf91c58dea31a45d85bfb017c2b25e2809c7afd043ccb3a70607e9072" },
  @{ id = 16305037400; name = "director-gpu-r3d-win64";             run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "ee54871a8af709f369e8e7f993c6348ccbffe14edd2eb8c46886400f22a10be5" },
  @{ id = 16302624689; name = "director-evidence-windows-cpu";      run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "da89120d997f56cfe831f605276f929d065c0c0bf671a221d0a958cd7b448b25" },
  @{ id = 16306300803; name = "director-evidence-windows-gpu";      run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "82608a3d035e3e73da7998f33c38e979351c20355196035b276f631ab46818fd" },
  @{ id = 16304119788; name = "director-evidence-contract-outputs"; run = 48343456856; sha = "839bfb6b7f7ebc04a1bf2c4d33b66374704be8a2"; digest = "7f40e2f279fc82ead770bfb155e0fc6529f98dbae04110052caf0da6d0476c07" },
  @{ id = 16301829241; name = "director-engine-cpu-win64";          run = 48338322574; sha = "8912a461f6908a3bbba65981061a00bc718964fb"; digest = "61849eeb7547fa9039ccbad944317877d4903df812a6df83a79f6e26714255c4"; hist = "hist-cpu" },
  @{ id = 16300883900; name = "director-gpu-r3d-win64";             run = 48338322574; sha = "8912a461f6908a3bbba65981061a00bc718964fb"; digest = "31b9c73cafd1290895a2e9a710c2d0a6f75b8bdabffa27840fcc621043121ccb"; hist = "hist-gpu" },
  @{ id = 16301317862; name = "director-asset-packs";               run = 48338322574; sha = "8912a461f6908a3bbba65981061a00bc718964fb"; digest = "41959d057f00847c269456d07aaaf34038d1583ed206a33cd8afd0f8031b0477"; hist = "hist-assets" }
)
foreach ($a in $list) {
  $m = Invoke-RestMethod -Headers @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = "application/vnd.github+json" } "https://api.github.com/repos/$Repo/actions/artifacts/$($a.id)"
  curl.exe -sSfL -H "Authorization: Bearer $env:GH_TOKEN" -H "Accept: application/vnd.github+json" -o "$($a.id).zip" "https://api.github.com/repos/$Repo/actions/artifacts/$($a.id)/zip"
  $z = (Get-FileHash "$($a.id).zip" -Algorithm SHA256).Hash.ToLower()
  $ok = ($z -eq $a.digest) -and ($m.digest -eq "sha256:$($a.digest)") -and ($m.name -eq $a.name) -and ($m.workflow_run.id -eq $a.run) -and ($m.workflow_run.head_sha -eq $a.sha)
  "{0} {1} {2} run {3} head {4} zip {5} github {6} -> {7}" -f $(if ($ok) { "PASS" } else { "FAIL" }), $a.id, $m.name, $m.workflow_run.id, $m.workflow_run.head_sha, $z, $m.digest, $(if ($a.hist) { $a.hist } else { $a.name }) | Tee-Object -Append "$Ev/artifact_verification.txt"
  if (-not $ok) { throw "artifact $($a.id) provenance/digest mismatch" }
  $dst = if ($a.hist) { "$Out/$($a.hist)" } else { "$Out/$($a.name)" }
  Expand-Archive -Force "$($a.id).zip" $dst
}
foreach ($r in 48343456856, 48338322574) {
  $run = Invoke-RestMethod -Headers @{ Authorization = "Bearer $env:GH_TOKEN" } "https://api.github.com/repos/$Repo/actions/runs/$r"
  "run $($run.id) $($run.name) $($run.event) $($run.conclusion) head $($run.head_sha) attempt $($run.run_attempt)" | Tee-Object -Append "$Ev/artifact_verification.txt"
}
# per-file hashes inside the package artifacts against their SHA256SUMS.txt
foreach ($d in "director-engine-cpu-win64", "director-asset-packs", "director-gpu-r3d-win64") {
  Push-Location "$Out/$d"
  foreach ($l in Get-Content SHA256SUMS.txt) { $h, $f = $l -split '\s+', 2; if (Test-Path $f) { if ((Get-FileHash $f -Algorithm SHA256).Hash.ToLower() -ne $h) { throw "$d/$f hash" } else { "PASS $d/$f $h" | Tee-Object -Append "../../$Ev/artifact_verification.txt" } } }
  Pop-Location
}
