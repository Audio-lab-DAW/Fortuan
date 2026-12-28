# every 8 seconds: the last line of the test, the busiest programs and the free memory, as a commit status that survives the machine
param([string]$Id)
$n = 0; $was = @{}
while ($true) {
  $n++
  $last = (Get-Content test.txt -Tail 1 -ErrorAction SilentlyContinue)
  $top = Get-Process | ForEach-Object { $c = $_.CPU; $d = $c - ($was[$_.Id] ?? $c); $was[$_.Id] = $c; [pscustomobject]@{ N = $_.Name; D = $d; M = $_.WorkingSet64 } } | Sort-Object D -Descending | Select-Object -First 3
  $free = [int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024)
  $t = "$n $(Get-Date -Format HH:mm:ss) $free MB " + (($top | ForEach-Object { "$($_.N):$([int]$_.D)" }) -join ' ') + " | $last"
  gh api "repos/$env:GITHUB_REPOSITORY/statuses/$env:GITHUB_SHA" -f state=pending -f "context=still-$Id" -f "description=$($t.Substring(0, [Math]::Min(139, $t.Length)))" --silent
  Start-Sleep 4
}
