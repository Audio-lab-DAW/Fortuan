# lab: do the desktop shortcut and the taskbar take the new icon after the updater's own swap?
param([string]$Old, [string]$New, [string]$Out)
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $Out, work | Out-Null
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public class S { [DllImport("shell32.dll", CharSet=CharSet.Unicode)] public static extern void SHChangeNotify(int e, uint f, IntPtr a, IntPtr b);
 [DllImport("shell32.dll", CharSet=CharSet.Unicode, EntryPoint="SHChangeNotify")] public static extern void Path(int e, uint f, string a, IntPtr b); }
"@
$i = 0
function Shot([string]$name) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $s = New-Object System.Drawing.Bitmap 700, 400; $h = [System.Drawing.Graphics]::FromImage($s); $h.Clear([System.Drawing.Color]::Gray)
  $h.DrawImage($bmp, (New-Object System.Drawing.Rectangle 0,0,350,340), (New-Object System.Drawing.Rectangle 0,340,350,340), 'Pixel')
  $h.InterpolationMode='NearestNeighbor'; $h.DrawImage($bmp, (New-Object System.Drawing.Rectangle 400,0,240,240), (New-Object System.Drawing.Rectangle ([int]($b.Width/2+111)),($b.Height-48),48,48), 'Pixel'); $h.DrawImage($bmp, (New-Object System.Drawing.Rectangle 0,345,700,50), (New-Object System.Drawing.Rectangle ([int]($b.Width/2-350)),($b.Height-50),700,50), 'Pixel')
  $m = New-Object System.IO.MemoryStream; $s.Save($m, [System.Drawing.Imaging.ImageFormat]::Jpeg)
  "SHOT $name $([Convert]::ToBase64String($m.ToArray()))"
}
$app = "$env:LOCALAPPDATA\Programs\Fortuan"; $exe = "$app\Fortuan Native.exe"
Expand-Archive $Old work\old; Expand-Archive $New work\new
New-Item -ItemType Directory -Force $app | Out-Null
Copy-Item -Recurse -Force "$((Get-ChildItem work\old -Recurse -Filter 'Fortuan Native.exe').DirectoryName)\*" $app
$pay = (Get-ChildItem work\new -Recurse -Filter 'Fortuan Native.exe').DirectoryName
$sh = New-Object -ComObject WScript.Shell
$menu = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Fortuan.lnk"
foreach ($p in "$([Environment]::GetFolderPath('Desktop'))\Fortuan.lnk", $menu) { $l = $sh.CreateShortcut($p); $l.TargetPath = $exe; $l.WorkingDirectory = $app; $l.Save() }
# pinned to the taskbar through the layout policy
@"
<?xml version="1.0" encoding="utf-8"?>
<LayoutModificationTemplate xmlns="http://schemas.microsoft.com/Start/2014/LayoutModification" xmlns:defaultlayout="http://schemas.microsoft.com/Start/2014/FullDefaultLayout" xmlns:start="http://schemas.microsoft.com/Start/2014/StartLayout" xmlns:taskbar="http://schemas.microsoft.com/Start/2014/TaskbarLayout" Version="1">
<CustomTaskbarLayoutCollection PinListPlacement="Replace"><defaultlayout:TaskbarLayout><taskbar:TaskbarPinList><taskbar:DesktopApp DesktopApplicationLinkPath="%APPDATA%\Microsoft\Windows\Start Menu\Programs\Fortuan.lnk"/></taskbar:TaskbarPinList></defaultlayout:TaskbarLayout></CustomTaskbarLayoutCollection></LayoutModificationTemplate>
"@ | Set-Content C:\layout.xml
foreach ($r in 'HKLM:', 'HKCU:') { $k = "$r\Software\Policies\Microsoft\Windows\Explorer"; New-Item -Force $k | Out-Null
  Set-ItemProperty $k StartLayoutFile C:\layout.xml -Type ExpandString; Set-ItemProperty $k LockedStartLayout 1 -Type DWord }
Get-Process explorer -ErrorAction SilentlyContinue | Select-Object Id, SessionId | Out-String
(New-Object -ComObject Shell.Application).MinimizeAll()
Stop-Process -Name explorer -Force -ErrorAction SilentlyContinue; Start-Sleep 5
if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer; Start-Sleep 6 }
(New-Object -ComObject Shell.Application).MinimizeAll(); Start-Sleep 5
Shot '1-old'
$env:FN_UPDATE_NO_START = 1
Start-Process "$pay\Fortuan Native.exe" -ArgumentList '--update-finish', '999999', "`"$pay`"", "`"$app`"", "`"$PWD\work\r.json`"", 'x' -Wait
Get-Content work\r.json; ''
Start-Sleep 6; Shot '2-swapped'
[S]::Path(0x2000, 0x1005, $exe, [IntPtr]::Zero)   # SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSH
[S]::Path(0x2000, 0x1005, "$([Environment]::GetFolderPath('Desktop'))\Fortuan.lnk", [IntPtr]::Zero)
Start-Sleep 5; Shot '3-updateitem'
[S]::SHChangeNotify(0x08000000, 0x1000, [IntPtr]::Zero, [IntPtr]::Zero)   # SHCNE_ASSOCCHANGED
Start-Sleep 6; Shot '4-assocchanged'
Start-Process ie4uinit.exe -ArgumentList '-show' -Wait; Start-Sleep 4; Shot '5-ie4uinit'
[S]::Path(0x2000, 0x1005, $menu, [IntPtr]::Zero); (Get-Item $menu).LastWriteTime = Get-Date
$pin = "$env:APPDATA\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar"; Get-ChildItem $pin -Recurse | Select-Object FullName | Out-String
foreach ($f in Get-ChildItem $pin -Filter 'Fortuan*.lnk') { $l = $sh.CreateShortcut($f.FullName); $l.IconLocation = "$exe,0"; $l.Save(); [S]::Path(0x2000, 0x1005, $f.FullName, [IntPtr]::Zero) }
[S]::SHChangeNotify(0x08000000, 0x1000, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep 5; Shot '6-pin-written'
Remove-Item env:FN_UPDATE_NO_START; Start-Process $exe; Start-Sleep 12; (New-Object -ComObject Shell.Application).MinimizeAll(); Start-Sleep 2; Shot '7-running'
Stop-Process -Name 'Fortuan Native' -Force; Start-Sleep 3; Shot '8-closed'
Stop-Process -Name explorer -Force; Start-Sleep 5; if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { Start-Process explorer; Start-Sleep 5 }; Start-Sleep 4; Shot '9-explorer-restarted'
