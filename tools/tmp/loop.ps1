param([string]$Kind)
$exe = Join-Path $env:LOCALAPPDATA 'Programs\Fortuan\Fortuan Native.exe'
$p = Start-Process dist/Fortuan-Windows-Setup.exe -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/SP-' -PassThru; $null = $p.WaitForExit(90000)
"installed: $(Test-Path $exe)"
foreach ($i in 1..12) {
  "$Kind $i starts"
  $o = "$PWD\out-$i"; New-Item -ItemType Directory -Force $o | Out-Null
  $a = if ($Kind -eq 'gpu') { '--selftest', $o } else { '--update-probe', "$o\probe.json" }
  $p = Start-Process $exe -ArgumentList $a -PassThru
  if ($p.WaitForExit(60000)) { "$Kind $i ended with $($p.ExitCode)" } else { "$Kind $i is still open after 60 s"; $p.Kill() }
}
Get-ChildItem out-1 | ForEach-Object { "$($_.Name) $($_.Length)" }
if (Test-Path out-1/summary.json) { (Get-Content out-1/summary.json -Raw) -replace '\s+', ' ' }
Get-CimInstance Win32_VideoController | ForEach-Object { "video: $($_.Name) $($_.DriverVersion)" }
"all done"
