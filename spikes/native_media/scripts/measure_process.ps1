# Runs one command and samples its memory every 50 ms (Phase 01R-C before/after benchmark).
# Same tool for the Phase 01A and 01R-C binaries so numbers are comparable.
#   pwsh measure_process.ps1 -Label NAME -Out result.json -Exe path.exe -ArgLine "a b c"
param(
  [Parameter(Mandatory)] [string] $Label,
  [Parameter(Mandatory)] [string] $Out,
  [Parameter(Mandatory)] [string] $Exe,
  [string] $ArgLine = "",
  [int] $TimeoutSec = 900
)
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $Exe
$psi.Arguments = $ArgLine
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.WorkingDirectory = Split-Path -Parent $Exe
$sw = [System.Diagnostics.Stopwatch]::StartNew()
$p = [System.Diagnostics.Process]::Start($psi)
$stdoutTask = $p.StandardOutput.ReadToEndAsync()
$stderrTask = $p.StandardError.ReadToEndAsync()
$maxWs = 0; $maxPriv = 0; $maxHandles = 0; $samples = 0
while (-not $p.HasExited) {
  try {
    $p.Refresh()
    if ($p.WorkingSet64 -gt $maxWs) { $maxWs = $p.WorkingSet64 }
    if ($p.PrivateMemorySize64 -gt $maxPriv) { $maxPriv = $p.PrivateMemorySize64 }
    if ($p.HandleCount -gt $maxHandles) { $maxHandles = $p.HandleCount }
    $samples++
  } catch {}
  if ($sw.Elapsed.TotalSeconds -gt $TimeoutSec) { $p.Kill(); break }
  Start-Sleep -Milliseconds 50
}
$p.WaitForExit()
$sw.Stop()
$peakWs = 0; try { $peakWs = $p.PeakWorkingSet64 } catch {}
$cpu = 0; try { $cpu = $p.TotalProcessorTime.TotalSeconds } catch {}
$r = [ordered]@{
  label = $Label; exe = (Split-Path -Leaf $Exe); args = $ArgLine; exit_code = $p.ExitCode
  wall_s = [math]::Round($sw.Elapsed.TotalSeconds, 3); cpu_s = [math]::Round($cpu, 3)
  peak_ws_mb = [math]::Round([math]::Max($peakWs, $maxWs) / 1MB, 1)
  sampled_max_private_mb = [math]::Round($maxPriv / 1MB, 1)
  sampled_max_handles = $maxHandles; samples = $samples
  stdout_tail = ($stdoutTask.Result -split "`n" | Select-Object -Last 3) -join " | "
  stderr_tail = ($stderrTask.Result -split "`n" | Select-Object -Last 3) -join " | "
}
$r | ConvertTo-Json -Compress | Set-Content -Encoding utf8 $Out
Get-Content $Out
