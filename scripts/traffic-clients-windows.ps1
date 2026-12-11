# Live traffic with real clients (ADR-108): a dedicated editor server on /Game/World/lent with -MB2LiveTraffic, and two
# clients (the arrival start and lent_hatchback's) that stand and watch for -Seconds with -MB2TrafficObserveSeconds.
# Passes when each client held traffic, no car popped in within 100 m in a player's view, and the server logged no
# impacts. Reports the clients' frame times and the server's outgoing bandwidth.
# Usage: $env:UE_ROOT = 'D:\UE-Source\UE_5.9.0'; scripts\traffic-clients-windows.ps1 [-Seconds 300] [-ClockUtc 2026-06-18T10:00:00Z]
param(
    [int]$Seconds = 300,
    [ValidatePattern('^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$')][string]$ClockUtc = '2026-06-18T10:00:00Z'
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'lib\MarburgumSmoke.psm1') -Force -DisableNameChecking
$targets = Resolve-SmokeTargets 'editor' 'Usage: scripts\traffic-clients-windows.ps1'
$outDir = Join-Path (Get-RepoRoot) ('Saved\TrafficClients\' + (Get-UtcStamp))
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$port = 27996
$token = "t$(Get-UnixSeconds)$(Get-Random -Maximum 32768)"
$common = @(Get-CommonArgs)
$serverLog = Join-Path $outDir 'server.log'
# Loading the whole level on the server takes 10 minutes or more.
$server = Start-SmokeServer -Target $targets.Server -Log $serverLog -Port $port -ReadySeconds 1500 `
    -Arguments (@('/Game/World/lent', "-port=$port", "-MB2WorldStore=$(Join-Path $outDir 'world-store.json')", "-MB2Clock=$ClockUtc", '-MB2LiveTraffic') + $common)
$clients = @()
foreach ($c in @(@{ Role = 'arrival'; Url = "127.0.0.1:${port}?MB2Character=mb2a-$token" },
                 @{ Role = 'hatchback'; Url = "127.0.0.1:${port}?MB2Start=lent_hatchback?MB2Character=mb2h-$token" })) {
    $log = Join-Path $outDir "client-$($c.Role).log"
    $proc = Start-SmokeRole -Target $targets.Client -Log $log -WallSeconds ($Seconds + 900) `
        -Arguments (@($c.Url) + $common + @('-windowed', '-ForceRes', '-ResX=640', '-ResY=360', "-MB2TrafficObserveSeconds=$Seconds", '-ExecCmds=t.MaxFPS 30'))
    $clients += @{ Role = $c.Role; Log = $log; Proc = $proc }
}
foreach ($c in $clients) { $c.Code = Wait-SmokeRole $c.Proc; $c.Proc.Dispose() }
Stop-SmokeRole $server 10
$status = 0
foreach ($c in $clients) {
    $done = Get-SmokeLogLines $c.Log | Where-Object { $_ -match 'event=observe_done' } | Select-Object -Last 1
    if (-not $done) { Write-Output "client $($c.Role): no summary (exit $($c.Code)), log $($c.Log)"; $status = 1; continue }
    $line = $done -replace '^.*event=observe_done ', ''
    Write-Output "client $($c.Role): $line"
    $v = @{}; foreach ($kv in ($line -split ' ')) { $p = $kv -split '=', 2; if ($p.Count -eq 2) { $v[$p[0]] = $p[1] } }
    if ([double]$v['mean_cars'] -le 0) { Write-Output "  FAIL: held no traffic"; $status = 1 }
    $nearInView = @(Get-SmokeLogLines $c.Log | Where-Object { $_ -match 'event=car_arrived distance_m=(\d+) in_view=1' -and [int]$Matches[1] -lt 100 }).Count
    if ($nearInView -gt 0) { Write-Output "  FAIL: $nearInView car(s) popped in within 100 m in view"; $status = 1 }
}
$summary = Get-SmokeLogLines $serverLog | Where-Object { $_ -match 'event=population_summary' -and $_ -match 'clients=2' } | Select-Object -Last 1
if ($summary) {
    Write-Output ("server: " + ($summary -replace '^.*event=population_summary ', ''))
    if ($summary -notmatch ' impacts=0 ') { Write-Output '  FAIL: impacts on the server'; $status = 1 }
} else { Write-Output 'server: no summary with both clients connected'; $status = 1 }
Write-Output ("traffic clients: {0}, logs {1}" -f (Get-PassFail $status), $outDir)
exit $status