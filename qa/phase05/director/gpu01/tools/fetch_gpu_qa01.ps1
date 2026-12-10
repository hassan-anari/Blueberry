# PH05-M-GPU-QA01 (QA-owned): download the exact reviewed artifacts through the GitHub API and verify every identity
# before anything runs. zip SHA-256 must equal the GitHub artifact digest AND the value pinned here; the producing run and
# its head SHA are checked (the F4 run's overall conclusion is "failure" and is recorded, never relabelled); every package
# directory must match its SHA256SUMS.txt; archive / DLL / host-binary identities are pinned. Nothing is rebuilt.
# Output: art/<dir>/..., dist/{cpu,eng,gpu,fake}, kit/, ev/artifact_verification.txt. Any mismatch throws.
param([Parameter(Mandatory = $true)][string]$Repo)
$ErrorActionPreference = 'Stop'
$H = @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = 'application/vnd.github+json' }
New-Item -ItemType Directory -Force art, ev, dist | Out-Null
$log = 'ev/artifact_verification.txt'
function Say($s) { $s | Tee-Object -Append $log }
$want = @(
  @{ run = 48598081727; sha = '47d910e807108f313be77ea92caca2e8b6aa79cb'; concl = 'failure'; id = 16429669848; name = 'director-gpu-packages';              digest = 'b10bb81f0bb342d167515fe0c89d4755023d1f414aaca0824a899f14da660456'; dir = 'f4pkg' },
  @{ run = 48602844271; sha = '66bb562e5a1748dd6a782c2cd98c5c24988a25bd'; concl = 'success'; id = 16433806619; name = 'director-gpu-packages';              digest = 'da56e32cf45c854b749356f83a22891f5a3669f0eb4fb6750c1d9bb9636b35a4'; dir = 'fnpkg' },
  @{ run = 48602844271; sha = '66bb562e5a1748dd6a782c2cd98c5c24988a25bd'; concl = 'success'; id = 16433357505; name = 'director-gpu-engineering-kit-win64'; digest = 'ee41f5a56976f076fc56995ba05092c32aff332db914d34d48ab0c790753f048'; dir = 'fnkit' }
)
foreach ($w in $want) {
  $run = Invoke-RestMethod -Headers $H "https://api.github.com/repos/$Repo/actions/runs/$($w.run)"
  Say "run $($w.run) head $($run.head_sha) event $($run.event) conclusion $($run.conclusion) (expected $($w.concl))"
  if ($run.head_sha -ne $w.sha -or $run.conclusion -ne $w.concl) { throw "run $($w.run) identity" }
  $a = Invoke-RestMethod -Headers $H "https://api.github.com/repos/$Repo/actions/artifacts/$($w.id)"
  if ($a.name -ne $w.name -or $a.workflow_run.id -ne $w.run -or $a.expired) { throw "artifact $($w.id): name $($a.name) run $($a.workflow_run.id) expired $($a.expired)" }
  $zip = "art/$($w.dir).zip"
  Invoke-WebRequest -Headers $H -Uri "https://api.github.com/repos/$Repo/actions/artifacts/$($w.id)/zip" -OutFile $zip
  $d = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
  Say "artifact $($w.id) $($w.name) zip sha256 $d github $($a.digest)"
  if ("sha256:$d" -ne $a.digest -or $d -ne $w.digest) { throw "artifact $($w.id) digest mismatch" }
  Expand-Archive $zip "art/$($w.dir)" -Force
}
function Sums($dir) {
  Push-Location $dir; $bad = 0
  Get-Content SHA256SUMS.txt | ForEach-Object { $p = $_ -split '\s+', 2; $f = $p[1].Trim().TrimStart('*'); $h = (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(); if ($h -ne $p[0]) { $bad++ } }
  Pop-Location; Say "SHA256SUMS $dir mismatches $bad"; if ($bad) { throw "SHA256SUMS mismatch in $dir" }
}
foreach ($d in 'art/f4pkg/cpu','art/f4pkg/eng','art/f4pkg/gpu','art/f4pkg/fake','art/fnpkg/cpu','art/fnpkg/eng','art/fnpkg/gpu','art/fnpkg/fake','art/fnkit/director-gpu-kit') { Sums $d }
# the pair under test: engine side from the functional run, runtime side from the F4 acceptance run
Copy-Item -Recurse art/fnpkg/cpu  dist/cpu
Copy-Item -Recurse art/fnpkg/eng  dist/eng
Copy-Item -Recurse art/f4pkg/gpu  dist/gpu
Copy-Item -Recurse art/fnpkg/fake dist/fake
New-Item -ItemType Directory -Force kit | Out-Null
Copy-Item art/fnkit/director-gpu-kit/dir_host.exe, art/fnkit/director-gpu-kit/dir_host_gpu.exe kit/
$pin = @{
  'dist/cpu/bb.director-0.7.0.zip'                 = 'eeda26316059e2221f733b2230d15cc7cf562bdced68d2bb0605fae5cebe3640'
  'dist/eng/bb.director-0.7.0-gpueng.1.zip'        = '0510c18148d4561da42fe47c7df30f1e70e07f57cc7de6b9874fca66bd3985d8'
  'dist/gpu/bb.director.gpu.r3d-0.7.0.zip'         = '12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b'
  'dist/cpu/bb.materials.core-1.0.1.zip'           = '8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f'
  'dist/cpu/bb.assets.interior-1.0.1.zip'          = '37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c'
  'kit/dir_host.exe'                               = 'f4e576e5c59de0a9fe6fe0313fe891cfbcf926e23358090d1d48dc9c573a2222'
  'kit/dir_host_gpu.exe'                           = 'b394d2220410734f9068307902253262d2bb9416261e1c8a2d6113a7ee151633'
}
foreach ($k in $pin.Keys) { $h = (Get-FileHash $k -Algorithm SHA256).Hash.ToLower(); Say "pinned $k $h $(if ($h -eq $pin[$k]) {'OK'} else {'MISMATCH'})"; if ($h -ne $pin[$k]) { throw "identity mismatch $k" } }
New-Item -ItemType Directory -Force x | Out-Null
Expand-Archive dist/gpu/bb.director.gpu.r3d-0.7.0.zip x/rt -Force
Expand-Archive dist/cpu/bb.director-0.7.0.zip x/prod -Force
$r = (Get-FileHash x/rt/bb3d_gpu_r3d.dll -Algorithm SHA256).Hash.ToLower(); $p = (Get-FileHash x/prod/bb_director.dll -Algorithm SHA256).Hash.ToLower()
Say "runtime bb3d_gpu_r3d.dll $r (expected 5547f840...1722) ; product bb_director.dll $p (expected b7e190b0...1abf)"
if ($r -ne '5547f840f310a82b72272bda95eb252e0390e7de27078f27e88bab1745e21722' -or $p -ne 'b7e190b092ca68c00ec07db9561f6c85b9e677f9947d9594e9bb654e16401abf') { throw "DLL identity" }
$bad = Get-ChildItem -Recurse x/rt | Where-Object { $_.Name -match '(?i)opengl32|libgallium|mesadrv|libglapi|dxil' }
Say "Mesa / opengl32 files in the runtime package: $(@($bad).Count)"; if ($bad) { throw "Mesa in package" }
Say "PASS exact artifacts verified; pair = bb.director 0.7.0 eeda2631 + engineering 0.7.0-gpueng.1 0510c181 (run 48602844271) with bb.director.gpu.r3d 0.7.0 12d4c0a4 (run 48598081727)"
