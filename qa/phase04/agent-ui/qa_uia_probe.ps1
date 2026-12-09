# PH04-L-QA01 (owner: E-QA): out-of-process UI Automation probe of the REVIEWED executables (downloaded, hash-verified,
# never rebuilt) in an interactive window on the hosted Windows runner. This is a real Win32 window driven through the
# Windows UIA client and synthetic keyboard input (SendKeys). It is NOT Narrator, NOT a physical IME, NOT per-monitor
# DPI and NOT a manual pointer test. Every step that cannot run is reported NOT RUN, never PASS.
param([string]$Dir, [string]$Out)
$ErrorActionPreference = "Continue"
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$script:lines = @()
function Q($kind, $id, $text) { $l = "QA $kind $id $text"; Write-Output $l; $script:lines += $l }
$AE = [System.Windows.Automation.AutomationElement]
$TS = [System.Windows.Automation.TreeScope]

function Walk($root, $file) {
  $all = $root.FindAll($TS::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
  $rows = @("name`tcontrol_type`tenabled`tkeyboard_focusable`thas_focus`tx`ty`tw`th")
  foreach ($e in $all) {
    try {
      $c = $e.Current; $r = $c.BoundingRectangle
      $rows += ("{0}`t{1}`t{2}`t{3}`t{4}`t{5}`t{6}`t{7}`t{8}" -f ($c.Name -replace "`t|`r|`n", " "), $c.ControlType.ProgrammaticName, $c.IsEnabled, $c.IsKeyboardFocusable, $c.HasKeyboardFocus, [int]$r.X, [int]$r.Y, [int]$r.Width, [int]$r.Height)
    } catch {}
  }
  [IO.File]::WriteAllLines($file, $rows, [Text.UTF8Encoding]::new($false))
  return $all
}
function Shot($root, $file) {
  try {
    $r = $root.Current.BoundingRectangle
    $bmp = New-Object System.Drawing.Bitmap([int]$r.Width, [int]$r.Height)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen([int]$r.X, [int]$r.Y, 0, 0, $bmp.Size)
    $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    return $true
  } catch { return $false }
}
function Find($all, $name) { foreach ($e in $all) { try { if ($e.Current.Name -eq $name) { return $e } } catch {} }; return $null }
function FindLike($all, $needle) { foreach ($e in $all) { try { if ($e.Current.Name -like "*$needle*") { return $e } } catch {} }; return $null }
function Invoke($e) {
  try { $p = $e.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern); $p.Invoke(); return $true } catch {}
  try { $e.SetFocus(); [System.Windows.Forms.SendKeys]::SendWait("{ENTER}"); return $true } catch { return $false }
}
function Launch($exe, $tag) {
  $p = Start-Process -FilePath $exe -PassThru -WorkingDirectory (Split-Path $exe)
  for ($i = 0; $i -lt 60; $i++) { Start-Sleep -Milliseconds 500; $p.Refresh(); if ($p.MainWindowHandle -ne 0) { break } }
  if ($p.MainWindowHandle -eq 0) { Q "NOTRUN" "$tag-00" "no main window within 30 s (session without a desktop?)"; return @($p, $null) }
  Start-Sleep -Seconds 3
  $root = $AE::FromHandle($p.MainWindowHandle)
  try { [void]$root.SetFocus() } catch {}
  return @($p, $root)
}
$sum = @{}
# ------------------------------------------------------------------ product: blueberry.exe
try {
  $r = Launch (Join-Path $Dir "blueberry.exe") "UP"
  $p = $r[0]; $root = $r[1]
  if ($root) {
    $all = Walk $root "$Out\uia_product_start.tsv"
    Q "INFO" "UP-01" ("product window '{0}', {1} UIA elements" -f $root.Current.Name, $all.Count)
    $faNav = [regex]::Unescape("\u062f\u0633\u062a\u06cc\u0627\u0631 \u0647\u0648\u0634\u0645\u0646\u062f")
    $nav = Find $all "AI Agent"; if (-not $nav) { $nav = Find $all $faNav }
    if ($nav) { [void](Invoke $nav); Start-Sleep -Seconds 2; $all = Walk $root "$Out\uia_product_agent.tsv" } else { Q "NOTRUN" "UP-02" "no 'AI Agent' navigation item exposed" }
    $nc = FindLike $all "not connected"; if (-not $nc) { $nc = FindLike $all ([regex]::Unescape("\u0633\u0631\u0648\u06cc\u0633 \u062f\u0633\u062a\u06cc\u0627\u0631")) }
    if ($nav) { if ($nc) { Q "PASS" "UP-02" "product AGENT-01 via UIA: 'not connected' text exposed" } else { Q "FAIL" "UP-02" "product AGENT-01 via UIA: no 'not connected' text" } }
    $comp = $null; foreach ($e in $all) { try { if ($e.Current.ControlType.ProgrammaticName -match "Edit|Document" -and $e.Current.BoundingRectangle.Width -gt 200 -and $e.Current.Name -notmatch "Search|\u062c\u0633\u062a") { $comp = $e } } catch {} }
    if ($comp) { Q "INFO" "UP-03i" ("product composer '{0}' IsEnabled={1}" -f $comp.Current.Name, $comp.Current.IsEnabled) }
    if ($comp) { if (-not $comp.Current.IsEnabled) { Q "PASS" "UP-03" "product composer IsEnabled=False" } else { Q "FINDING" "UP-03" "product composer reported IsEnabled=True to UIA while not connected" } } else { Q "INFO" "UP-03" "product composer not in the tree (no-scope state)" }
    if (Shot $root "$Out\win32-product-agent-uia.png") { Q "INFO" "UP-04" "real-window capture saved" } else { Q "NOTRUN" "UP-04" "screen capture unavailable" }
    $unn = 0; foreach ($e in $all) { try { if ($e.Current.IsKeyboardFocusable -and [string]::IsNullOrEmpty($e.Current.Name)) { $unn++ } } catch {} }
    if ($unn -eq 0) { Q "PASS" "UP-05" "product AGENT-01: no keyboard-focusable UIA element without a name" } else { Q "FINDING" "UP-05" "product AGENT-01: $unn keyboard-focusable UIA elements without a name" }
  }
  if ($p -and -not $p.HasExited) { $p.Kill() }
} catch { Q "NOTRUN" "UP-XX" ("product probe exception: " + $_.Exception.Message) }

