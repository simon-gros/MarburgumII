# Windows twin of create-character-content.sh (same commandlet and arguments).
# Import the creator bodies (ADR-095) with the C++ editor commandlet (MarburgumIIEditorTools):
#   SourceArt/Characters/<Name>/SKM_<Name>.fbx, <Name>_BaseColor.png, <Name>_Normal.png
#   -> Content/Characters/<Name>/SKM_<Name> on the mannequin skeleton, M_<Name>, both textures
# Usage: scripts\create-character-content.ps1 [id,id,...|all]   (default: all)
# The commandlet lives in the Editor target, so build MarburgumIIEditor first.
param([string]$Which = 'all')
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'lib\MarburgumSmoke.psm1') -Force -DisableNameChecking

$repoRoot = Get-RepoRoot
if (-not $Which -or $Which -eq 'all') { $Which = 'maja,tone' }
if (($Which -split ',' | ForEach-Object { $_.Trim() }) -contains 'protagonist') {
    throw 'The Protagonist uses checked-in multi-material assets; see Docs/CHARACTER_PROTAGONIST.md for reimport guidance.'
}

if (-not $env:UE_ROOT) { Exit-Usage 'Set UE_ROOT to your Unreal Engine 5.9.0 installation root.' }

$characters = @()
if ($Which -cne 'all') { $characters = @("-Characters=$Which") }

$ue = Assert-EngineRoot

& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" (Join-Path $repoRoot 'MarburgumII.uproject') `
    '-run=MarburgumCharacterContent' @characters `
    -unattended -nop4 -nosplash -nullrhi -stdout -FullStdOutLogOutput
exit $LASTEXITCODE
