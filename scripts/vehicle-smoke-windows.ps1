# Windows twin of vehicle-smoke-linux.sh (same phases, flags, evidence lines and expectations).
# Driving qualification (ADR-039) on the launch map, /Game/World/lent. Both clients start beside the
# authored lent_hatchback's driver door (?MB2Start=lent_hatchback), about 160 m west of the arrival start.
#
#   D  the driver (rendered offscreen). The parked car rests level on four wheels without creeping. D gets
#      in at the driver's door: the enter clip plays, then the body is hidden in the seat and the HUD names
#      the car at 0 km/h. With the passenger aboard it drives forward on the throttle, steers right, brakes
#      to a stop, reverses (REV on the HUD), stops, waits for the passenger to get out, gets out at its own
#      door and walks away; the car stays where it was left.
#   P  a passenger (-nullrhi). Once D holds the wheel it asks for the driver's seat (refused: seat_taken),
#      gets into the nearest free passenger seat, rides while D drives, and gets out once the car has stopped.
# The server must log the car ready, both entries and exits, the one refusal, and no impacts. At each exit
# it logs how far from the car it took that player's view to be: the camera behind the car while seated
# (about 11 m), not where they got in (ADR-056).
#
# Standard driving uses clear_dry (ADR-061) to keep its grip thresholds deterministic.
# -LentTraffic -WetTraffic runs the opt-in AI route on fully wet pavement instead.
#
# MB2_VEHICLE_NET_CULL_M=<metres> shrinks the distance the server sends the car within. Below the seated
# camera's 11 m, only the occupants' relevancy rule keeps the car updating for D and P while they ride.
#
# D renders offscreen (a client that fails to create its GPU device before connecting is retried).
# Usage: scripts\vehicle-smoke-windows.ps1 [staged|editor]
# Evidence is written to Saved\VehicleSmoke\<UTC timestamp>\.
param(
    [string]$Mode = 'staged',
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$VehicleId = 'lent_hatchback',
    [switch]$ShortRoute,
    [switch]$TargetPassenger,
    [switch]$LowResolution,
    [switch]$TraceDriveInput,
    [ValidateRange(0, 120)][int]$ClientMaxFps = 0,
    [switch]$PilotLampEvidence,
    [switch]$LentTraffic,
    [switch]$WetTraffic,
    [switch]$TaborskaTraffic,
    [switch]$MappedTaborskaTraffic,
    [switch]$MappedTaborskaLinked,
    [switch]$MappedBranchTraffic,
    [switch]$TemporarySignalCrossing,
    [switch]$TrafficBudgetTrace,
    [switch]$ReverseBranchOrder,
    [switch]$PobreskaTraffic,
    [switch]$TrafficRecovery,
    [switch]$TrafficLeadCar,
    [switch]$MovingTrafficCrossing,
    [switch]$PedestrianTrafficCrossing,
    [ValidatePattern('^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}Z$')][string]$ClockUtc = '2026-06-18T10:00:00Z',
    [switch]$FireVisual,
    [ValidatePattern('^[A-Za-z0-9_]+$')][string]$DefinitionId = 'city_hatchback_a'
)
$carIdPattern = [regex]::Escape($VehicleId)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'lib\MarburgumSmoke.psm1') -Force -DisableNameChecking

