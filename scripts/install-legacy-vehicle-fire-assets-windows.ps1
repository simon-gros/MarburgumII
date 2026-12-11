# Install the original vehicle effects from a licensed local Unreal Engine installation.
param([string]$EngineRoot = $env:UE_ROOT)
$ErrorActionPreference = 'Stop'
if (!$EngineRoot) { throw 'Set UE_ROOT or pass -EngineRoot for your Unreal Engine 5.9.0 installation.' }
& (Join-Path $PSScriptRoot 'check-engine-version.ps1') $EngineRoot
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$Root = Split-Path -Parent $PSScriptRoot
$Source = Join-Path $EngineRoot 'Samples/StarterContent/Content/StarterContent'
$Destination = Join-Path $Root 'Content/StarterContent'
$Manifest = Get-Content (Join-Path $Root 'Data/World/legacy-vehicle-fire-assets.v1.json') -Raw | ConvertFrom-Json
if ($Manifest.Count -ne 24) { throw 'Unexpected Starter Content manifest size.' }
foreach ($Entry in $Manifest) {
    if ($Entry.path -notmatch '^(Audio|Particles|Textures)/([A-Za-z0-9_]+/)*[A-Za-z0-9_]+[.]uasset$') { throw 'Invalid asset manifest path.' }
    $From = Join-Path $Source $Entry.path
    $To = Join-Path $Destination $Entry.path
    if (!(Test-Path -LiteralPath $From -PathType Leaf) -or (Get-FileHash -LiteralPath $From).Hash -ne $Entry.sha256) {
        throw "Missing or different Starter Content source: $From"
    }
    if ((Test-Path -LiteralPath $To) -and (Get-FileHash -LiteralPath $To).Hash -ne $Entry.sha256) {
        throw "Refusing to overwrite a different local asset: $To"
    }
}
foreach ($Entry in $Manifest) {
    $To = Join-Path $Destination $Entry.path
    if (!(Test-Path -LiteralPath $To)) {
        New-Item -ItemType Directory -Force (Split-Path -Parent $To) | Out-Null
        Copy-Item -LiteralPath (Join-Path $Source $Entry.path) -Destination $To
    }
    if ((Get-FileHash -LiteralPath $To).Hash -ne $Entry.sha256) { throw "Asset verification failed: $To" }
}
Write-Output "Verified $($Manifest.Count) local Starter Content packages."
