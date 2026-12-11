# Drives the car lane network on the Lent level itself (ADR-105): a dedicated editor server with -MB2CarLaneDrive puts a
# few real junctions up as routes at the lanes' ground-file heights, drives a Golf through each and exits 0 if all passed.
# Usage: $env:UE_ROOT = 'D:\UE-Source\UE_5.9.0'; scripts\car-lane-drive-windows.ps1 [-TimeoutSeconds 900]
param([int]$TimeoutSeconds = 900)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $env:UE_ROOT) { [Console]::Error.WriteLine('Set UE_ROOT to your Unreal Engine 5.9.0 root.'); exit 2 }
$editor = Join-Path $env:UE_ROOT 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$outDir = Join-Path $repoRoot ('Saved\CarLaneDrive\' + (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ'))
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$log = Join-Path $outDir 'server.log'
$arguments = @((Join-Path $repoRoot 'MarburgumII.uproject'), '/Game/World/lent', '-server', '-nullrhi', '-unattended', '-nosplash',
    '-nosound', '-port=27998', '-MB2CarLaneDrive', "-abslog=$log")
# Start-Process joins its arguments with spaces and does not quote them; the repository path may have spaces.
$quoted = ($arguments | ForEach-Object { if ($_ -match '\s') { '"' + ($_ -replace '^(-\w+=)(.*)$', '$1$2') + '"' } else { $_ } }) -join ' '
$process = Start-Process -FilePath $editor -ArgumentList $quoted -PassThru -WindowStyle Hidden
if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
    Stop-Process -Id $process.Id -Force
    [Console]::Error.WriteLine("car lane drive: no result within $TimeoutSeconds s ($log)")
    exit 3
}
if (-not (Test-Path $log)) { [Console]::Error.WriteLine("car lane drive: no log at $log"); exit 3 }
Select-String -Path $log -Pattern 'MB2CARLANES' | ForEach-Object { $_.Line -replace '^\[[^\]]+\]\[[^\]]+\]', '' }
# The editor's exit code does not carry the fixture's status: judge by its last line.
$done = Select-String -Path $log -Pattern 'event=done passed=(\d+) drives=(\d+)' | Select-Object -Last 1
if (-not $done) { [Console]::Error.WriteLine("car lane drive: did not finish ($log)"); exit 3 }
$passed = [int]$done.Matches[0].Groups[1].Value; $drives = [int]$done.Matches[0].Groups[2].Value
Write-Output "car lane drive: $passed of $drives passed, log $log"
if ($drives -gt 0 -and $passed -eq $drives) { exit 0 } else { exit 1 }