if (-not $Mode) { $Mode = 'staged' }
if (($TaborskaTraffic -or $MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing -or $PobreskaTraffic) -and !$LentTraffic) { throw 'Street traffic requires LentTraffic' }
if ($PedestrianTrafficCrossing -and !$MovingTrafficCrossing) { throw 'PedestrianTrafficCrossing requires MovingTrafficCrossing' }
if ($MovingTrafficCrossing -and !$TrafficRecovery) { throw 'MovingTrafficCrossing requires TrafficRecovery' }
if ($MappedTaborskaLinked -and !$MappedTaborskaTraffic) { throw 'MappedTaborskaLinked requires MappedTaborskaTraffic' }
if ($TrafficLeadCar -and (!$PobreskaTraffic -or $TrafficRecovery)) { throw 'TrafficLeadCar requires PobreskaTraffic and is separate from TrafficRecovery' }
if ($TrafficRecovery -and !$PobreskaTraffic) { throw 'TrafficRecovery requires PobreskaTraffic' }
if ($ReverseBranchOrder -and !$MappedBranchTraffic) { throw 'ReverseBranchOrder requires MappedBranchTraffic' }
if (@($TaborskaTraffic,$MappedTaborskaTraffic,$MappedBranchTraffic,$TemporarySignalCrossing,$PobreskaTraffic).Where({[bool]$_}).Count -gt 1) { throw 'Select only one street fixture' }
$trafficPilot = if ($TaborskaTraffic -or $MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing -or $PobreskaTraffic) { 'legacy_lent_golf_pilot' } else { 'legacy_lent_m_177_-221' }
if ($LentTraffic -and ($Mode -ne 'editor' -or $FireVisual -or $VehicleId -ne $trafficPilot)) { throw "LentTraffic requires editor mode and the selected Golf placement ($trafficPilot)" }
if ($LowResolution -and ($FireVisual -or $PilotLampEvidence -or $LentTraffic)) { throw 'LowResolution is only for standard driving diagnostics.' }
if ($FireVisual -and $Mode -ne 'editor') { throw 'FireVisual requires a development editor build' }
$repoRoot = Get-RepoRoot
$port = 27709; if ($env:MB2_VEHICLE_PORT) { $port = [int]$env:MB2_VEHICLE_PORT }
if ($WetTraffic -and !$LentTraffic) { throw 'WetTraffic requires LentTraffic' }
$weatherProfile = if ($WetTraffic) { 'rain_wet' } else { 'clear_dry' }
$netCullM = "$env:MB2_VEHICLE_NET_CULL_M"
$map = '/Game/World/lent'
$token = "t$(Get-UnixSeconds)$(Get-Random -Maximum 32768)"
$keyD = "mb2d-$token"
$keyP = "mb2p-$token"
$targets = Resolve-SmokeTargets $Mode 'Usage: scripts\vehicle-smoke-windows.ps1 [staged|editor]'
$wall = Get-ClientWallSeconds

