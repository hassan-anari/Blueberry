<#
  Blueberry N-13 owner-side profile diagnosis (READ-ONLY). Owner: D-PACKAGES.

  Classifies the package registry of an existing Blueberry profile with the same rules as the package manager's
  read-only diagnosis (src/packages/pkg_diagnose.c) and writes a JSON report OUTSIDE the profile.
  It never opens the database with SQLite, never writes, renames, locks or deletes anything inside the profile.
  The report holds file names, sizes, SHA-256 hashes, SQLite header fields and classification only (no file contents).

  Usage (Windows PowerShell 5.1 or PowerShell 7; close Blueberry first so no file is being written):
    powershell -ExecutionPolicy Bypass -File n13_profile_diagnose.ps1
    powershell -ExecutionPolicy Bypass -File n13_profile_diagnose.ps1 -ProfileRoot "D:\Blueberry\BlueberryData" -AppRoot "D:\Blueberry"
  Default profile: %LOCALAPPDATA%\Blueberry (or <exe folder>\BlueberryData when portable.flag is beside the exe).
  Output: %USERPROFILE%\Desktop\blueberry-n13-report-<timestamp>.json (override with -Out).
#>
param(
  [string]$ProfileRoot = (Join-Path $env:LOCALAPPDATA 'Blueberry'),
  [string]$AppRoot = '',
  [string]$Out = (Join-Path ([Environment]::GetFolderPath('Desktop')) ("blueberry-n13-report-{0}.json" -f (Get-Date -Format 'yyyyMMdd-HHmmss')))
)
$ErrorActionPreference = 'Stop'
$pk = Join-Path $ProfileRoot 'packages'
$findings = New-Object System.Collections.ArrayList
$sev = @{ fresh = 0; current = 1; older_supported = 2; stale_binding = 5; incomplete = 6; unknown = 7; corrupt = 8; foreign_prototype = 8; newer_unsupported = 9 }
$state = @{ cls = 'fresh'; blocking = $false }

function Get-Hash([string]$p) {
  # FileShare.ReadWrite|Delete: never interferes with another process
  $fs = [IO.File]::Open($p, 'Open', 'Read', 'ReadWrite, Delete')
  try { $h = [Security.Cryptography.SHA256]::Create().ComputeHash($fs); return (($h | ForEach-Object { $_.ToString('x2') }) -join '') }
  finally { $fs.Dispose() }
}
function Read-Head([string]$p, [int]$max) {
  $fs = [IO.File]::Open($p, 'Open', 'Read', 'ReadWrite, Delete')
  try { $n = [Math]::Min($max, [int]$fs.Length); $b = New-Object byte[] $n; [void]$fs.Read($b, 0, $n); return ,$b }
  finally { $fs.Dispose() }
}
function Add-Finding([string]$artifact, [string]$cls, [bool]$blocks, [string]$detail, [string]$path) {
  $f = [ordered]@{ artifact = $artifact; class = $cls; blocks_open = $blocks; detail = $detail }
  if ($path -and (Test-Path -LiteralPath $path -PathType Leaf)) {
    $i = Get-Item -LiteralPath $path
    $f.bytes = $i.Length; $f.sha256 = Get-Hash $path; $f.modified_utc = $i.LastWriteTimeUtc.ToString('o', [Globalization.CultureInfo]::InvariantCulture)
  }
  [void]$findings.Add($f)
  if ($blocks -and (-not $state.blocking -or $sev[$cls] -gt $sev[$state.cls])) { $state.cls = $cls; $state.blocking = $true }
  elseif (-not $state.blocking -and $sev[$cls] -gt $sev[$state.cls]) { $state.cls = $cls }
}
function Has-Text([byte[]]$b, [string]$s) { return ([Text.Encoding]::ASCII.GetString($b)).Contains($s) }
function Try-Json([string]$p) {
  $t = [IO.File]::ReadAllText($p)
  if ($t.Length -eq 0) { return @{ ok = $true; empty = $true } }
  try { $j = $t | ConvertFrom-Json; return @{ ok = $true; empty = $false; value = $j; text = $t } } catch { return @{ ok = $false; empty = $false } }
}

