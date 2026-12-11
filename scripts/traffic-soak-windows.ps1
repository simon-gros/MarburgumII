# Live traffic soak on the Lent level (ADR-107): a dedicated editor server with -MB2LiveTraffic and stand-in players keeps
# traffic round them for -Seconds and judges the last summary: after the first minute the cars averaged at least 60 % of
# the budget and at least half of them were moving, none stood still 60 s, none spawned nearer than 120 m to a player,
# and no impacts.
# Usage: $env:UE_ROOT = 'D:\UE-Source\UE_5.9.0'; scripts\traffic-soak-windows.ps1 [-Seconds 300] [-Viewers '15000,0'] [-ClockUtc 2026-06-18T10:00:00Z]
param(
    [int]$Seconds = 300,
    [ValidatePattern('^-?[0-9.]+,-?[0-9.]+(;-?[0-9.]+,-?[0-9.]+)*$')][string]$Viewers = '15000,0',
    [ValidatePattern('^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$')][string]$ClockUtc = '2026-06-18T10:00:00Z'
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $env:UE_ROOT) { [Console]::Error.WriteLine('Set UE_ROOT to your Unreal Engine 5.9.0 root.'); exit 2 }
$editor = Join-Path $env:UE_ROOT 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$outDir = Join-Path $repoRoot ('Saved\TrafficSoak\' + (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ'))
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$log = Join-Path $outDir 'server.log'
$arguments = @((Join-Path $repoRoot 'MarburgumII.uproject'), '/Game/World/lent', '-server', '-nullrhi', '-unattended', '-nosplash',
    '-nosound', '-port=27997', "-MB2Clock=$ClockUtc", '-MB2LiveTraffic', "-MB2LiveTrafficViewer=$Viewers",
    "-MB2LiveTrafficSoakSeconds=$Seconds", "-abslog=$log")
# Start-Process joins its arguments with spaces and does not quote them; the repository path may have spaces.
$quoted = ($arguments | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
$process = Start-Process -FilePath $editor -ArgumentList $quoted -PassThru -WindowStyle Hidden
# Loading the whole level on the server takes 10 minutes or more before the soak's clock starts.
if (-not $process.WaitForExit(($Seconds + 1500) * 1000)) {
    Stop-Process -Id $process.Id -Force
    [Console]::Error.WriteLine("traffic soak: no result in time ($log)")
    exit 3
}
if (-not (Test-Path $log)) { [Console]::Error.WriteLine("traffic soak: no log at $log"); exit 3 }
Select-String -Path $log -Pattern 'event=(population_ready|population_summary|soak_done)' | ForEach-Object { $_.Line -replace '^\[[^\]]+\]\[[^\]]+\]', '' }
$done = Select-String -Path $log -Pattern 'event=soak_done .*cars=(\d+) .*still_60s=(\d+) .*nearest_spawn_m=(-?\d+) .*impacts=(\d+) .*mean_fill=([0-9.]+) mean_moving=([0-9.]+)' | Select-Object -Last 1
if (-not $done) { [Console]::Error.WriteLine("traffic soak: did not finish ($log)"); exit 3 }
$g = $done.Matches[0].Groups
$ok = ([int]$g[1].Value -gt 0) -and ([int]$g[2].Value -eq 0) -and ([int]$g[3].Value -ge 120) -and ([int]$g[4].Value -eq 0) -and ([double]$g[5].Value -ge 0.6) -and ([double]$g[6].Value -ge 0.5)
Write-Output ("traffic soak: cars={0} still_60s={1} nearest_spawn_m={2} impacts={3} mean_fill={4} mean_moving={5} -> {6}, log {7}" -f $g[1].Value, $g[2].Value, $g[3].Value, $g[4].Value, $g[5].Value, $g[6].Value, $(if ($ok) { 'pass' } else { 'fail' }), $log)
if ($ok) { exit 0 } else { exit 1 }