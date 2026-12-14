# PRV-R02-D01 - installed-application acceptance of SET-02 Packages & resources (Windows PowerShell 5.1, test-only).
# Drives the INSTALLED blueberry.exe from OUTSIDE the process through Microsoft UI Automation (System.Windows.Automation),
# the way an assistive-technology client or a tester would: navigate Settings > Packages & resources, use the native
# folder and file pickers, type the folder path, Check, Import, confirm/keep a removal, provoke the registry's dependency
# refusal, cancel an import, retry, restart. Every case is decided by what the application's own accessibility tree shows
# (no private hook, no test seam). Writes CASE lines, a UIA name dump per step and window screenshots into -Ev.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Pkgs,      # folder holding the nine accepted identities (any depth <= 4)
    [Parameter(Mandatory = $true)][string]$PickManifest,   # module.media's manifest: its dependency (runtime.ffmpeg-min) is not beside it
    [Parameter(Mandatory = $true)][string]$EvDir   # not -Ev: that is the common -ErrorVariable alias
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W32 {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
'@
New-Item -ItemType Directory -Force $EvDir | Out-Null
$AE = [System.Windows.Automation.AutomationElement]
$TS = [System.Windows.Automation.TreeScope]
$True_ = [System.Windows.Automation.Condition]::TrueCondition
$script:fail = 0; $script:step = 0
$IDS = @(@('runtime.ffmpeg-min','8.1.4-bb.4'), @('module.media','1.1.1'), @('module.asr','1.1.0'), @('font.base','1.0.0'),
         @('bb.tpl.core','1.0.0'), @('bb.subtitle','1.1.0'), @('bb.director','0.8.2'), @('bb.materials.core','1.0.1'),
         @('bb.assets.interior','1.0.1'))

function Case($id, $ok, $detail) {
    $s = if ($ok) { 'PASS' } else { $script:fail++; 'FAIL' }
    "CASE $id $s $detail" | Tee-Object -Append -FilePath (Join-Path $EvDir 'cases.txt')
}
function Els { $script:root.FindAll($TS::Descendants, $True_) }
function Names {
    $o = @(); foreach ($e in (Els)) { try { $c = $e.Current; $o += ("{0}`t{1}`t{2}" -f $c.ControlType.ProgrammaticName, [int]$c.IsEnabled, $c.Name) } catch {} }
    return $o
}
function Dump($label) {
    $script:step++
    $n = '{0:D2}-{1}' -f $script:step, $label
    (Names) | Out-File -Encoding utf8 (Join-Path $EvDir "uia-$n.tsv")
    try {
        $r = New-Object W32+RECT; [void][W32]::GetWindowRect($script:hwnd, [ref]$r)
        $w = $r.R - $r.L; $h = $r.B - $r.T
        if ($w -gt 0 -and $h -gt 0) {
            $bmp = New-Object System.Drawing.Bitmap $w, $h; $g = [System.Drawing.Graphics]::FromImage($bmp)
            $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size); $bmp.Save((Join-Path $EvDir "shot-$n.png")); $g.Dispose(); $bmp.Dispose()
        }
    } catch {}
}
function Find([string]$name, [switch]$Prefix, [switch]$Contains, [int]$Sec = 30, [switch]$Invokable) {
    $until = (Get-Date).AddSeconds($Sec)
    do {
        foreach ($e in (Els)) {
            try {
                $n = $e.Current.Name
                $hit = if ($Prefix) { $n.StartsWith($name) } elseif ($Contains) { $n.Contains($name) } else { $n -eq $name }
                if ($hit) {
                    if (-not $Invokable) { return $e }
                    $p = $null; if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { return $e }
                }
            } catch {}
        }
        Start-Sleep -Milliseconds 200
    } while ((Get-Date) -lt $until)
    return $null
}
function Gone([string]$name, [int]$Sec = 30) {
    $until = (Get-Date).AddSeconds($Sec)
    do { if (-not (Find $name -Sec 0)) { return $true }; Start-Sleep -Milliseconds 250 } while ((Get-Date) -lt $until)
    return $false
}
function Actionable($e) {
    $p = $null
    if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { return $p }
    if ($e.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$p)) { return $p }   # nav rows
    return $null
}
function Press([string]$name, [int]$Sec = 30, [switch]$Prefix) {
    $until = (Get-Date).AddSeconds($Sec); $e = $null; $pat = $null
    do {
        $e = Find $name -Sec 0 -Prefix:$Prefix
        if ($e) { $pat = Actionable $e; if ($pat) { break } }
        Start-Sleep -Milliseconds 250
    } while ((Get-Date) -lt $until)
    if (-not $pat) { throw "no invokable/selectable element named '$name'" }
    if (-not $e.Current.IsEnabled) { throw "'$name' is disabled" }
    if ($pat -is [System.Windows.Automation.InvokePattern]) { $pat.Invoke() } else { $pat.Select() }
    Start-Sleep -Milliseconds 300
}
function EditNamed([string]$name) {   # the field itself (its label is a Text element with the same name)
    $c = New-Object System.Windows.Automation.AndCondition (New-Object System.Windows.Automation.PropertyCondition ($AE::NameProperty), $name), (New-Object System.Windows.Automation.PropertyCondition ($AE::ControlTypeProperty), ([System.Windows.Automation.ControlType]::Edit))
    return $script:root.FindFirst($TS::Descendants, $c)
}
function TypeInto([string]$name, [string]$text) {
    $ed = EditNamed $name
    if (-not $ed) { throw "no edit field named '$name'" }
    [void][W32]::SetForegroundWindow($script:hwnd); Start-Sleep -Milliseconds 200
    try { $ed.SetFocus() } catch {
        $r = $ed.Current.BoundingRectangle
        [void][W32]::SetCursorPos([int]($r.X + $r.Width / 2), [int]($r.Y + $r.Height / 2))
        [W32]::mouse_event(2, 0, 0, 0, [IntPtr]::Zero); [W32]::mouse_event(4, 0, 0, 0, [IntPtr]::Zero)
    }
    Start-Sleep -Milliseconds 300
    [System.Windows.Forms.SendKeys]::SendWait('^a'); [System.Windows.Forms.SendKeys]::SendWait('{BACKSPACE}')
    [System.Windows.Forms.SendKeys]::SendWait(($text -replace '([+^%~(){}\[\]])', '{$1}')); Start-Sleep -Milliseconds 300
}
# PRV-INT01: with PRV-R01 integrated, a clean profile opens the mandatory workspace setup (workspace + initial Brand,
# both named by the user) before the shell; later launches reopen the last valid workspace and Brand
function EnsureWorkspace {
    if (Find 'Set up your workspace' -Sec 15) {
        TypeInto 'Workspace name' 'PRV-INT01 probe'
        TypeInto 'Initial Brand name' 'Probe Brand'
        Press 'Create and open' 30
        if (-not (Gone 'Set up your workspace' 30)) { throw 'workspace setup did not complete' }
        Dump 'workspace-created'
    }
}
function Launch {
    $script:proc = Start-Process -FilePath $Exe -PassThru
    $until = (Get-Date).AddSeconds(90)
    while (-not $script:proc.HasExited -and $script:proc.MainWindowHandle -eq [IntPtr]::Zero -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 300; $script:proc.Refresh() }
    if ($script:proc.MainWindowHandle -eq [IntPtr]::Zero) { throw 'no main window' }
    $script:hwnd = $script:proc.MainWindowHandle
    [void][W32]::ShowWindow($script:hwnd, 3); [void][W32]::SetForegroundWindow($script:hwnd)
    $script:root = $AE::FromHandle($script:hwnd)
    EnsureWorkspace       # PRV-INT01: R01 asks for the initial workspace + named Brand on a clean profile first
    Press 'Packages' 60   # sidebar entry of SET-02 Packages & resources
    if (-not (Find 'Package folder or manifest' -Sec 20)) {
        Press 'Settings' 30; Press 'Packages & resources' 30
        if (-not (Find 'Package folder or manifest' -Sec 30)) { throw 'Packages screen did not open' }
    }
}
function NameSet {
    $h = New-Object 'System.Collections.Generic.HashSet[string]'
    foreach ($e in (Els)) { try { [void]$h.Add($e.Current.Name) } catch {} }
    return ,$h
}
function RowShown($id, $ver) { return (NameSet).Contains("Remove: $id $ver") }
function WaitRows([bool]$want, $list, [int]$Sec) {
    $until = (Get-Date).AddSeconds($Sec)
    do {
        $h = NameSet; $ok = $true
        foreach ($p in $list) { if ($h.Contains("Remove: $($p[0]) $($p[1])") -ne $want) { $ok = $false; break } }
        if ($ok) { return $true }; Start-Sleep -Milliseconds 500
    } while ((Get-Date) -lt $until)
    return $false
}
function CountRows($list) { $h = NameSet; $n = 0; foreach ($p in $list) { if ($h.Contains("Remove: $($p[0]) $($p[1])")) { $n++ } }; return $n }
function PathEdit {   # the field itself (its label is a Text element with the same name)
    $c = New-Object System.Windows.Automation.AndCondition (New-Object System.Windows.Automation.PropertyCondition ($AE::NameProperty), 'Package folder or manifest'), (New-Object System.Windows.Automation.PropertyCondition ($AE::ControlTypeProperty), ([System.Windows.Automation.ControlType]::Edit))
    return $script:root.FindFirst($TS::Descendants, $c)
}
function PathValue { $ed = PathEdit; $vp = $null; if ($ed -and $ed.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$vp)) { return $vp.Current.Value }; return '' }
function TypePath([string]$path) {
    $ed = PathEdit
    [void][W32]::SetForegroundWindow($script:hwnd); Start-Sleep -Milliseconds 200
    try { $ed.SetFocus() } catch {   # pointer fallback: click the field's centre (as a user would)
        $r = $ed.Current.BoundingRectangle
        [void][W32]::SetCursorPos([int]($r.X + $r.Width / 2), [int]($r.Y + $r.Height / 2))
        [W32]::mouse_event(2, 0, 0, 0, [IntPtr]::Zero); [W32]::mouse_event(4, 0, 0, 0, [IntPtr]::Zero)
    }
    Start-Sleep -Milliseconds 300
    [System.Windows.Forms.SendKeys]::SendWait('^a'); [System.Windows.Forms.SendKeys]::SendWait('{BACKSPACE}')
    $esc = ($path -replace '([+^%~(){}\[\]])', '{$1}')
    [System.Windows.Forms.SendKeys]::SendWait($esc); Start-Sleep -Milliseconds 400
    return (PathValue)
}
function TopDialog([string[]]$titles, [int]$Sec = 20) {   # a Win32 dialog (#32770) with one of these titles
    $until = (Get-Date).AddSeconds($Sec)
    do {
        foreach ($t in $titles) {
            $h = [W32]::FindWindowW('#32770', $t)
            if ($h -ne [IntPtr]::Zero) { return $AE::FromHandle($h) }
        }
        Start-Sleep -Milliseconds 300
    } while ((Get-Date) -lt $until)
    return $null
}
function DlgButton($d, [string]$aid, [string]$name) {   # press a dialog button: Invoke by id/name, else BM_CLICK on its HWND
    $c = New-Object System.Windows.Automation.AndCondition (New-Object System.Windows.Automation.PropertyCondition ($AE::ControlTypeProperty), ([System.Windows.Automation.ControlType]::Button)), (New-Object System.Windows.Automation.OrCondition (New-Object System.Windows.Automation.PropertyCondition ($AE::AutomationIdProperty), $aid), (New-Object System.Windows.Automation.PropertyCondition ($AE::NameProperty), $name))
    $b = $d.FindFirst($TS::Descendants, $c)
    if (-not $b) { return $false }
    $p = $null
    if ($b.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) { $p.Invoke(); return $true }
    $h = [IntPtr]$b.Current.NativeWindowHandle
    if ($h -ne [IntPtr]::Zero) { [void][W32]::SendMessageW($h, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero); return $true }   # BM_CLICK
    return $false
}
function ById($parent, [string]$aid) {
    $c = New-Object System.Windows.Automation.PropertyCondition ($AE::AutomationIdProperty), $aid
    return $parent.FindFirst($TS::Descendants, $c)
}