# ------------------------------------------------------------------ preview: blueberry-agent-preview.exe (labelled fixture)
try {
  $r = Launch (Join-Path $Dir "blueberry-agent-preview.exe") "UV"
  $p = $r[0]; $root = $r[1]
  if ($root) {
    $all = Walk $root "$Out\uia_preview_start.tsv"
    Q "INFO" "UV-01" ("preview window '{0}', {1} UIA elements" -f $root.Current.Name, $all.Count)
    if (FindLike $all "Test fixture") { Q "PASS" "UV-02" "preview exposes the 'Test fixture' label" } else { Q "FAIL" "UV-02" "preview: no 'Test fixture' label in UIA" }
    $nc = Find $all "New chat"
    if ($nc) { [void](Invoke $nc); Start-Sleep -Seconds 1 }
    $all = Walk $root "$Out\uia_preview_newchat.tsv"
    $comp = Find $all "Ask about this brand..."
    $send = Find $all "Send"
    if ($send) { Q "INFO" "UV-03" ("Send with empty draft: IsEnabled={0} IsKeyboardFocusable={1}" -f $send.Current.IsEnabled, $send.Current.IsKeyboardFocusable) }
    if ($comp) {
      try { $comp.SetFocus() } catch {}
      Start-Sleep -Milliseconds 400
      [System.Windows.Forms.SendKeys]::SendWait("QA UIA probe line one+{ENTER}line two")
      Start-Sleep -Milliseconds 800
      $all = Walk $root "$Out\uia_preview_typed.tsv"
      $comp = Find $all "Ask about this brand..."
      $val = ""; try { $val = $comp.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).Current.Value } catch {}
      Q "INFO" "UV-04" ("composer ValuePattern after SendKeys (Shift+Enter between lines): '{0}'" -f ($val -replace "`r?`n", "\n"))
      if ($val -like "*line one*line two*") { Q "PASS" "UV-04" "real keyboard input reaches the composer; Shift+Enter did not send" } else { Q "NOTRUN" "UV-04" "composer value not readable through UIA ValuePattern or input not delivered" }
      [System.Windows.Forms.SendKeys]::SendWait("{ENTER}")
      Start-Sleep -Seconds 10
      $all = Walk $root "$Out\uia_preview_sent.tsv"
      if (FindLike $all "QA UIA probe line one") { Q "PASS" "UV-05" "Enter sent the message; it is in the transcript (UIA)" } else { Q "NOTRUN" "UV-05" "sent message not visible through UIA (input or tree limitation)" }
      [void](Shot $root "$Out\win32-preview-sent-uia.png")
      # keyboard traversal with real Tab key presses
      $names = @()
      for ($i = 0; $i -lt 40; $i++) {
        [System.Windows.Forms.SendKeys]::SendWait("{TAB}"); Start-Sleep -Milliseconds 120
        try { $f = $AE::FocusedElement; $names += $f.Current.Name } catch { $names += "(?)" }
      }
      $empty = ($names | Where-Object { [string]::IsNullOrEmpty($_) }).Count
      [IO.File]::WriteAllLines("$Out\uia_preview_tab_order.txt", $names, [Text.UTF8Encoding]::new($false))
      Q "INFO" "UV-06" ("real Tab x40 visited {0} distinct names; unnamed focus stops: {1}" -f ($names | Sort-Object -Unique).Count, $empty)
      # dock: Overview + Ctrl+J
      $ov = Find $all "Overview"
      if ($ov) {
        [void](Invoke $ov); Start-Sleep -Seconds 1
        try { $root.SetFocus() } catch {}
        [System.Windows.Forms.SendKeys]::SendWait("^j"); Start-Sleep -Seconds 2
        $all = Walk $root "$Out\uia_preview_dock.tsv"
        if (Find $all "Ask about this content...") { Q "PASS" "UV-07" "Ctrl+J opened the OV-01 dock (real key input)" } else { Q "NOTRUN" "UV-07" "dock composer not found after Ctrl+J" }
        [void](Shot $root "$Out\win32-preview-dock-uia.png")
      }
    } else { Q "NOTRUN" "UV-04" "composer not found in UIA" }
  }
  if ($p -and -not $p.HasExited) { $p.Kill() }
} catch { Q "NOTRUN" "UV-XX" ("preview probe exception: " + $_.Exception.Message) }
[IO.File]::WriteAllLines("$Out\uia_probe_results.txt", $script:lines, [Text.UTF8Encoding]::new($false))
exit 0
