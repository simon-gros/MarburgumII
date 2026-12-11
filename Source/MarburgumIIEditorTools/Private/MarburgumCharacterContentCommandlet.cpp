#include "MarburgumCharacterContentCommandlet.h"

#include "AssetCompilingManager.h"
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Factories/FbxImportUI.h"
#include "Factories/FbxSkeletalMeshImportData.h"
#include "Factories/TextureFactory.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "Animation/Skeleton.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/Package.h"
#include "MaterialDomain.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumCharacterContent, Log, All);

namespace MarburgumCharacterContent
{
    constexpr const TCHAR* SkeletonPath = TEXT("/Game/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin");
    // ADR-038: matte, not plastic.
    constexpr float Roughness = 0.85f;
    constexpr float Specular = 0.25f;

    /** The creator bodies this commandlet builds: id (as in the account contract) and folder name. */
    struct FCharacter
    {
        const TCHAR* Id;
        const TCHAR* Name;
    };

    constexpr FCharacter Characters[] = {
        { TEXT("protagonist"), TEXT("Protagonist") },
        { TEXT("maja"), TEXT("Maja") },
        { TEXT("tone"), TEXT("Tone") },
    };

    const FCharacter* Find(const FString& Id)
    {
        for (const FCharacter& Character : Characters)
        {
            if (Id == Character.Id)
            {
                return &Character;
            }
        }
        return nullptr;
    }

    UPackage* OpenPackage(const FString& PackageName)
    {
        UPackage* Package = FPackageName::DoesPackageExist(PackageName) ? LoadPackage(nullptr, *PackageName, LOAD_None) : CreatePackage(*PackageName);
        if (Package)
        {
            Package->FullyLoad();
        }
        return Package;
    }

