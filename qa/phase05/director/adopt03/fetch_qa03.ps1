# PH05-M-QA03 (QA-owned): download the exact reviewed artifacts through the GitHub API and verify every identity before
# anything runs. zip SHA-256 must equal the GitHub artifact digest AND the value pinned here; the producing run, its head
# SHA and conclusion are checked; every package file must match its SHA256SUMS.txt; DLL / archive / manifest identities are
# pinned. Output: art/<name>/..., ev/artifact_verification.txt. Any mismatch throws.
param([Parameter(Mandatory = $true)][string]$Repo)
$ErrorActionPreference = 'Stop'
$H = @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = 'application/vnd.github+json' }
New-Item -ItemType Directory -Force art, ev | Out-Null
$log = 'ev/artifact_verification.txt'
function Say($s) { $s | Tee-Object -Append $log }
$want = @(
  @{ run = 48560765718; sha = '9ee3102bff6e389f37aa240519d51ba1d9009756'; id = 16411857682; name = 'director-adopt-packages';  digest = '8175e1812b98c5ddb01ab955ce1ae45014aaede9087738c3391bebb8320a1e7d'; dir = 'canon' },
  @{ run = 48558976976; sha = '3a30ac845d4ff112a875b6d17c75b6a0c0fa6ab2'; id = 16410509781; name = 'director-adopt-packages';  digest = 'b401a2dbfffe1bced2ac1927f54ed1b013102c618d5993fab8f8a449c9d38c88'; dir = 'oldcanon' },
  @{ run = 48372999699; sha = '757e2da0a37efa19cf375346f1fcf5704809a813'; id = 16316469747; name = 'director-engine-cpu-win64'; digest = 'b1da8d14e6c57ac917a82f7cf546458e190b18e42c9360a0e1738835dc05a98f'; dir = 'accepted052' }
)
foreach ($w in $want) {
  $run = Invoke-RestMethod -Headers $H "https://api.github.com/repos/$Repo/actions/runs/$($w.run)"
  if ($run.head_sha -ne $w.sha -or $run.conclusion -ne 'success') { throw "run $($w.run): head $($run.head_sha) conclusion $($run.conclusion)" }
  $a = Invoke-RestMethod -Headers $H "https://api.github.com/repos/$Repo/actions/artifacts/$($w.id)"
  if ($a.name -ne $w.name -or $a.workflow_run.id -ne $w.run -or $a.expired) { throw "artifact $($w.id): name $($a.name) run $($a.workflow_run.id) expired $($a.expired)" }
  $zip = "art/$($w.dir).zip"
  Invoke-WebRequest -Headers $H -Uri "https://api.github.com/repos/$Repo/actions/artifacts/$($w.id)/zip" -OutFile $zip
  $d = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
  Say "artifact $($w.id) $($w.name) run $($w.run) head $($run.head_sha) conclusion $($run.conclusion) zip sha256 $d github $($a.digest)"
  if ("sha256:$d" -ne $a.digest -or $d -ne $w.digest) { throw "artifact $($w.id) digest mismatch" }
  Expand-Archive $zip "art/$($w.dir)" -Force
}
Push-Location art/canon; $bad = 0
Get-Content SHA256SUMS.txt | ForEach-Object { $p = $_ -split '\s+', 2; $f = $p[1].Trim(); $h = (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(); if ($h -ne $p[0]) { $bad++ }; "canon $f $h $(if ($h -eq $p[0]) {'OK'} else {'MISMATCH'})" } | Tee-Object -Append "../../$log"
Pop-Location; if ($bad) { throw "canon SHA256SUMS mismatch" }
Push-Location art/oldcanon; $bad = 0
Get-Content SHA256SUMS.txt | ForEach-Object { $p = $_ -split '\s+', 2; $f = $p[1].Trim(); $h = (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(); if ($h -ne $p[0]) { $bad++ } }
Pop-Location; if ($bad) { throw "oldcanon SHA256SUMS mismatch" }
$pin = @{
  'art/canon/bb.director-0.6.0.zip' = '1dde7de82d338cf3ed073a1b1af94b2f2047c06702a234027a5005b58ce30d9a'
  'art/canon/bb.director-0.6.0.manifest.json' = '060b8ea62ff79d522fc4c897c2bfaa7cec27213390c540a4d43a4d4126e08d27'
  'art/canon/bb.materials.core-1.0.1.zip' = '8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f'
  'art/canon/bb.assets.interior-1.0.1.zip' = '37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c'
  'art/oldcanon/bb.director-0.6.0.zip' = 'ab3ec3c8f85f828c62d244c43a988d1e4b662e5ee0402b8629ce02e237642ae7'
  'art/accepted052/bb.director-0.5.2.zip' = '8b0d47e229f5d58499714e290f7a215b32defd2e3ecddb990133bcc35a409ce6'
}
foreach ($k in $pin.Keys) { $h = (Get-FileHash $k -Algorithm SHA256).Hash.ToLower(); Say "pinned $k $h $(if ($h -eq $pin[$k]) {'OK'} else {'MISMATCH'})"; if ($h -ne $pin[$k]) { throw "identity mismatch $k" } }
$m = Get-Content art/canon/bb.director-0.6.0.manifest.json -Raw | ConvertFrom-Json
Say "canon manifest id $($m.id) version $($m.version) kind $($m.kind) capabilities $($m.capabilities -join ',') source_sha $($m.provenance.source_sha) task $($m.provenance.task)"
if ($m.version -ne '0.6.0' -or $m.provenance.source_sha -ne '9ee3102bff6e389f37aa240519d51ba1d9009756' -or ($m.capabilities -contains 'director_view@1')) { throw "canonical manifest content" }
$o = Get-Content art/oldcanon/bb.director-0.6.0.manifest.json -Raw | ConvertFrom-Json
Say "superseded 0.6.0 manifest (run 48558976976) source_sha $($o.provenance.source_sha) archive $($o.archive.sha256) dll $(($o.files | Where-Object path -eq 'bb_director.dll').sha256)"
Say "PASS exact artifacts verified"
