# lab: do the desktop shortcut and the taskbar take the new icon after the updater's own swap? (order: store first, then the pins)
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
function Put([string]$from) { Copy-Item -Force "$from\Fortuan Native.exe" $app }
$was = (Get-ChildItem work\old -Recurse -Filter 'Fortuan Native.exe').DirectoryName
New-Item -ItemType Directory -Force work\set | Out-Null
Put $pay; & work\tell.exe $app work\set; Start-Sleep 5; Shot '2-new-told'
& work\tell.exe $app work\set
Put $was; Set-Content work\set\icon-shown other; & work\tell.exe $app work\set; Start-Sleep 5; Shot '3-old-told'
Put $pay; Set-Content work\set\icon-shown other; & work\tell.exe $app work\set; Start-Sleep 5; Shot '4-new-told-again'
Get-ChildItem "$env:APPDATA\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar" | ForEach-Object { $l = $sh.CreateShortcut($_.FullName); "$($_.Name) -> $($l.TargetPath) | $($l.IconLocation) | $($l.WorkingDirectory)" }
