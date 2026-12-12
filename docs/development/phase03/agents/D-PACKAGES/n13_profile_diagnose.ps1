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
$sev = @{ fresh = 0; current = 1; older_supported = 2; stale_binding = 5; incomplete = 6; unknown = 7; corrupt = 8; foreign_prototype = 8; newer_unsupported = 9; interrupted_recovery = 10 }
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

# PH03-A03 (R5 parity with src/packages/pkg_diagnose.c + src/platform/bbf_sqlite_peek.c): the effective page 1 is the
# newest COMMITTED copy in packages.db-wal (header magic/version/checksum, salts, cumulative frame checksums, last commit
# frame), else the main file's. Read-only, no SQLite. Interrupted set-aside (set-aside.pending.json) and orphan
# companions are blocking. 64 MiB WAL cap like the C side (larger -> unknown).
$U32 = [uint64]4294967295
function Get-Be32([byte[]]$b, [int]$o) { return ([uint64]$b[$o] -shl 24) -bor ([uint64]$b[$o+1] -shl 16) -bor ([uint64]$b[$o+2] -shl 8) -bor [uint64]$b[$o+3] }
function Get-Le32([byte[]]$b, [int]$o) { return ([uint64]$b[$o+3] -shl 24) -bor ([uint64]$b[$o+2] -shl 16) -bor ([uint64]$b[$o+1] -shl 8) -bor [uint64]$b[$o] }
function Get-WalCksum([bool]$big, [byte[]]$b, [int]$off, [int]$n, [uint64]$s0, [uint64]$s1) {
  for ($i = $off; $i -lt ($off + $n); $i += 8) {
    if ($big) { $x0 = Get-Be32 $b $i; $x1 = Get-Be32 $b ($i + 4) } else { $x0 = Get-Le32 $b $i; $x1 = Get-Le32 $b ($i + 4) }
    $s0 = ($s0 + $x0 + $s1) -band $U32
    $s1 = ($s1 + $x1 + $s0) -band $U32
  }
  return @($s0, $s1)
}
function Read-All([string]$p) {
  $fs = [IO.File]::Open($p, 'Open', 'Read', 'ReadWrite, Delete')
  try { $b = New-Object byte[] ([int]$fs.Length); $o = 0; while ($o -lt $b.Length) { $r = $fs.Read($b, $o, $b.Length - $o); if ($r -le 0) { break }; $o += $r }; return ,$b }
  finally { $fs.Dispose() }
}
# returns @{ state = none|empty|no_commit|committed|invalid|ambiguous; page1 = byte[] or $null; psz }
function Read-WalPage1([string]$p, [int]$mainPsz) {
  if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { return @{ state = 'none' } }
  $len = (Get-Item -LiteralPath $p).Length
  if ($len -eq 0) { return @{ state = 'empty' } }
  if ($len -gt 67108864) { return @{ state = 'ambiguous' } }
  $b = Read-All $p
  if ($b.Length -lt 32) { return @{ state = 'invalid' } }
  $magic = Get-Be32 $b 0; $ver = Get-Be32 $b 4; $psz = [int](Get-Be32 $b 8)
  if (($magic -ne 0x377f0682 -and $magic -ne 0x377f0683) -or $ver -ne 3007000 -or $psz -lt 512 -or $psz -gt 65536 -or ($psz -band ($psz - 1))) { return @{ state = 'invalid' } }
  $big = [bool]($magic -band 1)
  $s = Get-WalCksum $big $b 0 24 0 0
  if ($s[0] -ne (Get-Be32 $b 24) -or $s[1] -ne (Get-Be32 $b 28)) { return @{ state = 'invalid' } }
  if ($mainPsz -gt 0 -and $mainPsz -ne $psz) { return @{ state = 'ambiguous' } }
  $salt1 = Get-Be32 $b 16; $salt2 = Get-Be32 $b 20
  $off = 32; $commits = 0; $pend = $null; $page1 = $null
  while (($off + 24 + $psz) -le $b.Length) {
    $pg = Get-Be32 $b $off; $dbsz = Get-Be32 $b ($off + 4)
    if ($pg -eq 0 -or (Get-Be32 $b ($off + 8)) -ne $salt1 -or (Get-Be32 $b ($off + 12)) -ne $salt2) { break }
    $t = Get-WalCksum $big $b $off 8 $s[0] $s[1]
    $t = Get-WalCksum $big $b ($off + 24) $psz $t[0] $t[1]
    if ($t[0] -ne (Get-Be32 $b ($off + 16)) -or $t[1] -ne (Get-Be32 $b ($off + 20))) { break }
    $s = $t
    if ($pg -eq 1) { $pend = New-Object byte[] $psz; [Array]::Copy($b, $off + 24, $pend, 0, $psz) }
    if ($dbsz -ne 0) { $commits++; if ($null -ne $pend) { $page1 = $pend; $pend = $null } }
    $off += 24 + $psz
  }
  if ($null -ne $page1 -and [Text.Encoding]::ASCII.GetString($page1, 0, 15) -ne 'SQLite format 3') { return @{ state = 'ambiguous' } }
  return @{ state = $(if ($commits) { 'committed' } else { 'no_commit' }); page1 = $page1; psz = $psz }
}

