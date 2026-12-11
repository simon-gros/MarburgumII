# Source-built Unreal Engine for the Marburgum II dedicated Server and Client targets on Windows (ADR-093, ADR-094).
# The Epic Games Launcher engine builds only the Editor target ("Server targets are not currently supported from
# this engine distribution"), so packaging needs the engine built from Epic's GitHub release tag.
#
# Usage: scripts\source-engine-windows.ps1 -EngineRoot D:\UE-Source\UE_5.9.0 [-Clone] [-Force]
#   -Clone  shallow-clone the pinned release tag into -EngineRoot first (needs GitHub access to EpicGames/UnrealEngine)
#   -Force  redo every step, not only the unfinished ones
#
# Steps (each logged under <EngineRoot>\..\mb2-engine-logs\<EngineRoot leaf>, finished steps skipped on a rerun;
# one log folder per engine root, so another engine's finished steps are never taken for this one's):
#   1. GitDependencies (no elevated redistributables: install the VC++ redistributable once yourself)
#   2. the local patches below, idempotent
#   3. the MSVC toolset pin in Engine\Saved\UnrealBuildTool\BuildConfiguration.xml
#   4. GenerateProjectFiles, ShaderCompileWorker, then MarburgumIIEditor, MarburgumIIServer, MarburgumIIClient
#
# Local patches:
#   * nvtesslib\inc\nvtess.h includes <unordered_map> on every platform: MSVC 14.5x no longer ships <hash_map>, and
#     the include is dead code (NO_STL=1).
# Toolset pin: MSVC 14.52 builds an engine that asserts at start (MemoryImage.cpp:221); 14.50.35717 does not.
param(
    [Parameter(Mandatory = $true)][string]$EngineRoot,
    [switch]$Clone,
    [switch]$Force,
    [string]$Compiler = '14.50.35717'
)
$ErrorActionPreference = 'Stop'
# MSBuild's reused worker nodes outlive a build and keep Start-Process -Wait hanging.
$env:MSBUILDDISABLENODEREUSE = '1'

$repoRoot = Split-Path -Parent $PSScriptRoot
$uproject = Join-Path $repoRoot 'MarburgumII.uproject'
$pin = (Get-Content -LiteralPath (Join-Path $repoRoot '.unreal-engine-version') -Raw).Trim()
$tag = "$pin-release"
$logs = Join-Path (Join-Path (Split-Path -Parent $EngineRoot) 'mb2-engine-logs') (Split-Path -Leaf $EngineRoot)
New-Item -ItemType Directory -Force -Path $logs | Out-Null
$progress = Join-Path $logs 'progress.log'

function Note([string]$Text) {
    $line = "$(Get-Date -Format s) $Text"
    Add-Content -LiteralPath $progress $line
    $line
}

function Step([string]$Name, [string]$Exe, [string[]]$Arguments) {
    $done = Join-Path $logs "$Name.done"
    if ((Test-Path $done) -and -not $Force) { Note "skip $Name (done)"; return }
    Note "start $Name"
    $quoted = ($Arguments | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
    $p = Start-Process -FilePath $Exe -ArgumentList $quoted -WorkingDirectory $EngineRoot -NoNewWindow -Wait -PassThru `
        -RedirectStandardOutput (Join-Path $logs "$Name.log") -RedirectStandardError (Join-Path $logs "$Name.err")
    if ($p.ExitCode -ne 0) { Note "FAILED $Name exit $($p.ExitCode) (see $logs\$Name.log)"; exit $p.ExitCode }
    Set-Content -LiteralPath $done 'ok'
    Note "done $Name"
}

if ($Clone -and -not (Test-Path (Join-Path $EngineRoot 'Setup.bat'))) {
    Note "clone $tag into $EngineRoot"
    & git clone --depth 1 --branch $tag https://github.com/EpicGames/UnrealEngine.git $EngineRoot
    if ($LASTEXITCODE -ne 0) { Note 'FAILED clone (an Epic-linked GitHub account is required)'; exit 1 }
}
if (-not (Test-Path (Join-Path $EngineRoot 'Setup.bat'))) { Note "FAILED no engine checkout at $EngineRoot (pass -Clone)"; exit 1 }

$version = Get-Content -LiteralPath (Join-Path $EngineRoot 'Engine\Build\Build.version') -Raw | ConvertFrom-Json
$found = "$($version.MajorVersion).$($version.MinorVersion).$($version.PatchVersion)"
if ($found -ne $pin) { Note "FAILED engine at $EngineRoot is $found; the project pins $pin"; exit 1 }

Step 'gitdependencies' (Join-Path $EngineRoot 'Engine\Binaries\DotNET\GitDependencies\win-x64\GitDependencies.exe') @('--force')

$nvtess = Join-Path $EngineRoot 'Engine\Source\ThirdParty\nvtesslib\inc\nvtess.h'
if (Test-Path $nvtess) {
    $text = [IO.File]::ReadAllText($nvtess)
    $old = '#if PLATFORM_MAC || PLATFORM_LINUX'
    if ($text.Contains($old)) {
        $new = "// MB2 local patch: MSVC 14.5x removed <hash_map>; NO_STL=1 never uses it, so every platform takes this branch.`n#if 1 // was: PLATFORM_MAC || PLATFORM_LINUX"
        [IO.File]::WriteAllText($nvtess, $text.Replace($old, $new))
        Note 'patched nvtess.h'
    }
}

$ubtDir = Join-Path $EngineRoot 'Engine\Saved\UnrealBuildTool'
New-Item -ItemType Directory -Force -Path $ubtDir | Out-Null
$config = Join-Path $ubtDir 'BuildConfiguration.xml'
$xml = @"
<?xml version="1.0" encoding="utf-8" ?>
<Configuration xmlns="https://www.unrealengine.com/BuildConfiguration">
  <!-- MB2: 14.52 builds an engine that asserts in MemoryImage.cpp at start; scripts\source-engine-windows.ps1 writes this. -->
  <WindowsPlatform>
    <CompilerVersion>$Compiler</CompilerVersion>
  </WindowsPlatform>
</Configuration>
"@
if (-not (Test-Path $config) -or ((Get-Content -LiteralPath $config -Raw) -notmatch [regex]::Escape("<CompilerVersion>$Compiler<"))) {
    Set-Content -LiteralPath $config $xml -Encoding UTF8
    Note "pinned MSVC $Compiler in $config"
}

Step 'projectfiles' $env:ComSpec @('/c', (Join-Path $EngineRoot 'GenerateProjectFiles.bat'))
$build = Join-Path $EngineRoot 'Engine\Build\BatchFiles\Build.bat'
Step 'ShaderCompileWorker' $env:ComSpec @('/c', $build, 'ShaderCompileWorker', 'Win64', 'Development', '-WaitMutex')
foreach ($target in 'MarburgumIIEditor', 'MarburgumIIServer', 'MarburgumIIClient') {
    Step $target $env:ComSpec @('/c', $build, $target, 'Win64', 'Development', "-Project=$uproject", '-WaitMutex')
}
Note "ALL DONE: set UE_ROOT=$EngineRoot, then scripts\package-windows.ps1"
