#!/usr/bin/env bash
# Import the creator bodies (ADR-095) with the C++ editor commandlet (MarburgumIIEditorTools):
#   SourceArt/Characters/<Name>/SKM_<Name>.fbx, <Name>_BaseColor.png, <Name>_Normal.png
#   -> Content/Characters/<Name>/SKM_<Name> on the mannequin skeleton, M_<Name>, both textures
# Usage: scripts/create-character-content.sh [id,id,...|all]   (default: all)
# The commandlet lives in the Editor target, so build MarburgumIIEditor first.
set -euo pipefail

repo_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
ue_root="${UE_ROOT:-}"
which="${1:-all}"
if [[ "$which" == "all" ]]; then which="maja,tone"; fi
which_lower="${which,,}"
if [[ ",${which_lower//[[:space:]]/}," == *,protagonist,* ]]; then
    echo 'The Protagonist uses checked-in multi-material assets; see Docs/CHARACTER_PROTAGONIST.md for reimport guidance.' >&2
    exit 2
fi

if [[ -z "$ue_root" ]]; then
    echo "Set UE_ROOT to your Unreal Engine 5.8.4 installation root." >&2
    exit 2
fi

characters=()
if [[ "$which" != "all" ]]; then
    characters=(-Characters="$which")
fi

"$repo_root/scripts/check-engine-version.sh" "$ue_root"

"$ue_root/Engine/Binaries/Linux/UnrealEditor-Cmd" "$repo_root/MarburgumII.uproject" \
    -run=MarburgumCharacterContent "${characters[@]}" \
    -unattended -nop4 -nosplash -nullrhi -stdout -FullStdOutLogOutput