$db = Join-Path $pk 'packages.db'; $wal = "$db-wal"; $haveDb = Test-Path -LiteralPath $db -PathType Leaf
if (-not (Test-Path -LiteralPath $pk)) { Add-Finding 'packages_root' 'fresh' $false 'package root does not exist yet' '' }
elseif (-not $haveDb) { if (Test-Path -LiteralPath $wal) { Add-Finding 'packages.db' 'incomplete' $true 'packages.db-wal without packages.db' $wal } }
else {
  $len = (Get-Item -LiteralPath $db).Length
  if ($len -eq 0) { Add-Finding 'packages.db' 'fresh' $false 'empty file' $db }
  else {
    $h = Read-Head $db 65536
    $magic = [Text.Encoding]::ASCII.GetString($h, 0, [Math]::Min(15, $h.Length))
    if ($h.Length -lt 100 -or $magic -ne 'SQLite format 3') { Add-Finding 'packages.db' 'corrupt' $true 'not an SQLite database or truncated header' $db }
    else {
      $psz = ([int]$h[16] -shl 8) -bor $h[17]; if ($psz -eq 1) { $psz = 65536 }
      $uv = ([int64]$h[60] -shl 24) -bor ([int64]$h[61] -shl 16) -bor ([int64]$h[62] -shl 8) -bor $h[63]
      $page = $h[0..([Math]::Min($psz, $h.Length) - 1)]
      if ($psz -lt 512 -or ($psz -band ($psz - 1))) { Add-Finding 'packages.db' 'corrupt' $true 'invalid page size' $db }
      elseif ($len % $psz) { Add-Finding 'packages.db' 'incomplete' $true 'size is not a whole number of pages (truncated copy)' $db }
      elseif ($uv -gt 3) { Add-Finding 'packages.db' 'newer_unsupported' $true "registry schema $uv is newer than build schema 3" $db }
      elseif ($uv -eq 0) {
        if ((Has-Text $page 'installed(id TEXT, version TEXT, class TEXT') -and (Has-Text $page 'txlog(')) {
          Add-Finding 'packages.db' 'foreign_prototype' $true 'created by the Phase 01 unified-foundation prototype (meta/installed/active/pins/txlog)' $db
        } elseif (Has-Text $page 'CREATE TABLE') { Add-Finding 'packages.db' 'unknown' $true 'SQLite tables without a registry schema version' $db }
        else { Add-Finding 'packages.db' 'fresh' $false 'no schema yet' $db }
      }
      elseif (-not (Has-Text $page 'pkgreg_meta') -and -not (Test-Path -LiteralPath $wal)) { Add-Finding 'packages.db' 'unknown' $true 'schema version set but registry tables missing' $db }
      elseif ($uv -lt 3) { Add-Finding 'packages.db' 'older_supported' $false "registry schema $uv (migrated by the build)" $db }
      else { Add-Finding 'packages.db' 'current' $false 'registry schema 3' $db }
    }
  }
}
if (Test-Path -LiteralPath $pk) {
  $imported = $false
  if ($haveDb) { foreach ($f in @($db, $wal)) { if (Test-Path -LiteralPath $f) { if ([IO.File]::ReadAllText($f, [Text.Encoding]::GetEncoding(28591)).Contains('legacy_checked')) { $imported = $true } } } }
  $rj = Join-Path $pk 'registry.json'
  if (Test-Path -LiteralPath $rj) {
    $r = Try-Json $rj
    if (-not $r.empty) {
      if (-not $r.ok -or -not ($r.value -is [psobject])) { Add-Finding 'registry.json' 'corrupt' (-not $imported) 'not a JSON object' $rj }
      elseif (-not ($r.value.PSObject.Properties.Name -contains 'packages' -and $r.value.PSObject.Properties.Name -contains 'pins')) { Add-Finding 'registry.json' 'corrupt' (-not $imported) 'object without packages/pins' $rj }
      else { Add-Finding 'registry.json' ($(if ($imported) { 'current' } else { 'older_supported' })) $false 'interim registry document' $rj }
    }
  }
  $jj = Join-Path $pk 'journal.json'
  if (Test-Path -LiteralPath $jj) {
    $r = Try-Json $jj
    if (-not $r.empty) {
      if (-not $r.ok -or -not $r.text.TrimStart().StartsWith('[')) { Add-Finding 'journal.json' 'corrupt' $true 'legacy journal is not a JSON array' $jj }
      elseif (@($r.value).Count -gt 0) { Add-Finding 'journal.json' 'older_supported' $false 'unfinished legacy transactions (recovered at open)' $jj }
    }
  }
  $vr = Join-Path $pk 'verify-required'
  if (Test-Path -LiteralPath $vr) { Add-Finding 'verify-required' 'stale_binding' $false 'post-restore verification pending' $vr }
}
if ($AppRoot) {
  $us = Join-Path $AppRoot 'update-state.json'
  if (Test-Path -LiteralPath $us) {
    $r = Try-Json $us
    if (-not $r.empty) {
      if (-not $r.ok -or -not ($r.value -is [psobject])) { Add-Finding 'update-state.json' 'corrupt' $true 'update state is not a JSON object' $us }
      else {
        foreach ($s in @($r.value.restore_plan)) {
          if ($null -eq $s -or $s.done -eq $true) { continue }
          if ($s.kind -eq 'packages_db' -and -not $s.packages_root) { Add-Finding 'update-state.json' 'stale_binding' $true 'packages.db restore step without packages_root (pre-v1.3.0)' $us }
          elseif ($s.kind -ne 'packages_db' -and $s.kind -ne 'workspace') { Add-Finding 'update-state.json' 'stale_binding' $true "unknown restore step kind '$($s.kind)'" $us }
          else { Add-Finding 'update-state.json' 'stale_binding' $true "pending restore step '$($s.kind)'" $us }
        }
      }
    }
  }
}
$inventory = @()
if (Test-Path -LiteralPath $pk) {
  $inventory = Get-ChildItem -LiteralPath $pk -Force | ForEach-Object { [ordered]@{ name = $_.Name; dir = $_.PSIsContainer; bytes = $(if ($_.PSIsContainer) { $null } else { $_.Length }); modified_utc = $_.LastWriteTimeUtc.ToString('o', [Globalization.CultureInfo]::InvariantCulture) } }
}
$logs = @()
$ld = Join-Path $ProfileRoot 'logs'
if (Test-Path -LiteralPath $ld) {
  Get-ChildItem -LiteralPath $ld -File | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 3 | ForEach-Object {
    $lines = Get-Content -LiteralPath $_.FullName -Tail 400 | Where-Object { $_ -match '\[pkg\]|packages|registry|BBF_E_' } | Select-Object -Last 40
    # Get-Content attaches PSPath/PSParentPath/PSChildName/PSDrive/PSProvider/ReadCount notes to every line, and
    # Windows PowerShell 5.1 ConvertTo-Json serialises them as objects. Plain strings only (PH03 A, owner finding).
    $plain = [string[]]@($lines | ForEach-Object { [string]$_.ToString() })
    $logs += [ordered]@{ file = $_.Name; matching_lines = $plain }
  }
}
$report = [ordered]@{
  schema = 'blueberry.n13_owner_report.v1'; created_utc = (Get-Date).ToUniversalTime().ToString('o', [Globalization.CultureInfo]::InvariantCulture)
  profile = $ProfileRoot; portable_hint = (Split-Path -Leaf $ProfileRoot) -eq 'BlueberryData'
  classification = $state.cls; blocks_open = $state.blocking
  findings = @($findings); packages_root_inventory = @($inventory); log_excerpts = @($logs)
  note = 'read-only: nothing inside the profile was opened for writing, renamed or deleted'
}
$report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $Out -Encoding UTF8
Write-Host ("classification: {0} (blocks open: {1})" -f $state.cls, $state.blocking)
Write-Host "report: $Out"
