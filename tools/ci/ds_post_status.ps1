# PH05-DS-I01: post "context<TAB>state<TAB>description" lines as commit statuses on the tested SHA (results readable
# without downloading artifacts). Best effort: a failed post never changes a job's outcome.
param([string]$Lines, [string]$Sha, [string]$Repo, [string]$RunUrl)
if (-not (Test-Path $Lines)) { Write-Host "no status lines ($Lines)"; exit 0 }
$h = @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = "application/vnd.github+json"; "X-GitHub-Api-Version" = "2022-11-28" }
foreach ($l in (Get-Content -Encoding utf8 $Lines)) {
  if (-not $l) { continue }
  $p = $l -split "`t", 3
  if ($p.Count -lt 3) { continue }
  $d = $p[2]; if ($d.Length -gt 139) { $d = $d.Substring(0, 139) }
  $body = @{ state = $p[1]; context = $p[0]; description = $d; target_url = $RunUrl } | ConvertTo-Json -Compress
  try { Invoke-RestMethod -Method Post -Uri "https://api.github.com/repos/$Repo/statuses/$Sha" -Headers $h -Body ([Text.Encoding]::UTF8.GetBytes($body)) -ContentType "application/json; charset=utf-8" | Out-Null; Write-Host "status $($p[0]) $($p[1])" }
  catch { Write-Host "status post failed for $($p[0]): $($_.Exception.Message)" }
}
exit 0
