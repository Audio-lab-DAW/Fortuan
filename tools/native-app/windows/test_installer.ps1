# Installs Fortuan-Windows-Setup.exe as a user would, without a window, and looks at what it left on the PC; then removes it.
#   pwsh tools/native-app/windows/test_installer.ps1 -Installer dist/Fortuan-Windows-Setup.exe -Out <dir> [-Name Fortuan] [-Shots]
# -Line: a filled-in install.ps1 to try as well.
# -Shots also opens the real installer once and saves pictures of its pages (needs a desktop; a failure there only warns).
param([Parameter(Mandatory)][string]$Installer, [string]$Out = "installer-test", [string]$Name = "Fortuan", [switch]$Shots, [string]$Line = "")
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Installer = (Resolve-Path $Installer).Path
$script:fails = 0
function Check([string]$what, [bool]$ok) { if ($ok) { "ok    $what" } else { "FAIL  $what"; $script:fails++ } }
# the installer and the uninstaller each run from a copy in the temporary folder, under another name
function Clear-Windows { Get-Process | Where-Object { $_.Name -match '^(Fortuan-Windows|unins\d|_unins|_iu|is-)' } | Stop-Process -Force -ErrorAction SilentlyContinue }
function Run([string]$file, [string[]]$a, [int]$seconds = 90) {
  $p = Start-Process $file -ArgumentList $a -PassThru
  if (-not $p.WaitForExit($seconds * 1000)) { $p.Kill(); Clear-Windows; return -999 }
  return $p.ExitCode
}
$app = Join-Path $env:LOCALAPPDATA "Programs\$Name"
$exe = Join-Path $app 'Fortuan Native.exe'
$start = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs\$Name.lnk"
$desk = Join-Path ([Environment]::GetFolderPath('Desktop')) "$Name.lnk"
$unKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{1D1F54B1-8C46-4AAA-A85C-72A0E8ABECE4}_is1'
$silent = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-'