# The bash runner always writes to Saved/VehicleSmoke (it does not read MB2_SMOKE_DIR).
$outDir = Join-Path $repoRoot ('Saved\VehicleSmoke\' + (Get-UtcStamp))
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$store = Join-Path $outDir 'world-store.json'
$trafficReadyFile = Join-Path $outDir ('traffic-ready-' + $token)
# -RenderOffScreen on every client, shot or not, so a client never opens a window on the owner's screen.
# The server ignores it.
$commonArgs = @(Get-CommonArgs)
$renderArgs = @('-RenderOffScreen', '-windowed', '-ForceRes', '-ResX=1920', '-ResY=1080')
if ($LowResolution) { $renderArgs = @('-RenderOffScreen', '-windowed', '-ForceRes', '-ResX=640', '-ResY=360') }
if ($FireVisual) { $renderArgs = @('-RenderOffScreen', '-windowed', '-ForceRes', '-ResX=1280', '-ResY=720') }
$script:status = 0

function Start-Server([string]$Log) {
    $extra = @()
    if ($TraceDriveInput) { $extra += "-MB2VehicleInputTrace=$VehicleId" }
    if ($FireVisual) { $extra += "-MB2VehicleFireFixture=$VehicleId" }
    if ($LentTraffic) { $extra += "-MB2LentTrafficReadyFile=$trafficReadyFile" }
    if ($TaborskaTraffic) { $extra += '-MB2TaborskaTraffic' }
    if ($MappedTaborskaTraffic) { $extra += '-MB2MappedTaborskaTraffic' }
    if ($MappedTaborskaLinked) { $extra += '-MB2MappedTaborskaLinked' }
    if ($MappedBranchTraffic) { $extra += '-MB2MappedBranchTraffic' }
    if ($TemporarySignalCrossing) { $extra += '-MB2TemporarySignalCrossing' }
    if ($TrafficBudgetTrace) { $extra += '-MB2TrafficBudgetTrace' }
    if ($ReverseBranchOrder) { $extra += '-MB2ReverseBranchOrder' }
    if ($PobreskaTraffic) { $extra += '-MB2PobreskaTraffic' }
    if ($TrafficRecovery) { $extra += '-MB2TrafficRecovery' }
    if ($TrafficLeadCar) { $extra += '-MB2TrafficLeadCar' }
    if ($MovingTrafficCrossing) { $extra += '-MB2MovingTrafficCrossing' }
    if ($PedestrianTrafficCrossing) { $extra += '-MB2PedestrianTrafficCrossing' }
    if ($netCullM) { $extra += "-MB2VehicleNetCullM=$netCullM" }
    $readySeconds = if ($MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing) { 720 } else { 120 }
    Start-SmokeServer -Target $targets.Server -Log $Log -Port $port -PortVariable 'MB2_VEHICLE_PORT' -ReadySeconds $readySeconds `
        -Arguments (@($map, "-port=$port", "-MB2WorldStore=$store", "-MB2Weather=$weatherProfile", "-MB2Clock=$ClockUtc") + $commonArgs + $extra)
}

# New-Client <role> <character key> <extra args>: starts client-<role>.log; Wait-Clients finishes it (with retries).
function New-Client([string]$Role, [string]$Key, [string[]]$More) {
    $c = @{ Role = $Role; Key = $Key; More = @($More); Attempt = 0; Code = 0; Proc = $null; RetryAt = $null; Done = $false
        Log = (Join-Path $outDir "client-$Role.log") }
    Start-ClientAttempt $c
    $c
}

function Start-ClientAttempt($c) {
    $startTag = if ($TemporarySignalCrossing) { "mb2_temporary_signal_observe" } elseif ($MappedBranchTraffic) { "mb2_mapped_branch_observe" } elseif ($MappedTaborskaTraffic) { "mb2_mapped_taborska_observe" } else { $VehicleId }
    $url = "127.0.0.1:${port}?MB2Start=${startTag}?MB2Character=$($c.Key)"
    $routeArgs = @()
    if ($FireVisual) { $routeArgs += '-MB2VehicleFireObserve' }
    if ($ShortRoute) { $routeArgs += '-MB2VehicleShortRoute' }
    if ($TargetPassenger) { $routeArgs += '-MB2VehicleTargetPassenger' }
    if ($LentTraffic) { $routeArgs += '-MB2LentTrafficObserve' }
    if ($TaborskaTraffic) { $routeArgs += '-MB2TaborskaTraffic' }
    if ($MappedTaborskaTraffic) { $routeArgs += '-MB2MappedTaborskaTraffic' }
    if ($MappedTaborskaLinked) { $routeArgs += '-MB2MappedTaborskaLinked' }
    if ($MappedBranchTraffic) { $routeArgs += '-MB2MappedBranchTraffic' }
    if ($TemporarySignalCrossing) { $routeArgs += '-MB2TemporarySignalCrossing' }
    if ($PobreskaTraffic) { $routeArgs += '-MB2PobreskaTraffic' }
    if ($TrafficRecovery) { $routeArgs += '-MB2TrafficRecovery' }
    if ($TrafficLeadCar) { $routeArgs += '-MB2TrafficLeadCar' }
    if ($PedestrianTrafficCrossing) { $routeArgs += '-MB2PedestrianTrafficCrossing' }
    if ($PilotLampEvidence) { $routeArgs += '-MB2PilotLampEvidence' }
    # Pace only the local smoke clients so they leave CPU for the dedicated server.
    if ($ClientMaxFps) { $routeArgs += ('-ExecCmds=t.MaxFPS {0}' -f $ClientMaxFps) }
    $clientArgs = $commonArgs
    if ($FireVisual) { $clientArgs = @($commonArgs | Where-Object { $_ -ne '-nosound' }) }
    $c.Proc = Start-SmokeRole -Target $targets.Client -WallSeconds $wall -Log $c.Log `
        -Arguments (@($url) + $clientArgs + $c.More + $routeArgs + @('-MB2VehicleSmoke', "-MB2VehicleSmokeCar=$VehicleId", "-MB2VehicleRole=$($c.Role)", '-MB2VehicleTimeout=300'))
}

# Waits for the clients (all of them, or for -Seconds), retrying a client whose renderer could not create its GPU
# device before connecting (it never connected; retrying is safe), at most twice, 3 s apart.
function Wait-Clients([object[]]$Clients, [double]$Seconds = 0) {
    $deadline = $null
    $trafficReleased = $false
    $nextTrafficCheck = Get-Date
    if ($Seconds -gt 0) { $deadline = (Get-Date).AddSeconds($Seconds) }
    while ($true) {
        if (-not @($Clients | Where-Object { -not $_.Done }).Count) {
            # Like bash's sleep 6 with a client in the background: the time passes even if the clients are done.
            if ($null -ne $deadline -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 250; continue }
            return
        }
        foreach ($c in $Clients) {
            if ($c.Done) { continue }
            if ($null -ne $c.Proc) {
                if (-not $c.Proc.Wait(0)) { continue }
                $c.Code = $c.Proc.ExitCode
                $c.Proc.Dispose(); $c.Proc = $null
                $c.Attempt++
                if ($c.Attempt -le 2 -and $c.Code -ne 0 -and (Test-GpuInitFailure $c.Log)) {
                    Move-Item -Force -LiteralPath $c.Log -Destination (Join-Path $outDir "client-$($c.Role).gpu-init-failed-$($c.Attempt).log")
                    "  client $($c.Role): GPU device creation failed before connecting; retry $($c.Attempt) in 3 s"
                    $c.RetryAt = (Get-Date).AddSeconds(3)
                } else {
                    $c.Done = $true
                }
            } elseif ((Get-Date) -ge $c.RetryAt) {
                $c.Code = 0
                Start-ClientAttempt $c
            }
        }
        if ($LentTraffic -and $Clients.Count -eq 2 -and !$trafficReleased -and (Get-Date) -ge $nextTrafficCheck) {
            $nextTrafficCheck = (Get-Date).AddSeconds(1)
            if ($Clients[0].Proc -and $Clients[1].Proc -and
                (Test-SmokeLog $Clients[0].Log 'MB2VSMOKE role=client tag=D event=traffic_baseline\s*$') -and
                (Test-SmokeLog $Clients[1].Log 'MB2VSMOKE role=client tag=P event=traffic_baseline\s*$')) {
                Write-SmokeFile $trafficReadyFile @('D and P recorded the starting position')
                $trafficReleased = $true
            }
        }
        if ($null -ne $deadline -and (Get-Date) -ge $deadline) { return }
        Start-Sleep -Milliseconds 250
    }
}

function Test-Client($c) {
    $role = $c.Role
    if ($c.Code -eq 0 -and (Test-SmokeLog $c.Log "MB2VSMOKE role=client tag=$role event=pass\s*$")) {
        "  client ${role}: PASS"
    } else {
        "  client ${role}: FAIL (exit $($c.Code))"
        Get-SmokeLogMatches $c.Log "MB2VSMOKE role=client tag=$role event=(fail|expectation_failed)" 'MB2VSMOKE' '    '
        $script:status = 1
    }
}

function Get-Shot([string]$Name) { $renderArgs + @("-MB2VehicleShot=$(Join-Path $outDir $Name)") }

# Test-Expect <server log> <label> <want: number or ">=N"> <pattern>
function Test-Expect([string]$Log, [string]$Label, [string]$Want, [string]$Pattern) {
    $count = Get-SmokeLogCount $Log $Pattern
    "  server: $Label=$count (want $Want)"
    if ($Want.StartsWith('>=')) {
        if ($count -lt [int]$Want.Substring(2)) { $script:status = 1 }
    } else {
        if ($count -ne [int]$Want) { $script:status = 1 }
    }
}

# grep -ah PATTERN | sed 's/^.*\(A\|B\)/\1/'
function Get-SummaryLines([string[]]$Paths, [string]$Pattern, [string]$Cut) {
    $re = New-Object System.Text.RegularExpressions.Regex($Pattern)
    $cutRe = New-Object System.Text.RegularExpressions.Regex("^.*($Cut)")
    foreach ($line in @(Get-SmokeLogLines $Paths)) {
        if ($re.IsMatch($line)) { $cutRe.Replace($line, '$1') }
    }
}

# awk's view of a string as a number: its leading numeric prefix, 0 when there is none.
function ConvertTo-AwkNumber([string]$Text) {
    $m = [regex]::Match("$Text", '^\s*[-+]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][-+]?[0-9]+)?')
    if (-not $m.Success) { return 0.0 }
    [double]::Parse($m.Value.Trim(), [Globalization.CultureInfo]::InvariantCulture)
}

$cullNote = ''
if ($netCullM) { $cullNote = ", car sent within $netCullM m" }
$server = $null
try {
    "Dedicated server ($Mode) on $map, port $port$cullNote; evidence in $outDir"
    $serverLog = Join-Path $outDir 'server.log'
    $server = Start-Server $serverLog
    if ($MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing) {
        $stageDeadline = (Get-Date).AddSeconds(180)
        while (!(Test-SmokeLog $serverLog 'MB2TRAFFIC role=server event=street_staged ')) {
            if ((Get-Date) -ge $stageDeadline -or $server.Wait(0) -or
                (Test-SmokeLog $serverLog 'MB2TRAFFIC role=server event=fixture_failed ')) {
                Get-SmokeLogMatches $serverLog 'MB2TRAFFIC role=server event=fixture_failed' 'MB2TRAFFIC' '    '
                throw "Mapped traffic fixture did not stage; see $serverLog"
            }
            Start-Sleep -Milliseconds 500
        }
    }
    # D first, so it is at the car before the passenger arrives; P follows a few seconds later.
    $d = New-Client 'D' $keyD (Get-Shot 'vehicle-d')
    Wait-Clients @($d) 6
    if ($FireVisual) { $p = New-Client 'P' $keyP (Get-Shot 'vehicle-p') }
    else { $p = New-Client 'P' $keyP @('-nullrhi') }
    Wait-Clients @($d, $p)
    Test-Client $d
    Test-Client $p
    Start-Sleep -Seconds 1
} finally {
    Stop-SmokeRole $server
    $server = $null
}
$log = Join-Path $outDir 'server.log'
Test-Expect $log 'vehicle_ready' '1' "MB2VEHICLE role=server event=vehicle_ready vehicle=$carIdPattern definition=$DefinitionId "
if ($FireVisual) {
    foreach ($role in 'D','P') {
        $clientLog = Join-Path $outDir "client-$role.log"
        Test-Expect $clientLog "blast_$role" '1' 'MB2FIRE event=blast emitter=1 sound_requested=1'
        foreach ($stage in 1..4) { Test-Expect $clientLog "stage_${role}_$stage" '1' "event=fire_stage stage=$stage$" }
    }
}
if ($LentTraffic) {
    $expectedWetness = if ($WetTraffic) { '1\.000' } else { '0\.000' }
    Test-Expect $log 'traffic_weather' '1' "MB2WEATHER role=server event=changed .* source=$weatherProfile .* wetness=$expectedWetness "
    if ($MappedTaborskaLinked) {
        Test-Expect $log 'traffic_linked_geometry' '1' 'MB2TRAFFIC role=server event=linked_geometry sections=3 '
        foreach ($index in 1,2) {
            Test-Expect $log "traffic_handoff_$index" '1' "MB2TRAFFIC role=server event=lane_handoff index=$index "
            foreach ($c in @($d,$p)) {
                Test-Expect $c.Log "traffic_handoff_$($c.Role)_$index" '1' "MB2VSMOKE role=client tag=$($c.Role) event=lane_handoff_observed index=$index "
            }
        }
    }
    if ($MappedBranchTraffic) {
        Test-Expect $log 'traffic_branch_geometry' '1' 'MB2TRAFFIC role=server event=branch_geometry node=8187 choices=2 '
        Test-Expect $log 'traffic_branch_paths' '3' 'MB2TRAFFIC role=server event=branch_path_clear '
        Test-Expect $log 'traffic_branch_handoff' '1' 'MB2TRAFFIC role=server event=branch_handoff edge=(15299|15300) '
        $branch = @(Get-SmokeLogLines @($log) | Select-String 'MB2TRAFFIC role=server event=branch_handoff edge=(15299|15300) ')
        if ($branch.Count -eq 1) {
            $edge = $branch[0].Matches[0].Groups[1].Value
            foreach ($c in @($d,$p)) {
                Test-Expect $c.Log "traffic_branch_observed_$($c.Role)" '1' "MB2VSMOKE role=client tag=$($c.Role) event=branch_observed edge=$edge$"
            }
        } else { $script:status = 1 }
    }
    if ($PobreskaTraffic -or $MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing) { Test-Expect $log 'traffic_street_stage' '1' 'MB2TRAFFIC role=server event=street_staged' }
    if ($TaborskaTraffic -or $PobreskaTraffic -or $MappedTaborskaTraffic -or $MappedBranchTraffic -or $TemporarySignalCrossing) { Test-Expect $log 'traffic_street_screen' $(if ($TemporarySignalCrossing) { '2' } else { '1' }) 'MB2TRAFFIC role=server event=street_screen_clear' }
    if ($TrafficRecovery) {
        foreach ($event in 'blocker_set','blocker_held','blocker_cleared','blocker_passed') {
            Test-Expect $log "traffic_$event" '1' "MB2TRAFFIC role=server event=$event(?: |$)"
        }
    }
    if ($MovingTrafficCrossing) {
        Test-Expect $log 'traffic_crossing_started' '1' 'MB2TRAFFIC role=server event=crossing_started car_speed='
        Test-Expect $log 'traffic_crossing_clear' '1' 'MB2TRAFFIC role=server event=crossing_clear .* collision=1$'
    }
    if ($TrafficBudgetTrace) {
        Test-Expect $log 'traffic_preview_two_viewers' '>=1' 'MB2TRAFFIC role=server event=budget_preview clock=1 period=day weekend=0 viewers=2 .* target=[0-9]+ mode=preview_only'
    }
    if ($TemporarySignalCrossing) {
        Test-Expect $log 'signal_geometry' '1' 'MB2TRAFFIC role=server event=signal_geometry node=7737 original_signal=0 paths=2'
        Test-Expect $log 'signal_hold' '1' 'MB2TRAFFIC role=server event=signal_red_hold '
        Test-Expect $log 'signal_entries' '2' 'MB2TRAFFIC role=server event=signal_entry axis=[01] green=1'
        Test-Expect $log 'signal_clears' '2' 'MB2TRAFFIC role=server event=signal_clear axis=[01]'
        foreach ($role in 'D','P') {
            foreach ($event in 'signal_hold_observed','signal_order_observed') {
                Test-Expect (Join-Path $outDir "client-$role.log") "${event}_$role" '1' "MB2VSMOKE role=client tag=$role event=$event(?: |$)"
            }
        }
    }
    Test-Expect $log 'traffic_started' '1' 'MB2TRAFFIC role=server event=fixture_started'
    if ($TrafficLeadCar) {
        foreach ($event in 'lead_staged','lead_held','lead_following') {
            Test-Expect $log "traffic_$event" '1' "MB2TRAFFIC role=server event=$event "
        }
        Test-Expect $log 'traffic_stopped' '1' 'MB2TRAFFIC role=server event=lead_stopped.* impacts=0$'
    } else {
        Test-Expect $log 'traffic_stopped' '1' 'MB2TRAFFIC role=server event=fixture_stopped.* impacts=0'
    }
    Test-Expect $log 'traffic_failed' '0' 'MB2TRAFFIC role=server event=fixture_failed'
    Test-Expect $log 'traffic_seat_entries' '0' "MB2VEHICLE role=server event=entered vehicle=$carIdPattern "
    foreach ($role in 'D','P') {
        if ($PedestrianTrafficCrossing) {
            Test-Expect (Join-Path $outDir "client-$role.log") "traffic_pedestrian_$role" '1' "MB2VSMOKE role=client tag=$role event=traffic_pedestrian_crossed "
        }
        if ($TrafficRecovery -or $TrafficLeadCar) {
            foreach ($event in 'traffic_yield_observed','traffic_resume_observed') {
                Test-Expect (Join-Path $outDir "client-$role.log") "${event}_$role" '1' "MB2VSMOKE role=client tag=$role event=$event "
            }
        }
        Test-Expect (Join-Path $outDir "client-$role.log") "traffic_observer_$role" '1' "MB2VSMOKE role=client tag=$role event=traffic_observed .*impacts=0"
    }
} elseif (!$FireVisual) {
Test-Expect $log 'entered_driver' '1' "MB2VEHICLE role=server event=entered vehicle=$carIdPattern .* seat=driver "
Test-Expect $log 'entered_passenger' '1' "MB2VEHICLE role=server event=entered vehicle=$carIdPattern .* seat=(front_passenger|rear_left|rear_right) "
Test-Expect $log 'refused_seat_taken' '1' "MB2VEHICLE role=server event=enter_refused vehicle=$carIdPattern .* seat=driver reason=seat_taken "
Test-Expect $log 'exited' '2' "MB2VEHICLE role=server event=exited vehicle=$carIdPattern "
Test-Expect $log 'exit_refused' '0' 'MB2VEHICLE role=server event=exit_refused'
Test-Expect $log 'seat_released_on_leave' '0' 'MB2VEHICLE role=server event=seat_released'
Test-Expect $log 'impacts' '0' "MB2VEHICLE role=server event=impact vehicle=$carIdPattern "
Test-Expect $log 'unknown_definitions' '0' 'MB2VEHICLE role=.* event=unknown_definition'
if ($netCullM) {
    Test-Expect $log "net_cull_m=$netCullM" '1' ("MB2VEHICLE role=server event=vehicle_ready vehicle=$carIdPattern .* net_cull_m=$netCullM" + '$')
}
# The server's view of a player getting out is the seated camera, behind the car, not where they got in.
Test-Expect $log 'exit_view' '2' "MB2VEHICLE role=server event=exit_view vehicle=$carIdPattern "
$maxViewM = 16
# grep -ao "event=exit_view ... view_m=[0-9.]*" | sed 's/.*view_m=//'
foreach ($line in @(Get-SmokeLogLines $log)) {
    foreach ($m in [regex]::Matches($line, "event=exit_view vehicle=$carIdPattern player=[0-9-]* view_m=[0-9.]*")) {
        $viewM = $m.Value.Substring($m.Value.LastIndexOf('view_m=') + 7)
        "  server: exit view_m=$viewM (want <= $maxViewM)"
        if (-not ((ConvertTo-AwkNumber $viewM) -le $maxViewM)) { $script:status = 1 }
    }
}
}
$status = $script:status

$cullShown = $netCullM; if (-not $cullShown) { $cullShown = 'engine default (150)' }
$summary = Join-Path $outDir 'summary.txt'
Write-SmokeFile $summary (@(
    'MarburgumII vehicle smoke'
    "result: $(Get-PassFail $status)"
    "date_utc: $(Get-UtcIso)"
    "git_sha: $(Get-SmokeGitSha @('Source', 'Config', 'Content'))"
    "mode: $Mode"
    "net_cull_m: $cullShown"
    "map: $map"
    "weather_profile: $weatherProfile"
    "host: $(Get-SmokeHost)"
    ''
) + @(Get-SummaryLines @(Join-Path $outDir '*.log') 'MB2TRAFFIC|MB2VSMOKE|MB2VEHICLE|MB2WEATHER role=server event=changed|MB2SMOKE role=server event=(ready|login|logout)' `
        'MB2TRAFFIC|MB2VSMOKE|MB2VEHICLE|MB2WEATHER|MB2SMOKE'))
# Which build ran: the staged trees' stamp, or build_fresh: NO with the reason (scripts\build-stamp.ps1).
Add-BuildStampCheck $summary $Mode

"Result: $(Get-PassFail $status) - $summary"
exit $status