$db = Join-Path $pk 'packages.db'; $wal = "$db-wal"; $shm = "$db-shm"; $jnl = "$db-journal"; $haveDb = Test-Path -LiteralPath $db -PathType Leaf
$marker = Join-Path $pk 'set-aside.pending.json'
if ((Test-Path -LiteralPath $pk) -and (Test-Path -LiteralPath $marker -PathType Leaf)) {
  $md = ''; try { $md = ([IO.File]::ReadAllText($marker) | ConvertFrom-Json).dir } catch { $md = '(damaged marker)' }
  Add-Finding 'set-aside.pending.json' 'interrupted_recovery' $true "a registry set-aside into recovered/$md was interrupted: complete or roll it back (explicit confirmation)" ''
}
if (-not (Test-Path -LiteralPath $pk)) { Add-Finding 'packages_root' 'fresh' $false 'package root does not exist yet' '' }
elseif (-not $haveDb) {
  foreach ($c in @(@('packages.db-wal', $wal), @('packages.db-shm', $shm), @('packages.db-journal', $jnl))) {
    if (Test-Path -LiteralPath $c[1] -PathType Leaf) { Add-Finding $c[0] 'incomplete' $true 'registry companion file(s) exist without packages.db (never adopted, reset or deleted)' $c[1]; break }
  }
}
elseif ((Test-Path -LiteralPath $jnl -PathType Leaf) -and (Get-Item -LiteralPath $jnl).Length -gt 0) {
  Add-Finding 'packages.db-journal' 'incomplete' $true 'a hot rollback journal exists beside packages.db' ''
}
else {
  $len = (Get-Item -LiteralPath $db).Length
  $h = $(if ($len -gt 0) { Read-Head $db 65536 } else { New-Object byte[] 0 })
  $walInvalid = $false
  $magic = $(if ($h.Length -ge 15) { [Text.Encoding]::ASCII.GetString($h, 0, 15) } else { '' })
  if ($len -gt 0 -and ($h.Length -lt 100 -or $magic -ne 'SQLite format 3')) { Add-Finding 'packages.db' 'corrupt' $true 'not an SQLite database or truncated header' $db }
  else {
    $psz = 0
    if ($len -gt 0) { $psz = ([int]$h[16] -shl 8) -bor $h[17]; if ($psz -eq 1) { $psz = 65536 } }
    if ($len -gt 0 -and ($psz -lt 512 -or ($psz -band ($psz - 1)))) { Add-Finding 'packages.db' 'corrupt' $true 'invalid page size' $db }
    elseif ($len -gt 0 -and ($len % $psz)) { Add-Finding 'packages.db' 'incomplete' $true 'size is not a whole number of pages (truncated copy)' $db }
    else {
      $w = Read-WalPage1 $wal $psz
      $walInvalid = $w.state -eq 'invalid'
      $page = $null; $src = ''
      if ($w.state -eq 'ambiguous') { Add-Finding 'packages.db-wal' 'unknown' $true 'packages.db-wal cannot be inspected reliably' $wal }
      else {
        if ($null -ne $w.page1) { $page = $w.page1; $src = ' (committed state in packages.db-wal)' }
        elseif ($len -gt 0) { $page = $h[0..([Math]::Min($psz, $h.Length) - 1)] }
        if ($null -eq $page) { Add-Finding 'packages.db' 'fresh' $false 'empty file' $db }
        else {
          $uv = Get-Be32 $page 60
          if ($uv -gt 3) { Add-Finding 'packages.db' 'newer_unsupported' $true "registry schema $uv is newer than build schema 3$src" $db }
          elseif ($uv -eq 0) {
            if ((Has-Text $page 'installed(id TEXT, version TEXT, class TEXT') -and (Has-Text $page 'txlog(')) {
              Add-Finding 'packages.db' 'foreign_prototype' $true "created by the Phase 01 unified-foundation prototype (meta/installed/active/pins/txlog)$src" $db
            } elseif (Has-Text $page 'CREATE TABLE') { Add-Finding 'packages.db' 'unknown' $true "SQLite tables without a registry schema version$src" $db }
            else { Add-Finding 'packages.db' 'fresh' $false 'no schema yet' $db }
          }
          elseif (-not (Has-Text $page 'pkgreg_meta')) { Add-Finding 'packages.db' 'unknown' $true "schema version set but registry tables missing$src" $db }
          elseif ($uv -lt 3) { Add-Finding 'packages.db' 'older_supported' $false "registry schema $uv (migrated by the build)$src" $db }
          else { Add-Finding 'packages.db' 'current' $false "registry schema 3$src" $db }
        }
      }
      if ($walInvalid -and -not $findings[$findings.Count - 1].blocks_open) {
        Add-Finding 'packages.db-wal' 'incomplete' $true 'packages.db-wal has an invalid header beside a usable packages.db (refused untouched)' $wal
      }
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
