# Checks a Windows machine against the Marburgum II development requirements (ADR-093, Docs/WINDOWS_DEVELOPMENT.md).
# Read-only: it installs nothing and changes nothing. Exit 0 when every required item is present, 1 otherwise.
#
# Usage: scripts\windows-doctor.ps1 [-EngineRoot <dir>]   (default: $env:UE_ROOT)
param([string]$EngineRoot = $env:UE_ROOT)
$ErrorActionPreference = 'Continue'
$repoRoot = Split-Path -Parent $PSScriptRoot
$script:failed = 0

function Report([string]$Status, [string]$Item, [string]$Detail) {
    '{0,-5} {1,-34} {2}' -f $Status, $Item, $Detail
    if ($Status -eq 'FAIL') { $script:failed++ }
}

function Test-Tool([string]$Name, [string]$Exe, [string[]]$VersionArgs, [string]$Want, [string]$Hint) {
    $cmd = Get-Command $Exe -ErrorAction SilentlyContinue
    if (-not $cmd) { Report 'FAIL' $Name "not on PATH ($Hint)"; return }
    $out = (& $cmd.Source @VersionArgs 2>&1 | Out-String).Trim()
    $line = ($out -split "`r?`n")[0]
    if ($Want -and $out -notmatch $Want) { Report 'FAIL' $Name "$line (want $Want; $Hint)"; return }
    Report 'ok' $Name $line
}

"Marburgum II Windows doctor - $repoRoot"
$os = Get-CimInstance Win32_OperatingSystem
if ([int]$os.BuildNumber -ge 22000) { Report 'ok' 'Windows 11' "$($os.Caption) build $($os.BuildNumber)" }
else { Report 'FAIL' 'Windows 11' "$($os.Caption) build $($os.BuildNumber)" }

$pin = (Get-Content -LiteralPath (Join-Path $repoRoot '.unreal-engine-version') -Raw).Trim()
$sdk = (Get-Content -LiteralPath (Join-Path $repoRoot 'global.json') -Raw | ConvertFrom-Json).sdk.version

Test-Tool 'Git' 'git' @('--version') '' 'install Git for Windows'
Test-Tool 'Git LFS' 'git-lfs' @('version') 'git-lfs/3\.' 'install Git LFS 3.x, then git lfs install'
Test-Tool 'Rust (MSVC host)' 'rustc' @('-vV') 'host: x86_64-pc-windows-msvc' 'rustup default stable-x86_64-pc-windows-msvc'
Test-Tool 'Cargo' 'cargo' @('--version') '' 'installed with rustup'
Test-Tool ".NET SDK $sdk" 'dotnet' @('--list-sdks') ([regex]::Escape($sdk.Substring(0, $sdk.LastIndexOf('.')))) "install the .NET $($sdk.Split('.')[0]) SDK (global.json)"
$py = Get-Command python -ErrorAction SilentlyContinue
if ($py -and $py.Source -notmatch 'WindowsApps') { Report 'ok' 'Python (optional)' ((& python --version 2>&1) | Out-String).Trim() }
else { Report 'note' 'Python (optional)' 'not installed; only the TRELLIS/Hunyuan3D asset tools use it (ADR-031)' }

# Visual Studio and the MSVC toolsets.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = $null
if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json | ConvertFrom-Json | Select-Object -First 1
}
if ($vs) {
    Report 'ok' 'Visual Studio' "$($vs.displayName) $($vs.installationVersion)"
    $msvcRoot = Join-Path $vs.installationPath 'VC\Tools\MSVC'
    $toolsets = @(Get-ChildItem -LiteralPath $msvcRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object Name)
    if ($toolsets -contains '14.50.35717') { Report 'ok' 'MSVC 14.50.35717' ('installed toolsets: ' + ($toolsets -join ', ')) }
    else { Report 'FAIL' 'MSVC 14.50.35717' ("installed: $($toolsets -join ', '); add 'MSVC v14.50' in the VS Installer (14.52 breaks the source engine)") }
} else {
    Report 'FAIL' 'Visual Studio' 'no Visual Studio with the C++ x64 tools (Desktop development with C++, Game development with C++)'
}
$kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include'
$sdks = @(Get-ChildItem -LiteralPath $kits -Directory -ErrorAction SilentlyContinue | Where-Object Name -like '10.0.2*' | ForEach-Object Name)
if ($sdks) { Report 'ok' 'Windows SDK' ($sdks -join ', ') } else { Report 'FAIL' 'Windows SDK' 'install a Windows 11 SDK (10.0.22621 or later)' }