    UTexture2D* ImportTexture(const FString& File, const FString& PackageName, bool bNormal, TArray<UPackage*>& Dirty)
    {
        if (!IFileManager::Get().FileExists(*File))
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR missing %s"), *File);
            return nullptr;
        }
        UPackage* Package = OpenPackage(PackageName);
        const FString Name = FPackageName::GetShortName(PackageName);
        // Keep what the previous texture was set to beyond its pixels.
        TOptional<TextureGroup> Group;
        TOptional<bool> bNeverStream;
        if (const UTexture2D* Previous = FindObject<UTexture2D>(Package, *Name))
        {
            Group = Previous->LODGroup;
            bNeverStream = Previous->NeverStream;
        }
        UTextureFactory* Factory = NewObject<UTextureFactory>();
        Factory->AddToRoot();
        UTextureFactory::SuppressImportOverwriteDialog();
        bool bCancelled = false;
        UObject* Object = Factory->FactoryCreateFile(UTexture2D::StaticClass(), Package, FName(*Name), RF_Public | RF_Standalone, File, nullptr, GWarn, bCancelled);
        Factory->RemoveFromRoot();
        UTexture2D* Texture = Cast<UTexture2D>(Object);
        if (!Texture)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR could not import %s"), *File);
            return nullptr;
        }
        FAssetCompilingManager::Get().FinishAllCompilation();
        Texture->PreEditChange(nullptr);
        Texture->SRGB = !bNormal;
        Texture->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
        // Blender bakes OpenGL-style (Y up) tangent-space normals; Unreal expects DirectX-style.
        Texture->bFlipGreenChannel = bNormal;
        Texture->LODGroup = Group.Get(TEXTUREGROUP_Character);
        Texture->NeverStream = bNeverStream.Get(false);
        Texture->PostEditChange();
        Package->MarkPackageDirty();
        Dirty.AddUnique(Package);
        UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR texture %s %dx%d srgb=%d normal=%d flipgreen=%d group=%d"), *Texture->GetPathName(),
            static_cast<int32>(Texture->Source.GetSizeX()), static_cast<int32>(Texture->Source.GetSizeY()), Texture->SRGB ? 1 : 0, bNormal ? 1 : 0, Texture->bFlipGreenChannel ? 1 : 0,
            static_cast<int32>(Texture->LODGroup));
        return Texture;
    }

    template <typename T>
    T* Expression(UMaterial* Material, int32 X, int32 Y)
    {
        T* Node = NewObject<T>(Material);
        Node->MaterialExpressionEditorX = X;
        Node->MaterialExpressionEditorY = Y;
        Material->GetExpressionCollection().AddExpression(Node);
        return Node;
    }

    UMaterial* EnsureMaterial(const FString& PackageName, UTexture2D* BaseColor, UTexture2D* Normal, TArray<UPackage*>& Dirty)
    {
        UPackage* Package = OpenPackage(PackageName);
        const FString Name = FPackageName::GetShortName(PackageName);
        if (UMaterial* Existing = Package ? FindObject<UMaterial>(Package, *Name) : nullptr)
        {
            UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR material %s kept"), *Existing->GetPathName());
            return Existing;
        }
        if (!Package)
        {
            return nullptr;
        }
        UMaterial* Material = NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
        Material->MaterialDomain = MD_Surface;
        Material->BlendMode = BLEND_Opaque;
        Material->SetShadingModel(MSM_DefaultLit);
        UMaterialExpressionTextureSample* Color = Expression<UMaterialExpressionTextureSample>(Material, -500, 0);
        Color->Texture = BaseColor;
        Color->SamplerType = SAMPLERTYPE_Color;
        UMaterialExpressionTextureSample* Bumps = Expression<UMaterialExpressionTextureSample>(Material, -500, 300);
        Bumps->Texture = Normal;
        Bumps->SamplerType = SAMPLERTYPE_Normal;
        const auto Constant = [&](float Value, int32 Y)
        {
            UMaterialExpressionConstant* Node = Expression<UMaterialExpressionConstant>(Material, -250, Y);
            Node->R = Value;
            return Node;
        };
        UMaterialEditorOnlyData* Ed = Material->GetEditorOnlyData();
        Ed->BaseColor.Connect(0, Color);
        Ed->Normal.Connect(0, Bumps);
        Ed->Roughness.Connect(0, Constant(Roughness, 600));
        Ed->Specular.Connect(0, Constant(Specular, 700));
        Ed->Metallic.Connect(0, Constant(0.0f, 800));
        Material->PreEditChange(nullptr);
        Material->PostEditChange();
        Material->MarkPackageDirty();
        Dirty.AddUnique(Package);
        UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR material %s created"), *Material->GetPathName());
        return Material;
    }

    USkeletalMesh* ImportBody(const FString& File, const FString& Folder, const FString& MeshName, USkeleton* Skeleton, UPhysicsAsset* KeepPhysics)
    {
        if (!IFileManager::Get().FileExists(*File))
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR missing %s"), *File);
            return nullptr;
        }
        // The protagonist was imported with the legacy FBX importer (CHARACTER_PROTAGONIST.md); keep that path.
        if (IConsoleVariable* Interchange = IConsoleManager::Get().FindConsoleVariable(TEXT("Interchange.FeatureFlags.Import.FBX")))
        {
            Interchange->Set(false, ECVF_SetByCode);
        }
        UFbxImportUI* Options = NewObject<UFbxImportUI>();
        Options->bImportMesh = true;
        Options->bImportAsSkeletal = true;
        Options->MeshTypeToImport = FBXIT_SkeletalMesh;
        Options->OriginalImportType = FBXIT_SkeletalMesh;
        Options->Skeleton = Skeleton;
        Options->bImportMaterials = false;
        Options->bImportTextures = false;
        Options->bImportAnimations = false;
        Options->bCreatePhysicsAsset = KeepPhysics == nullptr;
        Options->PhysicsAsset = KeepPhysics;
        Options->bAutomatedImportShouldDetectType = false;
        Options->SkeletalMeshImportData->bImportMorphTargets = false;
        Options->SkeletalMeshImportData->bUpdateSkeletonReferencePose = false;
        Options->SkeletalMeshImportData->bUseT0AsRefPose = false;

        UAssetImportTask* Task = NewObject<UAssetImportTask>();
        Task->Filename = File;
        Task->DestinationPath = Folder;
        Task->DestinationName = MeshName;
        Task->bReplaceExisting = true;
        Task->bAutomated = true;
        Task->bSave = false;
        Task->Options = Options;
        IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
        AssetTools.ImportAssetTasks({ Task });
        FAssetCompilingManager::Get().FinishAllCompilation();
        return LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, *MeshName, *MeshName), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }

    bool Build(const FCharacter& Character)
    {
        const FString Name = Character.Name;
        const FString Source = FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceArt/Characters"), Name);
        const FString Folder = FString::Printf(TEXT("/Game/Characters/%s"), *Name);
        USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, SkeletonPath);
        if (!Skeleton)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR missing %s"), SkeletonPath);
            return false;
        }
        TArray<UPackage*> Dirty;
        UTexture2D* BaseColor = ImportTexture(FPaths::Combine(Source, Name + TEXT("_BaseColor.png")), Folder / (Name + TEXT("_BaseColor")), false, Dirty);
        UTexture2D* Normal = ImportTexture(FPaths::Combine(Source, Name + TEXT("_Normal.png")), Folder / (Name + TEXT("_Normal")), true, Dirty);
        if (!BaseColor || !Normal)
        {
            return false;
        }
        UMaterial* Material = EnsureMaterial(Folder / (TEXT("M_") + Name), BaseColor, Normal, Dirty);
        if (!Material)
        {
            return false;
        }

        const FString MeshName = TEXT("SKM_") + Name;
        USkeletalMesh* Previous = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, *MeshName, *MeshName), nullptr, LOAD_NoWarn | LOAD_Quiet);
        UPhysicsAsset* KeepPhysics = Previous ? Previous->GetPhysicsAsset() : nullptr;
        if (Previous)
        {
            UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR before %s bounds=%s physics=%s"), *Previous->GetPathName(),
                *Previous->GetBounds().BoxExtent.ToString(), KeepPhysics ? *KeepPhysics->GetPathName() : TEXT("none"));
        }
        USkeletalMesh* Mesh = ImportBody(FPaths::Combine(Source, MeshName + TEXT(".fbx")), Folder, MeshName, Skeleton, KeepPhysics);
        if (!Mesh)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR import of %s failed"), *MeshName);
            return false;
        }
        Mesh->PreEditChange(nullptr);
        TArray<FSkeletalMaterial>& Slots = Mesh->GetMaterials();
        if (Slots.Num() != 1)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR %s has %d material slots, expected 1"), *MeshName, Slots.Num());
            return false;
        }
        Slots[0].MaterialInterface = Material;
        if (KeepPhysics)
        {
            Mesh->SetPhysicsAsset(KeepPhysics);
        }
        Mesh->PostEditChange();
        Mesh->MarkPackageDirty();
        Dirty.AddUnique(Mesh->GetOutermost());
        if (UPhysicsAsset* Physics = Mesh->GetPhysicsAsset())
        {
            Dirty.AddUnique(Physics->GetOutermost());
        }

        const FSkeletalMeshRenderData* Render = Mesh->GetResourceForRendering();
        const int32 Vertices = Render && Render->LODRenderData.Num() ? Render->LODRenderData[0].GetNumVertices() : 0;
        const bool bOnMannequin = Mesh->GetSkeleton() == Skeleton;
        UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR after %s skeleton=%s bones=%d vertices=%d bounds=%s material=%s physics=%s"), *Mesh->GetPathName(),
            Mesh->GetSkeleton() ? *Mesh->GetSkeleton()->GetPathName() : TEXT("none"), Mesh->GetRefSkeleton().GetNum(), Vertices,
            *Mesh->GetBounds().BoxExtent.ToString(), *Material->GetPathName(), Mesh->GetPhysicsAsset() ? *Mesh->GetPhysicsAsset()->GetPathName() : TEXT("none"));
        if (!bOnMannequin)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR %s is not on %s"), *MeshName, SkeletonPath);
            return false;
        }
        if (!UEditorLoadingAndSavingUtils::SavePackages(Dirty, false))
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR could not save %s"), *Name);
            return false;
        }
        UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR saved %s packages=%d"), *Name, Dirty.Num());
        return true;
    }
}

UMarburgumCharacterContentCommandlet::UMarburgumCharacterContentCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 UMarburgumCharacterContentCommandlet::Main(const FString& Params)
{
    FString Ids;
    FParse::Value(*Params, TEXT("Characters="), Ids, false);
    TArray<FString> List;
    Ids.ParseIntoArray(List, TEXT(","));
    if (List.IsEmpty())
    {
        for (const MarburgumCharacterContent::FCharacter& Character : MarburgumCharacterContent::Characters)
        {
            List.Add(Character.Id);
        }
    }
    bool bOk = true;
    for (const FString& Id : List)
    {
        const MarburgumCharacterContent::FCharacter* Character = MarburgumCharacterContent::Find(Id);
        if (!Character)
        {
            UE_LOG(LogMarburgumCharacterContent, Error, TEXT("MB2CHAR unknown character %s"), *Id);
            bOk = false;
            continue;
        }
        bOk &= MarburgumCharacterContent::Build(*Character);
    }
    UE_LOG(LogMarburgumCharacterContent, Display, TEXT("MB2CHAR result=%d"), bOk ? 0 : 1);
    return bOk ? 0 : 1;
}
