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
"$(Get-Date -Format HH:mm:ss) --- the installed program runs"
$code = Run $exe @('--selftest', "$Out\gpu") 300
Check "its own check passes (ended with $code)" ($code -eq 0 -and (Test-Path "$Out\gpu\summary.json"))
"$(Get-Date -Format HH:mm:ss) --- install again over it (an update by installer)"
Set-Content (Join-Path $app 'added-by-an-update.txt') 'x'
Check 'the installer ends with 0' ((Run $Installer ($silent + "/LOG=`"$Out\again.log`"")) -eq 0)
Check 'still one entry in the Apps list' (@(Get-ChildItem 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall' | Where-Object { (Get-ItemProperty $_.PSPath).DisplayName -eq $Name }).Count -eq 1)
"$(Get-Date -Format HH:mm:ss) --- without the two tick boxes"
Check 'the installer ends with 0' ((Run $Installer ($silent + '/DESKTOP=0' + '/SONGS=0')) -eq 0)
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
    Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
    # Ilja, 26 Dec 2026: text on top of text must never happen in an installer. Looks at the real window's parts.
    function Crowded([string]$title, [string]$page) {
      $A = [System.Windows.Automation.AutomationElement]
      $wins = $A::RootElement.FindAll('Children', [System.Windows.Automation.Condition]::TrueCondition) | Where-Object { $_.Current.Name -like $title }
      # Inno's own window of the same name has no size: the real one is the largest
      $wins = @($wins | Sort-Object { $r = $_.Current.BoundingRectangle; if ($r.IsEmpty) { 0 } else { -$r.Width * $r.Height } })
      foreach ($w in $wins) { '      window {0} "{1}" {2}' -f $w.Current.ClassName, $w.Current.Name, $w.Current.BoundingRectangle | Out-Host }
      if (-not $wins) { Check "$page is on the screen" $false; return }
      $parts = @($wins[0].FindAll('Descendants', [System.Windows.Automation.Condition]::TrueCondition) | Where-Object {
        -not $_.Current.IsOffscreen -and $_.Current.BoundingRectangle.Width -gt 1 -and $_.Current.ControlType.ProgrammaticName -match 'Text|Button|CheckBox|Edit' -and
        $_.FindFirst('Children', [System.Windows.Automation.Condition]::TrueCondition) -eq $null })
      $frame = $wins[0].Current.BoundingRectangle; $bad = @()
      foreach ($e in $parts) { $r = $e.Current.BoundingRectangle; "      {0,-9} {1,4},{2,4} {3,4}x{4,-3} {5}" -f ($e.Current.ControlType.ProgrammaticName -replace 'ControlType.', ''), ($r.X - $frame.X), ($r.Y - $frame.Y), $r.Width, $r.Height, $e.Current.Name | Out-Host; if (-not $frame.Contains($r)) { $bad += "outside: $($e.Current.Name)" } }
      for ($i = 0; $i -lt $parts.Count; $i++) { for ($j = $i + 1; $j -lt $parts.Count; $j++) {
        $x = [System.Windows.Rect]::Intersect($parts[$i].Current.BoundingRectangle, $parts[$j].Current.BoundingRectangle)
        if (-not $x.IsEmpty -and $x.Width -gt 2 -and $x.Height -gt 2) { $bad += "$($parts[$i].Current.Name) / $($parts[$j].Current.Name)" } } }
      Check "$page`: $($parts.Count) parts, nothing on top of another$(if ($bad) { ': ' + ($bad -join '; ') })" ($parts.Count -gt 3 -and -not $bad)
    }
    $p = Start-Process $Installer -ArgumentList '/SP-' -PassThru
    Start-Sleep 6; Shot '1-welcome'; Crowded "*$Name*" 'the first page'
    $shell = New-Object -ComObject WScript.Shell
    $null = $shell.AppActivate($p.Id); Start-Sleep 1
    [System.Windows.Forms.SendKeys]::SendWait('%i'); Start-Sleep 1; Shot '2-installing'
    Start-Sleep 25; Shot '3-done'; Crowded "*$Name*" 'the last page'
    Clear-Windows; Start-Sleep 2
    Start-Process (Join-Path $app 'unins000.exe')
    Start-Sleep 5; Shot '4-uninstall'; Crowded $Name 'the question of Uninstall'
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
Check 'the settings are gone, as the tick box says' (-not (Test-Path "$mine\settings.json"))
Check 'unsaved songs stay' (Test-Path "$mine\autosave\kept.421")
"$(Get-Date -Format HH:mm:ss) --- once more, without the tick box"
$null = Run $Installer $silent; Set-Content "$mine\settings.json" '{}'; $null = Run $uninstaller $silent; Start-Sleep 3
Check 'the program is gone and the settings stay' ((-not (Test-Path $app)) -and (Test-Path "$mine\settings.json"))
"$script:fails failed"
exit ([int]($script:fails -gt 0))
