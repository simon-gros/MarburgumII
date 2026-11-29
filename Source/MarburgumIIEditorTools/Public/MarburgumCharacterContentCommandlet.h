#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "MarburgumCharacterContentCommandlet.generated.h"

/**
 * Imports a creator body from SourceArt onto the template mannequin skeleton (ADR-023, ADR-055, ADR-095).
 *
 *   UnrealEditor-Cmd MarburgumII.uproject -run=MarburgumCharacterContent -Characters=protagonist,<id>
 *
 * For each character <Name> (its folder under SourceArt/Characters and Content/Characters):
 *   SourceArt/Characters/<Name>/<Name>_BaseColor.png  ->  /Game/Characters/<Name>/<Name>_BaseColor   (sRGB)
 *   SourceArt/Characters/<Name>/<Name>_Normal.png     ->  /Game/Characters/<Name>/<Name>_Normal      (normal map; green
 *                                                         flipped, because Blender writes OpenGL-style normals)
 *   SourceArt/Characters/<Name>/SKM_<Name>.fbx        ->  /Game/Characters/<Name>/SKM_<Name> on SK_Mannequin with the
 *                                                         legacy FBX importer, material M_<Name>, physics asset
 *                                                         SKM_<Name>_PhysicsAsset (kept when it exists, else generated)
 * M_<Name> is built when missing: both maps, roughness 0.85, specular 0.25, metallic 0 (ADR-038). An existing material
 * is left as it is. Existing textures keep their LOD group and streaming settings; only the pixels change. The run
 * fails unless the mesh ends up on SK_Mannequin with the expected material.
 *
 * Replaces the one-off editor Python of the protagonist's first import (ADR-018: no Python in the repository).
 */
UCLASS()
class UMarburgumCharacterContentCommandlet : public UCommandlet
{
    GENERATED_BODY()

public:
    UMarburgumCharacterContentCommandlet();
    virtual int32 Main(const FString& Params) override;
};