# GPU and driver.
$smi = Get-Command nvidia-smi -ErrorAction SilentlyContinue
if ($smi) {
    $gpu = (& nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv,noheader 2>&1 | Out-String).Trim()
    Report 'ok' 'NVIDIA GPU / driver' $gpu
} else {
    $gpu = (Get-CimInstance Win32_VideoController | Select-Object -First 1).Name
    Report 'note' 'GPU' "$gpu (no nvidia-smi: DLSS, Reflex and Frame Generation fall back to TSR)"
}

# Engine.
if ($EngineRoot) {
    $versionFile = Join-Path $EngineRoot 'Engine\Build\Build.version'
    if (Test-Path $versionFile) {
        $v = Get-Content -LiteralPath $versionFile -Raw | ConvertFrom-Json
        $found = "$($v.MajorVersion).$($v.MinorVersion).$($v.PatchVersion)"
        if ($found -ne $pin) { Report 'FAIL' "Unreal Engine $pin" "$EngineRoot is $found" }
        else {
            $source = Test-Path (Join-Path $EngineRoot 'Engine\Build\SourceDistribution.txt')
            $kind = if ($source) { 'source build: Editor, Server and Client targets' } else { 'Launcher build: Editor target only' }
            Report 'ok' "Unreal Engine $pin" "$EngineRoot ($kind)"
            if ($source) {
                $cfg = Join-Path $EngineRoot 'Engine\Saved\UnrealBuildTool\BuildConfiguration.xml'
                if ((Test-Path $cfg) -and ((Get-Content -LiteralPath $cfg -Raw) -match '<CompilerVersion>14\.50\.')) { Report 'ok' 'Engine MSVC pin' $cfg }
                else { Report 'FAIL' 'Engine MSVC pin' 'run scripts\source-engine-windows.ps1 (pins MSVC 14.50.35717)' }
            }
        }
    } else { Report 'FAIL' "Unreal Engine $pin" "no Engine\Build\Build.version under $EngineRoot" }
} else {
    Report 'FAIL' "Unreal Engine $pin" 'set UE_ROOT (or pass -EngineRoot)'
}

# Checkout.
Push-Location $repoRoot
try {
    $pointers = @(git lfs ls-files 2>$null | Where-Object { $_ -match '^[0-9a-f]+ - ' })
    if ($pointers.Count) { Report 'FAIL' 'LFS content' "$($pointers.Count) files are still pointers: git lfs pull" } else { Report 'ok' 'LFS content' 'every LFS file is checked out' }
    $long = git config --get core.longpaths
    $depth = (Get-Location).Path.Length
    if ($depth -gt 120 -and $long -ne 'true') { Report 'note' 'Path length' "checkout path is $depth characters; consider git config core.longpaths true" }
} finally { Pop-Location }

$freeGb = [math]::Round((Get-PSDrive ($repoRoot.Substring(0, 1))).Free / 1GB)
if ($freeGb -ge 150) { Report 'ok' 'Free disk' "$freeGb GB on $($repoRoot.Substring(0, 2))" }
else { Report 'note' 'Free disk' "$freeGb GB; a source engine plus DDC and staged builds need about 300 GB" }

if ($script:failed) { "$($script:failed) required item(s) missing"; exit 1 }
'All required items present.'
exit 0