"$(Get-Date -Format HH:mm:ss) --- install"
Check 'the installer ends with 0' ((Run $Installer ($silent + "/LOG=`"$Out\install.log`"")) -eq 0)
Check "the program is in $app" (Test-Path $exe)
Check 'no administrator was needed: nothing in Program Files' (-not (Test-Path (Join-Path $env:ProgramFiles $Name)))
Check 'the benchmark songs came along' (Test-Path (Join-Path $app 'bench'))
$singer = Join-Path $app 'fortuan-singer.exe'   # builds from before it have none
if (Test-Path $singer) { Check 'the program that sings starts (it says how it is used and ends with 2)' ((Run $singer @('-') 60) -eq 2) }
Check 'Start menu entry' (Test-Path $start)
Check 'desktop shortcut' (Test-Path $desk)
$un = Get-ItemProperty $unKey -ErrorAction SilentlyContinue
$version = (Get-Item $exe -ErrorAction SilentlyContinue).VersionInfo.ProductVersion
Check "Apps list: name $Name" ($un.DisplayName -eq $Name)
Check "Apps list: version $version" ($un.DisplayVersion -eq $version -and $version)
Check 'Apps list: an icon and a way to remove it' ($un.DisplayIcon -and $un.UninstallString)
$cmd = (Get-ItemProperty 'HKCU:\Software\Classes\Fortuan.Song\shell\open\command' -ErrorAction SilentlyContinue).'(default)'
Check 'a .421 opens with the installed program' ($cmd -eq "`"$exe`" `"%1`"")
Check '.421 names Fortuan' ($null -ne (Get-ItemProperty 'HKCU:\Software\Classes\.421\OpenWithProgids' -ErrorAction SilentlyContinue).'Fortuan.Song')
$linkKey = 'HKCU:\Software\Classes\fortuan'
$link = Get-Item -LiteralPath $linkKey -ErrorAction SilentlyContinue
Check 'Fortuan is a URL protocol for this user' ($null -ne $link -and $link.GetValueNames() -contains 'URL Protocol')
$linkCmd = (Get-ItemProperty "$linkKey\shell\open\command" -ErrorAction SilentlyContinue).'(default)'
Check 'a link uses the installed program and its link argument' ($linkCmd -eq "`"$exe`" --open-link `"%1`"")
"$(Get-Date -Format HH:mm:ss) --- the installed program runs"
# the short start an update makes before it trusts a new version. Not --selftest: its Direct3D check is made on this same program
# before it is published (native-ui.yml), and here, right before the next install, it left 6 of 18 of GitHub's Windows machines
# standing still for good; with this start none of 18 did (trial of 28 Dec 2026)
$code = Run $exe @('--update-probe', "`"$Out\probe.txt`"") 60
$said = "$(Get-Content "$Out\probe.txt" -ErrorAction SilentlyContinue)".Trim()
Check "it starts and names its version: $said (ended with $code)" ($code -eq 0 -and $version -and $said.Split(' ')[0] -eq $version)
"$(Get-Date -Format HH:mm:ss) --- install again over it (an update by installer)"
Set-Content (Join-Path $app 'added-by-an-update.txt') 'x'
Check 'the installer ends with 0' ((Run $Installer ($silent + "/LOG=`"$Out\again.log`"")) -eq 0)
Check 'still one entry in the Apps list' (@(Get-ChildItem 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall' | Where-Object { (Get-ItemProperty $_.PSPath).DisplayName -eq $Name }).Count -eq 1)
"$(Get-Date -Format HH:mm:ss) --- without the two tick boxes"
Check 'the installer ends with 0' ((Run $Installer ($silent + '/DESKTOP=0' + '/SONGS=0')) -eq 0)
Check 'links stay registered with song association off' (Test-Path "$linkKey\shell\open\command")
Check 'the desktop shortcut of before stays (only Uninstall removes it)' (Test-Path $desk)

if ($Line) {
  "$(Get-Date -Format HH:mm:ss) --- the line for PowerShell"
  Get-Content $Line -Raw | Invoke-Expression
  Check 'it installed Fortuan' (Test-Path $exe)
  Start-Sleep 5
  $open = @(Get-Process | Where-Object { $_.Path -eq $exe })
  Check 'and opened it' ($open.Count -gt 0)
  $open | Stop-Process -Force; Start-Sleep 3
}

if ($Shots) {
  "$(Get-Date -Format HH:mm:ss) --- pictures of the real installer"
  try {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    function Shot([string]$name) {
      $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
      $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
      $g = [System.Drawing.Graphics]::FromImage($bmp)
      $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
      $bmp.Save("$Out\$name.png"); $g.Dispose(); $bmp.Dispose()
    }
    # Ilja, 26 Dec 2026: text on top of text must never happen in an installer. Looks at the real window's parts, by Windows'
    # own list of them: UI Automation does not know Inno's controls.
    Add-Type @"
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class Parts {
  public struct R { public int L, T, Rt, B; }
  public class P { public string Class, Text; public int X, Y, W, H; public bool Leaf; public IntPtr Handle; }
  delegate bool Each(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(Each f, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, Each f, IntPtr l);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint what);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, StringBuilder l, uint flags, uint ms, out IntPtr got);
  static P Of(IntPtr h) {
    var c = new StringBuilder(256); GetClassName(h, c, 256);
    var t = new StringBuilder(1024); IntPtr got; SendMessageTimeout(h, 0x000D, (IntPtr)1024, t, 2, 1000, out got);
    R r; GetWindowRect(h, out r);
    return new P { Class = c.ToString(), Text = t.ToString(), X = r.L, Y = r.T, W = r.Rt - r.L, H = r.B - r.T, Leaf = GetWindow(h, 5) == IntPtr.Zero, Handle = h };
  }
  public static List<P> Windows() { var l = new List<P>(); EnumWindows((h, x) => { if (IsWindowVisible(h)) l.Add(Of(h)); return true; }, IntPtr.Zero); return l; }
  public static List<P> In(IntPtr top) { var l = new List<P>(); EnumChildWindows(top, (h, x) => { if (IsWindowVisible(h)) l.Add(Of(h)); return true; }, IntPtr.Zero); return l; }
}
"@
    function Crowded([string]$class, [string]$page, [string[]]$words) {
      $win = [Parts]::Windows() | Where-Object { $_.Class -eq $class } | Select-Object -First 1
      if (-not $win) { Check "$page is on the screen" $false; return }
      $parts = @([Parts]::In($win.Handle) | Where-Object { $_.Leaf -and $_.Text -and $_.W -gt 1 -and $_.H -gt 1 })
      $bad = @()
      foreach ($e in $parts) {
        '      {0,-18} {1,4},{2,4} {3,4}x{4,-3} {5}' -f $e.Class, ($e.X - $win.X), ($e.Y - $win.Y), $e.W, $e.H, $e.Text | Out-Host
        if ($e.X -lt $win.X -or $e.Y -lt $win.Y -or $e.X + $e.W -gt $win.X + $win.W -or $e.Y + $e.H -gt $win.Y + $win.H) { $bad += "outside: $($e.Text)" }
      }
      for ($i = 0; $i -lt $parts.Count; $i++) { for ($j = $i + 1; $j -lt $parts.Count; $j++) {
        $a = $parts[$i]; $b = $parts[$j]
        $w = [Math]::Min($a.X + $a.W, $b.X + $b.W) - [Math]::Max($a.X, $b.X); $h = [Math]::Min($a.Y + $a.H, $b.Y + $b.H) - [Math]::Max($a.Y, $b.Y)
        if ($w -gt 2 -and $h -gt 2) { $bad += "$($a.Text) / $($b.Text)" } } }
      foreach ($t in $words) { if (-not ($parts | Where-Object { $_.Text.Replace('&', '') -like "*$t*" })) { $bad += "missing: $t" } }
      Check "$page`: $($parts.Count) parts, nothing on top of another$(if ($bad) { ': ' + ($bad -join '; ') })" ($parts.Count -ge $words.Count -and -not $bad)
    }
    $p = Start-Process $Installer -ArgumentList '/SP-' -PassThru
    Start-Sleep 6; Shot '1-welcome'; Crowded 'TWizardForm' 'the first page' 'Folder', 'Browse', 'Shortcut on the desktop', 'Open songs', 'Licence', 'Install', 'Cancel'
    $shell = New-Object -ComObject WScript.Shell
    $null = $shell.AppActivate($p.Id); Start-Sleep 1
    [System.Windows.Forms.SendKeys]::SendWait('%i'); Start-Sleep 1; Shot '2-installing'
    Start-Sleep 25; Shot '3-done'; Crowded 'TWizardForm' 'the last page' 'is installed', 'Finish'
    Clear-Windows; Start-Sleep 2
    Start-Process (Join-Path $app 'unins000.exe')
    Start-Sleep 5; Shot '4-uninstall'; Crowded 'TSetupForm' 'the question of Uninstall' 'Remove', 'Also remove my settings', 'always stay', 'Cancel'
    [System.Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep 3
    $left = @(Get-Process | Where-Object { $_.Name -match '^(unins\d|_unins|_iu)' })
    Check "Esc closes the question$(if ($left) { ': ' + ($left.Name -join ', ') + ' still runs' })" ($left.Count -eq 0)
    Clear-Windows
    Check 'Cancel leaves Fortuan alone' (Test-Path $exe)
    "saved: $((Get-ChildItem $Out -Filter *.png).Name -join ', ')"
  } catch { "::warning::no pictures: $_" }
}

"$(Get-Date -Format HH:mm:ss) --- remove"
$mine = Join-Path $env:APPDATA 'Fortuan Native'
New-Item -ItemType Directory -Force "$mine\autosave" | Out-Null
foreach ($f in 'settings.json', 'autosave\kept.421') { if (-not (Test-Path "$mine\$f")) { Set-Content "$mine\$f" '{}' } }
$uninstaller = Join-Path $app 'unins000.exe'
Check 'Uninstall ends with 0' ((Run $uninstaller ($silent + '/SETTINGS')) -eq 0)
Start-Sleep 3  # the uninstaller deletes itself from a copy after it ended
Check 'the folder is gone, with what an update had added' (-not (Test-Path $app))
Check 'Start menu entry gone' (-not (Test-Path $start))
Check 'desktop shortcut gone' (-not (Test-Path $desk))
Check 'gone from the Apps list' (-not (Test-Path $unKey))
Check '.421 no longer opens with it' (-not (Test-Path 'HKCU:\Software\Classes\Fortuan.Song'))
Check 'Fortuan links are unregistered' (-not (Test-Path $linkKey))
Check 'the settings are gone, as the tick box says' (-not (Test-Path "$mine\settings.json"))
Check 'unsaved songs stay' (Test-Path "$mine\autosave\kept.421")
"$(Get-Date -Format HH:mm:ss) --- once more, without the tick box"
$null = Run $Installer $silent; Set-Content "$mine\settings.json" '{}'; $null = Run $uninstaller $silent; Start-Sleep 3
Check 'the program is gone and the settings stay' ((-not (Test-Path $app)) -and (Test-Path "$mine\settings.json"))
"$script:fails failed"
exit ([int]($script:fails -gt 0))