try {
    Launch
    Dump 'packages-screen'
    Case 'U01.packages_screen_sections' ([bool](Find 'Add packages from a folder' -Sec 5) -and [bool](Find 'Installed packages' -Sec 5) -and -not (Find 'Available packages' -Sec 0)) 'R02 sections shown; no second catalogue panel'
    Case 'U02.clean_profile_nothing_installed' ((CountRows $IDS) -eq 0) 'no registry rows before any import'

    # native folder picker: opens as a real Win32 dialog titled by the panel; Cancel leaves the field unchanged
    Press "Choose folder$([char]0x2026)"
    $d = TopDialog @('Browse For Folder', 'Add packages from a folder')
    $ok = [bool]$d
    if ($d) { Dump 'native-folder-picker'; if (-not (DlgButton $d '2' 'Cancel')) { [void][W32]::SetForegroundWindow([IntPtr]$d.Current.NativeWindowHandle); [System.Windows.Forms.SendKeys]::SendWait('{ESC}') } }
    Start-Sleep -Milliseconds 800
    Case 'U03.native_folder_picker_opens_and_cancels' ($ok -and -not (TopDialog @('Browse For Folder', 'Add packages from a folder') 2) -and [bool](Find 'Package folder or manifest' -Sec 5)) 'SHBrowseForFolder dialog, cancelled'

    # native file picker: choose module.media's manifest -> the field takes the chosen path
    Press "Choose file$([char]0x2026)"
    $d = TopDialog @('Add packages from a folder', 'Open')
    $picked = ''
    if ($d) {
        Dump 'native-file-picker'
        $set = $false
        try {
            $c = New-Object System.Windows.Automation.AndCondition (New-Object System.Windows.Automation.PropertyCondition ($AE::AutomationIdProperty), '1148'), (New-Object System.Windows.Automation.PropertyCondition ($AE::ControlTypeProperty), ([System.Windows.Automation.ControlType]::Edit))
            $fn = $d.FindFirst($TS::Descendants, $c); if (-not $fn) { $fn = ById $d '1148' }
            $vp = $null
            if ($fn -and $fn.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$vp)) { $vp.SetValue($PickManifest); $set = $true }
        } catch {}
        if ($set) { if (-not (DlgButton $d '1' 'Open')) { [void][W32]::SetForegroundWindow([IntPtr]$d.Current.NativeWindowHandle); [System.Windows.Forms.SendKeys]::SendWait('{ENTER}') } }
        else { [void][W32]::SetForegroundWindow([IntPtr]$d.Current.NativeWindowHandle); Start-Sleep -Milliseconds 500; [System.Windows.Forms.SendKeys]::SendWait(($PickManifest -replace '([+^%~(){}\[\]])', '{$1}') + '{ENTER}') }
        Start-Sleep -Milliseconds 1000
        $picked = PathValue
    }
    Case 'U04.native_file_picker_sets_path' ($picked -ieq $PickManifest) "field='$picked'"

    # dependency refusal at planning: module.media alone, runtime.ffmpeg-min is neither installed nor next to it
    Press 'Check'
    Start-Sleep -Seconds 3; Dump 'plan-media-alone'
    $imp = Find 'Import' -Sec 10 -Invokable
    $missing = [bool](Find 'Missing dependency' -Sec 5)
    Case 'U05.plan_refuses_missing_dependency' ($missing -or ($imp -and -not $imp.Current.IsEnabled)) "missing_dependency_badge=$missing import_enabled=$(if ($imp) { $imp.Current.IsEnabled } else { 'none' })"

    # the whole acquisition folder: nine accepted identities planned and imported in one job, rows appear in this session
    $typed = TypePath $Pkgs
    Case 'U06.folder_path_typed' ($typed -ieq $Pkgs) "field='$typed'"
    Press 'Check'
    $imp = $null; $until = (Get-Date).AddSeconds(60)
    do { $imp = Find 'Import' -Sec 2 -Invokable; if ($imp -and $imp.Current.IsEnabled) { break }; Start-Sleep -Milliseconds 500 } while ((Get-Date) -lt $until)
    Dump 'plan-nine'
    Case 'U07.plan_nine_ready' ([bool](Find 'Import (9)' -Sec 2) -or ($imp -and $imp.Current.IsEnabled)) 'Import enabled after Check'
    Press 'Import'
    $all = WaitRows $true $IDS 900
    Dump 'imported-nine'
    Case 'U08.import_nine_rows_same_session' $all 'every identity has its registry row without restart'
    Case 'U09.import_done_status' ([bool](Find 'Imported and verified:' -Prefix -Sec 10)) 'outcome line'

    # explicit remove confirmation: the row's Remove only asks; Keep leaves the package installed
    Press 'Remove: bb.assets.interior 1.0.1'
    $q = Find 'Remove bb.assets.interior 1.0.1?' -Sec 10
    $keep = Find 'Keep' -Sec 10 -Invokable
    Dump 'remove-confirm'
    Press 'Keep'
    Start-Sleep -Seconds 1
    Case 'U10.remove_asks_then_keep' (([bool]$q -or [bool]$keep) -and (RowShown 'bb.assets.interior' '1.0.1') -and -not (Find 'Keep' -Sec 0)) "confirmation shown (question_text=$([bool]$q) keep_button=$([bool]$keep)); Keep changed nothing"

    # dependency refusal by the registry: runtime.ffmpeg-min is needed by module.media
    Press 'Remove: runtime.ffmpeg-min 8.1.4-bb.4'
    [void](Find 'Remove runtime.ffmpeg-min 8.1.4-bb.4?' -Sec 10)
    Press 'Remove'
    $ref = Find 'Not changed:' -Prefix -Sec 60
    Dump 'remove-refused'
    Case 'U11.registry_refuses_dependency_removal' ([bool]$ref -and (RowShown 'runtime.ffmpeg-min' '8.1.4-bb.4')) "status='$(if ($ref) { $ref.Current.Name } else { '' })'"

    # confirmed removals refresh the list in this session (leaves first, then the stack under them)
    $chain = @(@('bb.assets.interior','1.0.1'), @('bb.materials.core','1.0.1'), @('module.asr','1.1.0'), @('module.media','1.1.1'), @('runtime.ffmpeg-min','8.1.4-bb.4'))
    $okc = $true
    foreach ($p in $chain) {
        Press "Remove: $($p[0]) $($p[1])" 60
        [void](Find "Remove $($p[0]) $($p[1])?" -Sec 10)
        Press 'Remove'
        if (-not (WaitRows $false @(, $p) 120)) { $okc = $false; break }
    }
    Dump 'removed-five'
    Case 'U12.confirmed_removal_rows_refresh' $okc 'five confirmed removals, each row gone in the same session'

    # cancellation: re-import the five (runtime.ffmpeg-min first, 7.9 MB) and cancel at once
    Press 'Check again' 30
    $imp = $null; $until = (Get-Date).AddSeconds(60)
    do { $imp = Find 'Import' -Sec 2 -Invokable; if ($imp -and $imp.Current.IsEnabled) { break }; Start-Sleep -Milliseconds 300 } while ((Get-Date) -lt $until)
    Press 'Import'
    $c = Find 'Cancel' -Sec 10 -Invokable
    if ($c) { $c.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
    $done = $null; $until = (Get-Date).AddSeconds(300)
    do {
        $done = Find 'Cancelled. Imported before cancelling:' -Prefix -Sec 1
        if (-not $done) { $done = Find 'Imported and verified:' -Prefix -Sec 1 }
    } while (-not $done -and (Get-Date) -lt $until)
    Start-Sleep -Seconds 2; Dump 'cancelled'
    $cn = ''; if ($done) { try { $cn = [string]$done.Current.Name } catch {} }
    if (-not $cn) { $cn = [string](@((Names) | Where-Object { $_ -match 'Cancelled\. Imported before cancelling:|Imported and verified:' }) | Select-Object -First 1) -replace '^.*\t', '' }
    $nshown = [int](CountRows $chain)
    $m = [regex]::Match($cn, 'cancelling:\s*(\d+)')
    $ok13 = $cn.StartsWith('Cancelled.') -and $m.Success -and ([int]$m.Groups[1].Value -eq $nshown) -and ($nshown -lt 5)
    Case 'U13.import_cancelled' $ok13 "status='$cn' rows_back=$nshown cancel_button_found=$([bool]$c)"

    # retry after cancel: plan again from the current registry, import the rest (the cancelled run offers Try again)
    if (Find 'Try again' -Sec 10 -Invokable) { Press 'Try again' 10 } else { Press 'Check again' 30 }
    $until = (Get-Date).AddSeconds(60)
    do { $imp = Find 'Import' -Sec 2 -Invokable; if ($imp -and $imp.Current.IsEnabled) { break }; Start-Sleep -Milliseconds 300 } while ((Get-Date) -lt $until)
    Press 'Import'
    Case 'U14.retry_after_cancel_all_nine' (WaitRows $true $IDS 600) 'nine rows again'
    Dump 'retried'

    # restart: a new process shows the same registry
    $script:proc.CloseMainWindow() | Out-Null
    if (-not $script:proc.WaitForExit(30000)) { $script:proc.Kill() }
    Launch
    Case 'U15.restart_persistent' (WaitRows $true $IDS 60) 'nine rows after restart'
    Dump 'restart'
} catch {
    Case 'U99.probe_error' $false (('line {0}: {1} :: {2}' -f $_.InvocationInfo.ScriptLineNumber, $_.InvocationInfo.Line.Trim(), $_.Exception.Message) -replace "`r?`n", ' ')
    try { Dump 'error' } catch {}
} finally {
    if ($script:proc -and -not $script:proc.HasExited) { $script:proc.CloseMainWindow() | Out-Null; if (-not $script:proc.WaitForExit(20000)) { $script:proc.Kill() } }
}
"SUMMARY installed-ui fail=$script:fail" | Tee-Object -Append -FilePath (Join-Path $EvDir 'cases.txt')
exit $script:fail
