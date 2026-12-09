# PH05-M-QA01: download the reviewed run's artifacts (and the superseded 8912a46 ones used as negative controls), verify
# each zip against the digest GitHub recorded AND against the digest QA recorded when it first downloaded them, check the
# producing run and head SHA, and extract to art/<name>. Output: ev/artifact_verification.txt. Requires GH_TOKEN (actions:read).
param([string]$Repo, [string]$Out = "art", [string]$Ev = "ev")
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force $Out, $Ev | Out-Null
# PH05-M02 targeted validation copy (CORRECTIONS.md C-01): the reviewed set is now run 48372999699 at the tested
# executable 757e2da0a37efa19cf375346f1fcf5704809a813 (bb.director 0.5.2, bb.director.gpu.r3d 0.5.2, asset packs 1.0.1),
# plus its real-package-manager evidence and the frozen GPU memory verdict (preserved, never re-run). The superseded
# 8912a46 artifacts stay as historical negative controls for qa_pkg_static.py K07.
$T = "757e2da0a37efa19cf375346f1fcf5704809a813"; $R = 48372999699
$list = @(
  @{ id = 16316469747; name = "director-engine-cpu-win64";          run = $R; sha = $T; digest = "b1da8d14e6c57ac917a82f7cf546458e190b18e42c9360a0e1738835dc05a98f" },
  @{ id = 16318254435; name = "director-asset-packs";               run = $R; sha = $T; digest = "204a0d48bd9654d4bc28bc1cdec28bd81c864db3dccb0f3a54f72b1569385948" },
  @{ id = 16320115770; name = "director-gpu-r3d-win64";             run = $R; sha = $T; digest = "cf1cbc425bdb6b24e5f41be627eefb005da74b562c3c611b08c1d7b915d2a6f5" },
  @{ id = 16318930192; name = "director-evidence-windows-cpu";      run = $R; sha = $T; digest = "596a24cc9480bd099c386877bf29950ac4bcd47937aa8189e8c0ab5c675464ad" },
  @{ id = 16320415490; name = "director-evidence-windows-gpu";      run = $R; sha = $T; digest = "36c3807132763def7b1a92bac9ac8f99945923898a81e87bef8ac46927c25884" },
  @{ id = 16316469832; name = "director-evidence-contract-outputs"; run = $R; sha = $T; digest = "43c1eab8ae89217ed66ad9b9c7dd402b90ea892bbf09ebbf45432edf14bee190" },
  @{ id = 16319280403; name = "director-evidence-windows-pm";       run = $R; sha = $T; digest = "5f8f905fff21fd186396f7415be34db78a36e25f1b5361a95a78867b6fec19c5" },
  @{ id = 16323301599; name = "director-gpu-mem-verdict";           run = $R; sha = $T; digest = "40f90adf07cc3648ee0cddb4a2cedef7e6279943e78b5a7bb63e9708facf4c93" },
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
foreach ($r in 48372999699, 48338322574) {
  $run = Invoke-RestMethod -Headers @{ Authorization = "Bearer $env:GH_TOKEN" } "https://api.github.com/repos/$Repo/actions/runs/$r"
  "run $($run.id) $($run.name) $($run.event) $($run.conclusion) head $($run.head_sha) attempt $($run.run_attempt)" | Tee-Object -Append "$Ev/artifact_verification.txt"
}
# per-file hashes inside the package artifacts against their SHA256SUMS.txt
foreach ($d in "director-engine-cpu-win64", "director-asset-packs", "director-gpu-r3d-win64") {
  Push-Location "$Out/$d"
  foreach ($l in Get-Content SHA256SUMS.txt) { $h, $f = $l -split '\s+', 2; if (Test-Path $f) { if ((Get-FileHash $f -Algorithm SHA256).Hash.ToLower() -ne $h) { throw "$d/$f hash" } else { "PASS $d/$f $h" | Tee-Object -Append "../../$Ev/artifact_verification.txt" } } }
  Pop-Location
}
