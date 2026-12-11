#include "MarburgumVehicle.h"
#include "MarburgumImportedVehicleTuning.h"
#include "MarburgumTrafficDriving.h"
#include "Misc/Crc.h"
#include "MarburgumTrafficRoute.h"
#include "Components/SplineComponent.h"

#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PhysicsVolume.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "MarburgumCharacter.h"
#include "MarburgumGameState.h"
#include "MarburgumGround.h"
#include "MarburgumNetworkContract.h"
#include "MarburgumVehicleContract.h"
#include "MarburgumVehicleDynamics.h"
#include "MarburgumVehicleDamage.h"
#include "MarburgumVehiclePartPresentation.h"
#include "Kismet/GameplayStatics.h"
#include "CascadeFunctionLibrary.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "UObject/Package.h"

using namespace MarburgumII::Vehicles;

namespace
{
    constexpr uint8 SmokeEffectFlag = 1;
    constexpr uint8 FireEffectFlag = 2;
    constexpr uint8 WreckEffectFlag = 4;
    constexpr double Cm = CentimetresPerMetre;
    /** Newtons to Unreal's force unit (kg cm / s^2). */
    constexpr double NewtonsToUnreal = CentimetresPerMetre;
    /** A rider has to be roughly level with the door, not on the bridge above it. */
    constexpr double EnterHeightToleranceCm = 250.0;
    /** How far above and below a door point the ground is looked for when someone steps out. */
    constexpr double ExitProbeUpCm = 150.0;
    constexpr double ExitProbeDownCm = 300.0;
    /** Nobody climbs into a car rolling faster than a brisk walk (audit C-02); the original refused moving boarding too. */
    constexpr double MaxBoardingSpeedMps = 1.5;
    /** Ground steeper than this, or another car's roof, is no place to step out onto (audit C-14). */
    constexpr double MinExitGroundNormalZ = 0.7;
    /** Last-resort exit ring around a boxed-in car, in metres from its centre (audit C-04). */
    constexpr double ExitRingRadiiM[] = { 1.5, 3.0 };
    constexpr int32 ExitRingSpots = 8;

    static_assert(WheelCount == static_cast<int32>(EMarburgumVehiclePart::Bonnet));

    void IgnoreRiders(const AActor& Vehicle, FCollisionQueryParams& Params)
    {
        Params.AddIgnoredActor(&Vehicle);
        TArray<AActor*> Attached;
        Vehicle.GetAttachedActors(Attached);
        Params.AddIgnoredActors(Attached);
    }
}

AMarburgumVehicle::AMarburgumVehicle()
{
    PrimaryActorTick.bCanEverTick = true;
    // Forces must be in before the physics step that integrates them.
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    bReplicates = true;
    // The server's body state travels in Motion and clients interpolate it, as the original did; the
    // engine's own movement replication would fight that.
    SetReplicatingMovement(false);
    SetNetUpdateFrequency(30.f);
    NetPriority = 2.f;

    Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
    Body->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
    Body->SetLinearDamping(0.f);
    Body->SetAngularDamping(static_cast<float>(AngularDamping));
    Body->SetCanEverAffectNavigation(false);
    Body->SetShouldUpdatePhysicsVolume(false);
    RootComponent = Body;

    Shell = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Shell"));
    Shell->SetupAttachment(Body);
    Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Shell->SetCanEverAffectNavigation(false);

    for (int32 Index = 0; Index < WheelCount; ++Index)
    {
        UStaticMeshComponent* Wheel = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Wheel%d"), Index));
        Wheel->SetupAttachment(Body);
        Wheel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Wheel->SetCanEverAffectNavigation(false);
        Wheels.Add(Wheel);

        USceneComponent* Hinge = CreateDefaultSubobject<USceneComponent>(*FString::Printf(TEXT("DoorHinge%d"), Index));
        Hinge->SetupAttachment(Shell);
        DoorHinges.Add(Hinge);

        UStaticMeshComponent* Door = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Door%d"), Index));
        Door->SetupAttachment(Hinge);
        Door->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Door->SetCanEverAffectNavigation(false);
        Doors.Add(Door);
    }
    for (int32 Index = WheelCount; Index < MarburgumII::VehicleParts::Count; ++Index)
    {
        UStaticMeshComponent* Panel = CreateDefaultSubobject<UStaticMeshComponent>(
            FName(*FString::Printf(TEXT("Part_%s"), MarburgumII::VehicleParts::Sockets[Index])));
        Panel->SetupAttachment(Shell);
        Panel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Panel->SetCanEverAffectNavigation(false);
        BodyPanels.Add(Panel);
    }
}

void AMarburgumVehicle::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMarburgumVehicle, Occupants);
    DOREPLIFETIME(AMarburgumVehicle, Motion);
    DOREPLIFETIME(AMarburgumVehicle, DamageEffects);
    DOREPLIFETIME(AMarburgumVehicle, MissingVehicleParts);
}

const FVehicleDefinition* AMarburgumVehicle::GetDefinition() const
{
    const FVehicleDefinition* Base = FindDefinition(DefinitionId.ToString());
    FName TuningId = ImportedTuningId;
    if (TuningId.IsNone() && GeneratedShell)
    {
        // Placements that predate ImportedTuningId resolve from their generated folder (ImportedVehicleFolders, audit B-02).
        TuningId = ImportedTuningIdForPackage(GeneratedShell->GetOutermost()->GetName());
    }
    if (!Base || TuningId.IsNone()) { return Base; }
    if (CachedTuningBase != Base || CachedTuningId != TuningId)
    {
        CachedTuningBase = Base;
        CachedTuningId = TuningId;
        CachedTunedDefinition.Reset();
        if (const FImportedVehicleTuning* Tuning = FindImportedVehicleTuning(TuningId))
        {
            CachedTunedDefinition = MakeUnique<FVehicleDefinition>(ApplyImportedVehicleTuning(*Base, *Tuning));
        }
    }
    return CachedTunedDefinition ? CachedTunedDefinition.Get() : Base;
}

FText AMarburgumVehicle::GetDisplayName() const
{
    const FVehicleDefinition* Definition = GetDefinition();
    return Definition ? FText::FromString(Definition->Name) : FText::FromName(DefinitionId);
}

void AMarburgumVehicle::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyDefinition();
}

void AMarburgumVehicle::ApplyDefinition()
{
    const FVehicleDefinition* Definition = GetDefinition();
    if (!Definition)
    {
        UE_LOG(LogMarburgumNet, Warning, TEXT("%s role=%s event=unknown_definition vehicle=%s definition=%s"), LogPrefix,
            HasAuthority() ? TEXT("server") : TEXT("client"), *VehicleId.ToString(), *DefinitionId.ToString());
        return;
    }
    const FString Id = Definition->Id;
    Body->SetBoxExtent(CollisionHalfExtentCm(*Definition));

    // The bodywork's origin is the ground under the middle of the axles; on unloaded springs the ground
    // is the suspension's length and a tyre below the mounts (vehicle.cpp build_views).
    Shell->SetRelativeLocation(LocalPointCm(0.0, WheelAttachY - Definition->SuspensionRestLength - Definition->WheelRadius, 0.0));
    if (GeneratedShell)
    {
        Shell->SetStaticMesh(GeneratedShell);
    }
    else if (!Shell->GetStaticMesh())
    {
        Shell->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *BodyMeshPath(Id), nullptr, LOAD_NoWarn | LOAD_Quiet));
    }
    for (int32 Index = 0; Index < WheelCount; ++Index)
    {
        Wheels[Index]->SetRelativeLocation(WheelAttachCm(*Definition, Index) - FVector(0.0, 0.0, Definition->SuspensionRestLength * Cm));
        if (GeneratedShell && GeneratedWheels.IsValidIndex(Index) && GeneratedWheels[Index])
        {
            Wheels[Index]->SetStaticMesh(GeneratedWheels[Index]);
        }
        else if (!Wheels[Index]->GetStaticMesh())
        {
            Wheels[Index]->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, *WheelMeshPath(Id, Index), nullptr, LOAD_NoWarn | LOAD_Quiet));
        }
    }

    using namespace MarburgumII::VehicleParts;
    MountedVehicleParts = 0;
    const UStaticMesh* BodyMesh = Shell->GetStaticMesh();
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const auto Part = static_cast<EMarburgumVehiclePart>(Index);
        const UStaticMeshSocket* Socket = BodyMesh ? BodyMesh->FindSocket(Sockets[Index]) : nullptr;
        const bool bDoor = Index < WheelCount;
        UStaticMeshComponent* MeshComponent = bDoor ? Doors[Index].Get() : BodyPanels[Index - WheelCount].Get();
        USceneComponent* Mount = bDoor ? DoorHinges[Index].Get() : static_cast<USceneComponent*>(MeshComponent);
        const TObjectPtr<UStaticMesh>* AuthoredMesh = GeneratedParts.Find(Part);
        UStaticMesh* Mesh = AuthoredMesh ? AuthoredMesh->Get() : nullptr;
        if (Socket && bDoor && !Mesh && !GeneratedShell)
        {
            // Legacy stock doors keep their original socket semantics and mesh path.
            Mesh = LoadObject<UStaticMesh>(nullptr, *DoorMeshPath(Id, Index), nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        MeshComponent->SetStaticMesh(Socket ? Mesh : nullptr);
        if (Socket && Mesh)
        {
            const FQuat Rest = AuthoredMesh && *AuthoredMesh ? Socket->RelativeRotation.Quaternion() : FQuat::Identity;
            const FVector Scale = AuthoredMesh && *AuthoredMesh ? Socket->RelativeScale : FVector::OneVector;
            Mount->SetRelativeTransform(FTransform(Rest, Socket->RelativeLocation, Scale));
            if (bDoor) { RestDoorRotation[Index] = Rest; }
            MountedVehicleParts |= Bit(Part);
        }
    }
    OnRep_MissingVehicleParts();
}

void AMarburgumVehicle::OnRep_MissingVehicleParts()
{
    using namespace MarburgumII::VehicleParts;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const auto Part = static_cast<EMarburgumVehiclePart>(Index);
        UStaticMeshComponent* Mesh = Index < WheelCount ? Doors[Index].Get() : BodyPanels[Index - WheelCount].Get();
        Mesh->SetVisibility(ShouldShow(Mesh->GetStaticMesh() != nullptr, (MountedVehicleParts & Bit(Part)) != 0, MissingVehicleParts, Part));
    }
}

void AMarburgumVehicle::BeginPlay()
{
    Super::BeginPlay();
    ApplyDefinition();
    if (VehicleId.IsNone())
    {
        VehicleId = FName(GetName());
    }
    const FVehicleDefinition* Definition = GetDefinition();
    if (HasAuthority() && Definition)
    {
        // Only the server simulates (the original's "a car is frozen until the server claims it").
        Body->SetMassOverrideInKg(NAME_None, static_cast<float>(Definition->Mass), true);
        // A low centre of mass keeps an arcade car from tipping over in a turn it should hold.
        Body->SetCenterOfMass(LocalPointCm(Definition->CentreOfMass));
        Body->SetSimulatePhysics(true);
        // A car put down a little above the road settles on its springs in its first frames, and the forces the
        // crash detector subtracts (ADR-096) are not yet the body's: that read as a 1.5-1.8 m/s crash on every car
        // spawned on the level (ADR-105). The detector starts quiet, as after a crash.
        ImpactQuiet = SpawnSettleSeconds;
        // The vehicle smoke shrinks the distance a car is sent to players within, so that only the
        // occupants' rule in IsNetRelevantFor keeps it updating for them (ADR-056).
        float NetCullM = 0.f;
        if (FParse::Value(FCommandLine::Get(), TEXT("MB2VehicleNetCullM="), NetCullM) && NetCullM > 0.f)
        {
            SetNetCullDistanceSquared(FMath::Square(NetCullM * static_cast<float>(Cm)));
        }
        for (TActorIterator<APhysicsVolume> It(GetWorld()); It; ++It)
        {
            if (It->bWaterVolume)
            {
                WaterVolumes.Add(*It);
            }
        }
        Motion.Location = GetActorLocation();
        Motion.Rotation = GetActorQuat();
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=vehicle_ready vehicle=%s definition=%s location=%s water_volumes=%d net_cull_m=%.0f"),
            LogPrefix, *VehicleId.ToString(), Definition->Id, *GetActorLocation().ToString(), WaterVolumes.Num(),
            FMath::Sqrt(GetNetCullDistanceSquared()) / Cm);
    }
    else
    {
        // A client's car is placed where the server says; it blocks walkers but never simulates.
        Body->SetSimulatePhysics(false);
    }
}

void AMarburgumVehicle::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (HasAuthority())
    {
        PruneOccupantsAuthority();
        StepTrafficAuthority();
        StepPhysicsAuthority(DeltaSeconds);
#if WITH_DEV_AUTOMATION_TESTS
        TickLentTrafficFixture();
#endif
    }
    else
    {
        FollowServerMotion(DeltaSeconds);
    }
    if (GetNetMode() != NM_DedicatedServer)
    {
        UpdateWheels(DeltaSeconds);
        AnimateDoors(DeltaSeconds);
        UpdateVehiclePresentation(DeltaSeconds);
    }
}

bool AMarburgumVehicle::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
    // A player's own car never goes stale under them, whatever the server takes their view to be: past the
    // cull distance it stopped updating while the server drove on, and getting out snapped it (ADR-056).
    const APlayerController* Viewer = Cast<APlayerController>(RealViewer);
    if (Viewer && Viewer->PlayerState && !FindSeatOf(Viewer->PlayerState).IsNone())
    {
        return true;
    }
    return Super::IsNetRelevantFor(RealViewer, ViewTarget, SrcLocation);
}

struct AMarburgumVehicle::FDamageRuntime
{
    MarburgumII::VehicleDamage::FState State;
#if WITH_DEV_AUTOMATION_TESTS
    double SmokeTestStart = -1.0;
#endif
};

#if WITH_DEV_AUTOMATION_TESTS
int32 AMarburgumVehicle::GetDamageSmokeTestStage() const
{
    if (DamageEffects & WreckEffectFlag) return ActiveDamageEmitter ? 3 : 4;
    if (!ActiveDamageEmitter) return 0;
    return (DamageEffects & FireEffectFlag) ? 2 : 1;
}
#endif

void AMarburgumVehicle::OnRep_DamageEffects()
{
    if (GetNetMode() == NM_DedicatedServer) return;
    if (ActiveDamageEmitter)
    {
        ActiveDamageEmitter->DestroyComponent();
        ActiveDamageEmitter = nullptr;
    }
    const TCHAR* Asset = (DamageEffects & FireEffectFlag) ? TEXT("/Game/StarterContent/Particles/P_Fire.P_Fire")
        : (DamageEffects & SmokeEffectFlag) ? TEXT("/Game/StarterContent/Particles/P_Smoke.P_Smoke") : nullptr;
    if (!Asset) return;
    if (UParticleSystem* Effect = LoadObject<UParticleSystem>(nullptr, Asset))
    {
        const FVehicleDefinition* Def = GetDefinition();
        const FVector Bonnet(Def ? Def->BodyLength * 32.0 : 120.0, 0.0, 42.0);
        ActiveDamageEmitter = UCascadeFunctionLibrary::SpawnEmitterAttached(Effect, Body, NAME_None, Bonnet,
            FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false);
    }
}

void AMarburgumVehicle::MulticastVehicleBlast_Implementation()
{
    if (GetNetMode() == NM_DedicatedServer) return;
    const FVector Origin = GetActorLocation();
    UParticleSystem* Effect = LoadObject<UParticleSystem>(nullptr, TEXT("/Game/StarterContent/Particles/P_Explosion.P_Explosion"));
    const bool bEmitter = Effect && UCascadeFunctionLibrary::SpawnEmitterAtLocation(GetWorld(), Effect, Origin) != nullptr;
    USoundBase* Sound = LoadObject<USoundBase>(nullptr, TEXT("/Game/StarterContent/Audio/Explosion_Cue.Explosion_Cue"));
    if (Sound) UGameplayStatics::PlaySoundAtLocation(this, Sound, Origin);
#if WITH_DEV_AUTOMATION_TESTS
    if (FParse::Param(FCommandLine::Get(), TEXT("MB2VehicleFireObserve")))
        UE_LOG(LogMarburgumNet, Display, TEXT("MB2FIRE event=blast emitter=%d sound_requested=%d"), bEmitter ? 1 : 0, Sound ? 1 : 0);
#endif
}

// ---- Server simulation ----

void AMarburgumVehicle::StepPhysicsAuthority(float DeltaSeconds)
{
    using namespace MarburgumII::Vehicles::Dynamics;
    const FVehicleDefinition* Definition = GetDefinition();
    if (!Definition || DeltaSeconds <= 0.f || !Body->IsSimulatingPhysics())
    {
        return;
    }

    // Held intent lapses: a driver whose held keys stopped arriving leaves a braking car (ADR-039), one who let go
    // of everything coasts, and a car with nobody at the wheel rests on its brake.
    const double Now = GetWorld()->GetTimeSeconds();
    if (bInputLive && Now - InputAt > InputExpirySeconds)
    {
        bInputLive = false;
        Brake = BrakeAfterLapsedIntent(GetOccupant(GetDriverSeatId()) != nullptr, Throttle, Brake, Steer, bHandbrake);
        Throttle = 0.f;
        Steer = 0.f;
        bHandbrake = false;
    }

    const FTransform Transform = Body->GetComponentTransform();
    const FVector Velocity = Body->GetPhysicsLinearVelocity();
    const FVector Spin = Body->GetPhysicsAngularVelocityInRadians();
    const FVector Centre = Body->GetCenterOfMass();
    const FVector Forward = Transform.GetUnitAxis(EAxis::X);
    const FVector Right = Transform.GetUnitAxis(EAxis::Y);
    const FVector Up = Transform.GetUnitAxis(EAxis::Z);

    namespace Damage = MarburgumII::VehicleDamage;
    const auto Random = [](int32 Min, int32 Max) { return FMath::RandRange(Min, Max); };
    if (!DamageRuntime) DamageRuntime = MakeShared<FDamageRuntime>();
    auto& DamageState = DamageRuntime->State;
#if WITH_DEV_AUTOMATION_TESTS
    static const FName TestVehicle = [] { FString Name; FParse::Value(FCommandLine::Get(), TEXT("MB2VehicleFireFixture="), Name); return FName(*Name); }();
    if (!TestVehicle.IsNone() && VehicleId == TestVehicle && GetNetMode() == NM_DedicatedServer)
    {
        const AGameStateBase* GameState = GetWorld()->GetGameState();
        double& Start = DamageRuntime->SmokeTestStart;
        if (Start < 0.0 && GameState && GameState->PlayerArray.Num() >= 2) Start = Now;
        if (Start >= 0.0 && !DamageState.bWrecked)
        {
            const double Elapsed = Now - Start;
            using namespace MarburgumII::VehicleCondition;
            const double Target = Elapsed >= 40.0 ? FireBelowHealth - 1.0 : Elapsed >= 14.0 ? SmokeBelowHealth - 1.0 : MaxHealth;
            DamageState.Health = FMath::Min(DamageState.Health, Target);
        }
    }
#endif
    // Feed the vehicle's existing impact gate into the original damage rules.
    // This does not claim the old authority's contact reconstruction for shallow impacts.
    // A crash: the body's velocity jumped further than the wheels can move it.
    bool bPartsChanged = false;
    ImpactQuiet = FMath::Max(0.0, ImpactQuiet - DeltaSeconds);
    // What last frame's own springs, tyres, drag and gravity explain is not a crash (the original's DetectCrash,
    // audit B-09). Raw speed change grew with the frame and logged false crashes on slow servers.
    const FVector Expected = LastVelocity + (LastAppliedForce / Definition->Mass + FVector(0.0, 0.0, GetWorld()->GetGravityZ())) * LastPhysicsStep;
    const FVector Unexplained = Velocity - Expected;
    if (bHasLastVelocity && ImpactQuiet <= 0.0 && Motion.WheelsInWater == 0
        && IsImpact(Unexplained.Size() / Cm))
    {
        Damage::FBody DamageBody;
        DamageBody.MassKg = Definition->Mass;
        DamageBody.HalfLengthCm = Definition->BodyLength * 50.0;
        DamageBody.HalfWidthCm = Definition->BodyWidth * 50.0;
        DamageBody.bRearDoors = Definition->SeatCount > 2;
        Damage::FCrash Crash;
        Crash.DeltaVelocityLocalCmPerSecond = Transform.InverseTransformVectorNoScale(Unexplained);
        Crash.Who = GetOccupant(GetDriverSeatId()) ? Damage::EWho::Player : Damage::EWho::Npc;
        bPartsChanged = Damage::ApplyCrash(DamageState, DamageBody, Crash, Now, Random).bPartsChanged;
        ++Motion.ImpactCount;
        ImpactQuiet = ImpactQuietSeconds;
        // Where, on what route, and how near the nearest other car was: enough to tell a kerb from a car (ADR-107).
        double NearestCarCm = -1.0;
        FString NearestCar = TEXT("none");
        for (TActorIterator<AMarburgumVehicle> It(GetWorld()); It; ++It)
        {
            if (*It == this) { continue; }
            const double D = FVector::Dist(It->GetActorLocation(), GetActorLocation());
            if (NearestCarCm < 0.0 || D < NearestCarCm) { NearestCarCm = D; NearestCar = It->VehicleId.ToString(); }
        }
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=impact vehicle=%s count=%d speed_change=%.2f raw_change=%.2f at=%s route=%s speed=%.2f nearest_car=%s nearest_car_m=%.1f"), LogPrefix,
            *VehicleId.ToString(), Motion.ImpactCount, Unexplained.Size() / Cm, FVector::Distance(Velocity, LastVelocity) / Cm,
            *GetActorLocation().ToCompactString(), TrafficRoute && TrafficRoute->Tags.Num() > 0 ? *TrafficRoute->Tags[0].ToString() : *GetNameSafe(TrafficRoute), FVector::DotProduct(LastVelocity, Transform.GetUnitAxis(EAxis::X)) / Cm,
            *NearestCar, NearestCarCm / 100.0);
    }
    const bool bUpsideDown = Up.Z < -0.5 && Velocity.SizeSquared() < FMath::Square(Damage::FlippedMaxSpeedCmPerSecond);
    const Damage::FStep FireStep = Damage::Step(DamageState, DeltaSeconds, bUpsideDown, Random);
    if (bPartsChanged || FireStep.bExploded)
    {
        const uint16 NewMissing = MarburgumII::VehicleParts::MissingMask(DamageState.Parts);
        if (NewMissing != MissingVehicleParts)
        {
            MissingVehicleParts = NewMissing;
            OnRep_MissingVehicleParts();
            ForceNetUpdate();
        }
    }
    const uint8 Effects = (DamageState.bWrecked ? WreckEffectFlag : 0)
        | (DamageState.IsBurning() ? FireEffectFlag :
            !DamageState.bWrecked && DamageState.Health < MarburgumII::VehicleCondition::SmokeBelowHealth ? SmokeEffectFlag : 0);
    if (DamageEffects != Effects)
    {
        DamageEffects = Effects;
#if WITH_DEV_AUTOMATION_TESTS
        if (VehicleId == TestVehicle)
            UE_LOG(LogMarburgumNet, Display, TEXT("MB2FIRE event=authority flags=%u health=%.1f blast=%d"),
                static_cast<uint32>(Effects), DamageState.Health, FireStep.bExploded ? 1 : 0);
#endif
        OnRep_DamageEffects();
        ForceNetUpdate();
    }
    if (FireStep.bExploded)
    {
        Throttle = 0.0f;
        Brake = 1.0f;
        Steer = 0.0f;
        bInputLive = false;
        MulticastVehicleBlast();
    }
    LastVelocity = Velocity;
    bHasLastVelocity = true;

    const double ForwardSpeed = FVector::DotProduct(Velocity, Forward) / Cm;
    const double SteerAngle = StepSteerAngle(*Definition, Motion.SteerAngle, Steer, ForwardSpeed, DeltaSeconds);
    // Forces sized to stop a wheel "this step" use the time the scene integrates them over, which a long frame
    // exceeds (IntegratedSeconds, QA 2026-11-19 G7). The steering wheel turns with the frame.
    const UPhysicsSettings* PhysicsSettings = UPhysicsSettings::Get();
    const double PhysicsStep = IntegratedSeconds(DeltaSeconds, PhysicsSettings->bSubstepping
        ? PhysicsSettings->MaxSubsteps * PhysicsSettings->MaxSubstepDeltaTime : PhysicsSettings->MaxPhysicsDeltaTime);
#if WITH_DEV_AUTOMATION_TESTS
    static const FString InputTraceVehicle = []
    {
        FString Id;
        FParse::Value(FCommandLine::Get(), TEXT("MB2VehicleInputTrace="), Id);
        return Id;
    }();
    if (!InputTraceVehicle.IsEmpty() && VehicleId.ToString() == InputTraceVehicle && GetOccupant(GetDriverSeatId()))
    {
        UE_LOG(LogMarburgumNet, Display,
            TEXT("MB2VINPUT vehicle=%s world_s=%.4f frame_s=%.5f physics_s=%.5f input_age_s=%.4f live=%d throttle=%.3f brake=%.3f steer=%.3f handbrake=%d speed_mps=%.3f"),
            *InputTraceVehicle, GetWorld()->GetTimeSeconds(), DeltaSeconds, PhysicsStep,
            GetWorld()->GetTimeSeconds() - InputAt, bInputLive ? 1 : 0,
            Throttle, Brake, Steer, bHandbrake ? 1 : 0, ForwardSpeed);
    }
#endif
    const double AppliedBrake = HeldBrake(Throttle, Brake, ForwardSpeed);
    // Stopped on the brake, the wheels hold the car on a slope rather than letting it creep (HoldForce).
    const bool bHeld = IsHeld(Throttle, AppliedBrake, ForwardSpeed);
    const FVector Pull(0.0, 0.0, -Gravity);
    const double Share = Definition->Mass / WheelCount;
    const double Reach = (Definition->SuspensionRestLength + Definition->WheelRadius) * Cm;

    // The server's weather (ADR-061): a wet road keeps only part of its grip (SurfaceGrip, SurfaceTraction).
    const FMarburgumWeather* Weather = AMarburgumGameState::WeatherOf(GetWorld());
    const double Wetness = Weather ? Weather->Wetness : 0.0;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumVehicleWheel), false);
    Params.bReturnPhysicalMaterial = true;
    IgnoreRiders(*this, Params);

    FVector Applied = FVector::ZeroVector;
    int32 OnGround = 0;
    int32 InWater = 0;
    float WaterLine = -TNumericLimits<float>::Max();
    for (int32 Wheel = 0; Wheel < WheelCount; ++Wheel)
    {
        const FVector Attach = Transform.TransformPosition(WheelAttachCm(*Definition, Wheel));
        const FVector End = Attach - Up * Reach;
        FHitResult Hit;
        const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Attach, End, ECC_Visibility, Params);
        float Surface = 0.f;
        // The ray met the river: there is no road here to spring off or drive along.
        if (IsInWater(bHit ? Hit.ImpactPoint : End, Surface))
        {
            ++InWater;
            WaterLine = FMath::Max(WaterLine, Surface);
            continue;
        }
        if (!bHit)
        {
            continue;
        }
        ++OnGround;
        const FVector Contact = Hit.ImpactPoint;
        const double Compression = FMath::Max(0.0, Reach - FVector::Distance(Attach, Contact)) / Cm;
        const FVector WheelVelocity = Velocity + FVector::CrossProduct(Spin, Contact - Centre);
        // The force is held for every substep of this frame, so it is bounded for the whole step (audit B-01/B-12).
        const double Load = StepSuspensionLoad(*Definition, Compression, FVector::DotProduct(WheelVelocity, Up) / Cm, PhysicsStep);
        if (Load > 0.0)
        {
            Body->AddForceAtLocation(Up * Load * NewtonsToUnreal, Contact);
            Applied += Up * Load * NewtonsToUnreal;
        }

        // Tyre forces are pulled up toward the centre of mass, so the body rolls and pitches less.
        const double CentreHeight = FVector::DotProduct(Up, Centre - Contact);
        const FVector GripPoint = Contact + Up * CentreHeight * (1.0 - RollLever);
        const FVector DrivePoint = Contact + Up * CentreHeight * (1.0 - PitchLever);
        FVector WheelForward = Forward;
        FVector WheelRight = Right;
        if (IsFrontWheel(Wheel) && SteerAngle != 0.0)
        {
            const double Degrees = FMath::RadiansToDegrees(SteerAngle);
            WheelForward = Forward.RotateAngleAxis(Degrees, Up).GetSafeNormal();
            WheelRight = Right.RotateAngleAxis(Degrees, Up).GetSafeNormal();
        }
        const FString Kind = MarburgumII::Ground::SurfaceOf(Hit);
        const double Sideways = FVector::DotProduct(WheelVelocity, WheelRight) / Cm;
        const double Rolling = FVector::DotProduct(WheelVelocity, WheelForward) / Cm;
        const double Grip = SurfaceGrip(Kind, Wetness);
        const double Traction = SurfaceTraction(Kind, Wetness);
        const double Lateral = bHeld
            ? HoldForce(Sideways, FVector::DotProduct(Pull, WheelRight), Share, PhysicsStep, LateralFrictionLimit * Grip * Load)
            : LateralForce(*Definition, Wheel, Sideways, Load, bHandbrake, Grip);
        if (Lateral != 0.0)
        {
            Body->AddForceAtLocation(WheelRight * Lateral * NewtonsToUnreal, GripPoint);
            Applied += WheelRight * Lateral * NewtonsToUnreal;
        }
        const double Longitudinal = bHeld
            ? HoldForce(Rolling, FVector::DotProduct(Pull, WheelForward), Share, PhysicsStep,
                BrakeLimit(*Definition, Wheel, AppliedBrake, bHandbrake, Traction))
            : LongitudinalForce(*Definition, Wheel, ForwardSpeed, Rolling, Throttle, AppliedBrake, bHandbrake, Traction, PhysicsStep);
        if (Longitudinal != 0.0)
        {
            Body->AddForceAtLocation(WheelForward * Longitudinal * NewtonsToUnreal, DrivePoint);
            Applied += WheelForward * Longitudinal * NewtonsToUnreal;
        }
    }

    if (InWater > 0)
    {
        // The body displaces the river: deep enough and it is pushed back up; fast and the water takes the
        // speed. Depth is measured from the original's origin, CollisionLift below this actor's.
        const double OriginZ = Transform.GetLocation().Z - Up.Z * CollisionLift * Cm;
        const double Depth = (WaterLine + WaterBuoyancyOffset * Cm - OriginZ) / Cm;
        const double Lift = Buoyancy(*Definition, Depth);
        if (Lift > 0.0)
        {
            Body->AddForce(FVector(0.0, 0.0, Lift * NewtonsToUnreal));
            Applied += FVector(0.0, 0.0, Lift * NewtonsToUnreal);
        }
        // m/s * kg * 1/s is newtons; cm/s in gives Unreal's unit directly.
        Body->AddForce(-Velocity * Definition->Mass * WaterDrag);
        Applied += -Velocity * Definition->Mass * WaterDrag;
    }
    else
    {
        const double Drag = Resistance(*Definition, Velocity.Size() / Cm, OnGround);
        if (Drag > 0.0)
        {
            Body->AddForce(-Velocity.GetSafeNormal() * Drag * NewtonsToUnreal);
            Applied += -Velocity.GetSafeNormal() * Drag * NewtonsToUnreal;
        }
    }

    LastAppliedForce = Applied;
    LastPhysicsStep = PhysicsStep;

    Motion.Location = Transform.GetLocation();
    Motion.Rotation = Transform.GetRotation();
    Motion.ForwardSpeed = static_cast<float>(ForwardSpeed);
    Motion.SteerAngle = static_cast<float>(SteerAngle);
    Motion.WheelsOnGround = static_cast<uint8>(OnGround);
    Motion.WheelsInWater = static_cast<uint8>(InWater);
    UpdateSignalsAuthority(GetOccupant(GetDriverSeatId()) != nullptr || bTrafficControlling,
        ForwardSpeed, DamageState.Parts.BrokenLights);
}

bool AMarburgumVehicle::IsVehicleWrecked() const
{
    return (DamageEffects & WreckEffectFlag) != 0;
}

bool AMarburgumVehicle::IsInWater(const FVector& Point, float& OutSurfaceZ) const
{
    for (const TWeakObjectPtr<APhysicsVolume>& Weak : WaterVolumes)
    {
        const APhysicsVolume* Volume = Weak.Get();
        if (Volume && Volume->EncompassesPoint(Point))
        {
            FVector Origin;
            FVector Extent;
            Volume->GetActorBounds(false, Origin, Extent);
            OutSurfaceZ = static_cast<float>(Origin.Z + Extent.Z);
            return true;
        }
    }
    return false;
}

bool AMarburgumVehicle::SetDriverInputAuthority(const APlayerState* Who, float InThrottle, float InBrake, float InSteer, bool bInHandbrake)
{
    if (!HasAuthority() || (DamageEffects & WreckEffectFlag) || !IsDriver(Who) || !FMath::IsFinite(InThrottle) || !FMath::IsFinite(InBrake) || !FMath::IsFinite(InSteer))
    {
        return false;
    }
    // Clamped, so a client cannot ask for more than full lock or full throttle.
    Throttle = FMath::Clamp(InThrottle, -1.f, 1.f);
    Brake = FMath::Clamp(InBrake, 0.f, 1.f);
    Steer = FMath::Clamp(InSteer, -1.f, 1.f);
    bHandbrake = bInHandbrake;
    InputAt = GetWorld()->GetTimeSeconds();
    bInputLive = true;
    return true;
}

void AMarburgumVehicle::StepTrafficAuthority()
{
    using namespace MarburgumII::TrafficDriving;
    if (!TrafficRoute && !bTrafficControlling) { return; }
    if (GetOccupant(GetDriverSeatId()))
    {
        // Seat entry already clears the preceding inputs. Never overwrite human input here.
        bTrafficControlling = false;
        NextTrafficUpdateAt = 0.0;
        TrafficOffRouteSince = -1.0;
        TrafficChosenFrom.Reset();
        TrafficChosenExit.Reset();
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    const auto SetIntent = [&](FPedals Input, double Steering = 0.0)
    {
        Throttle = Input.Throttle;
        Brake = Input.Brake;
        Steer = static_cast<float>(FMath::Clamp(Steering, -1.0, 1.0));
        bHandbrake = false;
        InputAt = Now;
        bInputLive = true;
    };
    const USplineComponent* Lane = IsValid(TrafficRoute) ? TrafficRoute->Lane.Get() : nullptr;
    if (!IsValid(Lane) || (DamageEffects & WreckEffectFlag))
    {
        if (bTrafficControlling) { SetIntent({}); }
        bTrafficControlling = false;
        NextTrafficUpdateAt = 0.0;
        TrafficChosenFrom.Reset();
        TrafficChosenExit.Reset();
        return;
    }
    if (Now < NextTrafficUpdateAt) { return; }
    NextTrafficUpdateAt = Now + 0.1;
    bTrafficControlling = true;
    // An empty car that cannot follow its lane (pushed off it, abandoned by a player, misaligned at a seam) holds,
    // then gives the route up and parks with its lamps off rather than blocking the lane forever (ADR-100, C-10).
    const auto HoldOffRoute = [&](const TCHAR* Reason)
    {
        if (TrafficOffRouteSince < 0.0) { TrafficOffRouteSince = Now; }
        SetIntent({});
        if (Now - TrafficOffRouteSince < OffRouteReleaseSeconds) { return; }
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=traffic_released vehicle=%s route=%s reason=%s held_s=%.1f"), LogPrefix,
            *VehicleId.ToString(), *GetNameSafe(TrafficRoute), Reason, Now - TrafficOffRouteSince);
        TrafficRoute = nullptr;
        bTrafficControlling = false;
        NextTrafficUpdateAt = 0.0;
        TrafficOffRouteSince = -1.0;
        TrafficChosenFrom.Reset();
        TrafficChosenExit.Reset();
        TrafficSignalLatches.Reset();
    };

    const FVehicleDefinition* Definition = GetDefinition();
    double Length = Lane->GetSplineLength();
    if (!Definition || Length < 4.0 * Cm || Lane->GetNumberOfSplinePoints() < 2) { SetIntent({}); return; }
    const auto& Profile = Profiles[FMath::Clamp(static_cast<int32>(TrafficProfile), 0, static_cast<int32>(UE_ARRAY_COUNT(Profiles)) - 1)];
    const FVector Origin = Body->GetComponentLocation();
    constexpr auto Space = ESplineCoordinateSpace::World;
    const FVector Forward = Body->GetForwardVector().GetSafeNormal2D();
    const auto ChosenExit = [this]() -> AMarburgumTrafficRoute*
    {
        if (TrafficChosenFrom.Get() != TrafficRoute)
        {
            TrafficChosenFrom = TrafficRoute;
            const uint32 Seed = HashCombine(FCrc::StrCrc32(*VehicleId.ToString()), TrafficLaneTransitions);
            FRandomStream Random(static_cast<int32>(Seed));
            TrafficChosenExit = TrafficRoute->ChooseExit(Random);
        }
        auto* Exit = TrafficChosenExit.Get();
        return TrafficRoute->CanJoin(Exit) ? Exit : nullptr;
    };
    double Along = Lane->GetDistanceAlongSplineAtLocation(Origin, Space);
    AMarburgumTrafficRoute* Exit = ChosenExit();
    if (Exit && Length - Along <= 5.0)
    {
        const FVector Seam = Lane->GetLocationAtDistanceAlongSpline(Length, Space);
        const FVector Across = (Exit->Lane->GetLocationAtDistanceAlongSpline(100, Space) -
            Exit->Lane->GetLocationAtDistanceAlongSpline(0, Space)).GetSafeNormal2D();
        const FVector Delta = Origin - Seam;
        if (FVector::DistSquared2D(Origin, Seam) <= FMath::Square(350.0) &&
            FMath::Abs(FVector::CrossProduct(Across, Delta).Z) <= 125.0 && FVector::DotProduct(Forward, Across) >= 0.75)
        {
            TrafficRoute = Exit;
            ++TrafficLaneTransitions;
            Lane = TrafficRoute->Lane;
            Length = Lane->GetSplineLength();
            Along = Lane->GetDistanceAlongSplineAtLocation(Origin, Space);
            Exit = ChosenExit();
        }
        else
        {
            HoldOffRoute(TEXT("seam"));
            return;
        }
    }
    const USplineComponent* ExitLane = Exit ? Exit->Lane.Get() : nullptr;
    const double ExitLength = ExitLane ? ExitLane->GetSplineLength() : 0.0;
    const auto RouteDistance = [Length, Lane](double Distance)
    {
        if (!Lane->IsClosedLoop()) { return static_cast<float>(FMath::Clamp(Distance, 0.0, Length)); }
        const double Wrapped = FMath::Fmod(Distance, Length);
        return static_cast<float>(Wrapped < 0.0 ? Wrapped + Length : Wrapped);
    };
    const auto Point = [Lane, ExitLane, ExitLength, Length, &RouteDistance](double Distance)
    {
        if (ExitLane && Distance > Length)
        {
            return ExitLane->GetLocationAtDistanceAlongSpline(FMath::Min(Distance - Length, ExitLength), Space);
        }
        return Lane->GetLocationAtDistanceAlongSpline(RouteDistance(Distance), ESplineCoordinateSpace::World);
    };
    const auto Direction = [Lane, ExitLane, ExitLength, Length, &RouteDistance, &Point](double Distance)
    {
        if (ExitLane && Distance > Length)
        {
            const double D = FMath::Min(Distance, Length + ExitLength);
            return (Point(D + 50.0) - Point(D - 50.0)).GetSafeNormal2D();
        }
        const FVector Tangent = Lane->GetDirectionAtDistanceAlongSpline(RouteDistance(Distance), ESplineCoordinateSpace::World).GetSafeNormal2D();
        // A clamped endpoint can have no tangent: take a short one-sided chord there.
        constexpr double ChordHalfLength = 50.0;
        return Tangent.IsNearlyZero() ? (Point(Distance + ChordHalfLength) - Point(Distance - ChordHalfLength)).GetSafeNormal2D() : Tangent;
    };
#if WITH_DEV_AUTOMATION_TESTS
    const bool bFixtureSample = FixtureStartAt >= 0 && !bFixtureFinished && Now - LastFixturePlanLogAt >= 2.0;
    if (bFixtureSample) { LastFixturePlanLogAt = Now; }
#endif
    if (FVector::Dist2D(Origin, Point(Along)) > 3.5 * Cm || FVector::DotProduct(Forward, Direction(Along)) < 0.1)
    {
        // Do not reverse, U-turn, or accelerate onto an adjacent lane.
#if WITH_DEV_AUTOMATION_TESTS
        if (bFixtureSample)
        {
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=plan_hold offset_cm=%.1f alignment=%.2f"),
                FVector::Dist2D(Origin, Point(Along)), FVector::DotProduct(Forward, Direction(Along)));
        }
#endif
        HoldOffRoute(TEXT("off_lane"));
        return;
    }
    TrafficOffRouteSince = -1.0;
    const double Speed = FVector::DotProduct(Body->GetPhysicsLinearVelocity(), Forward) / Cm;
    const FMarburgumWeather* Weather = AMarburgumGameState::WeatherOf(GetWorld());
    const bool bKnown = Weather && Weather->bKnown;
    const FWeatherScale Conditions = WeatherScale(bKnown ? Weather->Wetness : 0.0,
        bKnown ? Weather->SnowDepthM : 0.0, bKnown ? Weather->Fog : 0.0);
    const double Reaction = Profile.ReactionSeconds;
    const double Decel = FMath::Min(Profile.ComfortableBrake, Definition->BrakeForce / FMath::Max(1.0, Definition->Mass) * 0.65)
        * Conditions.Brake;
    if (!FMath::IsFinite(Speed) || Speed < -1.0 || Decel < 0.1) { SetIntent({}); return; }
    const double Ahead = FMath::Clamp(FMath::Square(Speed) / (2.0 * Decel) + FMath::Abs(Speed) * Reaction + 8.0, 12.0, 65.0);
    double TargetSpeed = FMath::Clamp(TrafficRoute->SpeedLimit, 1.0, Profile.CruiseSpeed) * Conditions.Speed;
    const double ToSeam = (Length - Along) / Cm;
    const double Remaining = ToSeam + ExitLength / Cm;
    if (Exit)
    {
        const double ExitLimit = FMath::Clamp(Exit->SpeedLimit, 1.0, Profile.CruiseSpeed) * Conditions.Speed;
        TargetSpeed = FMath::Min(TargetSpeed, ApproachSpeed(ExitLimit, ToSeam, Decel, Reaction));
    }
    if (!Lane->IsClosedLoop() && !(ExitLane && ExitLane->IsClosedLoop()))
    {
        TargetSpeed = FMath::Min(TargetSpeed, ApproachSpeed(0.0, Remaining - Definition->BodyLength * 0.5 - 1.0, Decel, Reaction));
    }
    constexpr double SampleStep = 4.0;
    const double RouteAhead = Lane->IsClosedLoop() ? Ahead : FMath::Min(Ahead, Remaining);
    for (double Offset = 0.0; Offset < RouteAhead; Offset += SampleStep)
    {
        const FVector In = Direction(Along + Offset * Cm);
        const FVector Out = Direction(Along + FMath::Min(RouteAhead, Offset + SampleStep * 2.0) * Cm);
        if (In.IsNearlyZero() || Out.IsNearlyZero()) { continue; }
        const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(In, Out), -1.0, 1.0)));
        TargetSpeed = FMath::Min(TargetSpeed, ApproachSpeed(CornerSpeed(Profile, Angle) * Conditions.Speed, Offset, Decel, Reaction));
    }

    // Scan the lane in short segments rather than casting a straight chord across corners.
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MB2TrafficObstruction), false);
    IgnoreRiders(*this, Query);
    const FCollisionObjectQueryParams Objects(ECC_TO_BITFIELD(ECC_WorldStatic) | ECC_TO_BITFIELD(ECC_WorldDynamic)
        | ECC_TO_BITFIELD(ECC_Pawn) | ECC_TO_BITFIELD(ECC_PhysicsBody) | ECC_TO_BITFIELD(ECC_Vehicle));
    // The body's footprint with room for the swing of its corners in a bend, from just above the road (debris,
    // someone lying down) to above a tailgate or a truck bed (ADR-099, audit A-13). The route spline is authored
    // at road surface and each 4 m segment is swept with the box turned along it.
    constexpr double SweepMarginCm = 30.0;
    // 25 cm clears a kerb (12-15 cm) beside a tight corner, which at 15 cm stopped cars for good in the first live
    // traffic soak (ADR-107); a 30 cm box in the lane is still seen.
    constexpr double SweepBottomCm = 25.0;
    constexpr double SweepTopCm = 150.0;
    const FCollisionShape Probe = FCollisionShape::MakeBox(
        FVector(20.0, Definition->BodyWidth * 50.0 + SweepMarginCm, (SweepTopCm - SweepBottomCm) * 0.5));
    const FVector Raise(0, 0, (SweepTopCm + SweepBottomCm) * 0.5);
    const double Front = Definition->BodyLength * 0.5;
    bool bEmergencyStop = false;
    // Decisions for routes no longer ahead of the car are spent.
    TrafficSignalLatches.RemoveAll([this, Exit](const FTrafficSignalLatch& Latch)
    {
        const AMarburgumTrafficRoute* Route = Latch.Route.Get();
        return !Route || (Route != TrafficRoute.Get() && Route != Exit);
    });
    const auto ApplySignal = [&](const AMarburgumTrafficRoute* Route, double BeforeStart, double RouteLength, bool bWrap)
    {
        const double StopLine = Route->StopLineDistance;
        if (!IsValid(Route->Signal) || StopLine <= 0.0 || StopLine >= RouteLength) { return; }
        double ToLine = (BeforeStart + StopLine) / Cm;
        if (bWrap && ToLine < 0.0) { ToLine += RouteLength / Cm; }
        const double FrontGap = ToLine - Front;
        constexpr double LineBuffer = 0.75;
        const auto Aspect = Route->Signal->AspectAt(Route->SignalAxis, Now);
        FTrafficSignalLatch* Latch = TrafficSignalLatches.FindByPredicate(
            [Route](const FTrafficSignalLatch& Entry) { return Entry.Route.Get() == Route; });
        // On a closed loop the line comes round again: a gap that grew since the decision is the next lap.
        if (Latch && FrontGap > Latch->Gap + 1.0)
        {
            TrafficSignalLatches.RemoveAll([Route](const FTrafficSignalLatch& Entry) { return Entry.Route.Get() == Route; });
            Latch = nullptr;
        }
        const auto Held = Latch ? static_cast<EMarburgumSignalCommit>(Latch->Commit) : EMarburgumSignalCommit::None;
        // Latch the decision taken at amber (audit A-01): a car that goes is never stopped by the red that
        // follows, and a car that stops does not roll on because its bumper slid over the line.
        const AMarburgumTrafficSignal::FDecision Decision = AMarburgumTrafficSignal::Decide(Aspect, Held, FrontGap, Speed, Decel, Reaction);
        if (Decision.Commit == EMarburgumSignalCommit::None)
        {
            if (Latch) { TrafficSignalLatches.RemoveAll([Route](const FTrafficSignalLatch& Entry) { return Entry.Route.Get() == Route; }); }
        }
        else if (Latch) { Latch->Commit = static_cast<uint8>(Decision.Commit); Latch->Gap = FMath::Min(Latch->Gap, FrontGap); }
        else { TrafficSignalLatches.Add({ Route, static_cast<uint8>(Decision.Commit), FrontGap }); }
#if WITH_DEV_AUTOMATION_TESTS
        if (Decision.Commit != Held)
        {
            UE_LOG(LogTemp, Verbose, TEXT("MB2TRAFFIC role=server event=signal_commit vehicle=%s commit=%d gap_m=%.2f speed=%.2f"),
                *GetName(), static_cast<int32>(Decision.Commit), FrontGap, Speed);
        }
#endif
        if (Decision.bStop)
        {
            TargetSpeed = FMath::Min(TargetSpeed, ApproachSpeed(0.0, FrontGap - LineBuffer, Decel, Reaction));
            bEmergencyStop |= FrontGap <= LineBuffer || FMath::Square(FMath::Max(0.0, Speed)) >
                2.0 * Decel * FMath::Max(0.0, FrontGap - LineBuffer);
        }
    };
    ApplySignal(TrafficRoute, -Along, Length, Lane->IsClosedLoop());
    if (Exit) { ApplySignal(Exit, Length - Along, ExitLength, false); }
    // Right of way at a junction (ADR-106, audit A-02). Before the connector it is about to take, the car looks at the
    // connectors that one gives way to: a car in one of them, or due at it within YieldGapSeconds, and it stops at its
    // line. So does a car whose exit lane is blocked at its start, so that it does not wait inside the junction. Once it
    // is close to the line with the way clear, or cannot stop comfortably, it goes and does not look again. Two cars
    // that both wait settle it by VehicleId after YieldTieSeconds.
    if (Exit && TrafficGoThrough.Get() != Exit)
    {
        constexpr double YieldGapSeconds = 4.5;
        constexpr double YieldNearCm = 250.0;
        constexpr double YieldTieSeconds = 3.0;
        // Waiting this long for cars that never move: they are not traffic (a parked or abandoned car).
        constexpr double YieldGiveUpSeconds = 10.0;
        constexpr double YieldParkedNearCm = 150.0;
        constexpr double CommitGapM = 4.0;
        const double FrontGap = ToSeam - Front;
        const double Stopping = FMath::Max(0.0, Speed) * Reaction + FMath::Square(FMath::Max(0.0, Speed)) / (2.0 * Decel);
        if (FrontGap <= Ahead)
        {
            bool bHazard = false;
            bool bAllWaiting = true;
            bool bFirstByName = true;
            const auto Consider = [&](const AMarburgumVehicle& Other)
            {
                bHazard = true;
                const bool bWaiting = FMath::Abs(Other.GetForwardSpeed()) < 0.3f;
                bAllWaiting &= bWaiting;
                bFirstByName &= VehicleId.LexicalLess(Other.VehicleId);
            };
            for (TActorIterator<AMarburgumVehicle> It(GetWorld()); It; ++It)
            {
                const AMarburgumVehicle* Other = *It;
                if (Other == this || !IsValid(Other)) { continue; }
                const FVector At = Other->GetActorLocation();
                bool bCounts = false;
                for (const AMarburgumTrafficRoute* Yield : Exit->YieldTo)
                {
                    if (!IsValid(Yield)) { continue; }
                    const USplineComponent* Through = Yield->Lane;
                    const FVector OnIt = Through->FindLocationClosestToWorldLocation(At, Space);
                    const double AlongIt = Through->GetDistanceAlongSplineAtLocation(At, Space);
                    if (FVector::Dist2D(At, OnIt) < YieldNearCm && AlongIt < Through->GetSplineLength() - 100.0) { bCounts = true; break; }
                    const AMarburgumTrafficRoute* Feeder = Yield->Feeder;
                    if (!IsValid(Feeder)) { continue; }
                    const USplineComponent* In = Feeder->Lane;
                    // A car standing at the kerb beside the approach is parked, not queuing in it.
                    const double Near = FMath::Abs(Other->GetForwardSpeed()) < 0.3f ? YieldParkedNearCm : YieldNearCm;
                    if (FVector::Dist2D(At, In->FindLocationClosestToWorldLocation(At, Space)) >= Near) { continue; }
                    const double ToEnd = (In->GetSplineLength() - In->GetDistanceAlongSplineAtLocation(At, Space)) / Cm;
                    const FVector Way = In->GetDirectionAtDistanceAlongSpline(In->GetDistanceAlongSplineAtLocation(At, Space), Space).GetSafeNormal2D();
                    if (FVector::DotProduct(Other->GetActorForwardVector().GetSafeNormal2D(), Way) < 0.7) { continue; }
                    const double OtherSpeed = FMath::Max(0.0, static_cast<double>(Other->GetForwardSpeed()));
                    if (ToEnd < 3.0 + Other->GetDefinition()->BodyLength * 0.5 || (OtherSpeed > 0.5 && ToEnd / OtherSpeed < YieldGapSeconds))
                    {
                        bCounts = true;
                        break;
                    }
                }
                // Do not block the box: the exit lane's first car length must be clear of stopped cars.
                const AMarburgumTrafficRoute* Next = Exit->Exits.Num() > 0 ? Exit->Exits[0].Get() : nullptr;
                if (!bCounts && IsValid(Next) && FMath::Abs(Other->GetForwardSpeed()) < 1.0f)
                {
                    const USplineComponent* Out = Next->Lane;
                    if (FVector::Dist2D(At, Out->FindLocationClosestToWorldLocation(At, Space)) < YieldNearCm
                        && Out->GetDistanceAlongSplineAtLocation(At, Space) < (Definition->BodyLength + 3.0) * Cm)
                    {
                        // A blocked exit is waited out, never settled by name.
                        bHazard = true;
                        bAllWaiting = false;
                        continue;
                    }
                }
                if (bCounts) { Consider(*Other); }
            }
            const double Waited = TrafficYieldSince >= 0.0 ? Now - TrafficYieldSince : 0.0;
            const bool bTie = bHazard && bAllWaiting && ((bFirstByName && Waited >= YieldTieSeconds) || Waited >= YieldGiveUpSeconds);
            if (!bHazard || bTie || FrontGap < Stopping - 1.0)
            {
                TrafficYieldSince = -1.0;
                if (FrontGap <= CommitGapM || bTie || FrontGap < Stopping - 1.0) { TrafficGoThrough = Exit; }
            }
            else
            {
                if (TrafficYieldSince < 0.0 && FMath::Abs(Speed) < 0.3) { TrafficYieldSince = Now; }
                constexpr double LineBuffer = 1.0;
                TargetSpeed = FMath::Min(TargetSpeed, ApproachSpeed(0.0, FrontGap - LineBuffer, Decel, Reaction));
                bEmergencyStop |= FrontGap <= LineBuffer * 0.5;
            }
        }
    }    for (double Offset = FMath::Min(Front, RouteAhead); Offset < RouteAhead; Offset += SampleStep)
    {
        const FVector RouteStart = Point(Along + Offset * Cm);
        const FVector Start = (Offset <= Front ? FVector(Origin.X, Origin.Y, RouteStart.Z) + Forward * Front * Cm : RouteStart) + Raise;
        const FVector End = Point(Along + FMath::Min(RouteAhead, Offset + SampleStep) * Cm) + Raise;
        FHitResult Hit;
        const FQuat Facing = (End - Start).GetSafeNormal2D().Rotation().Quaternion();
        if (GetWorld()->SweepSingleByObjectType(Hit, Start, End, Facing, Objects, Probe, Query))
        {
            const double Gap = FMath::Max(0.0, Offset - Front + Hit.Distance / Cm);
#if WITH_DEV_AUTOMATION_TESTS
            if (bFixtureSample)
            {
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=plan_obstacle actor=%s component=%s gap_m=%.2f at=%s"),
                    *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Gap, *Hit.ImpactPoint.ToString());
            }
#endif
            // A moving leader is followed, not treated as a parked car (ADR-100, audit A-14): its speed along this
            // lane buys the room it needs to stop hard. Anything still, or coming the other way, counts as stopped.
            double LeaderSpeed = 0.0;
            if (const UPrimitiveComponent* Other = Hit.GetComponent())
            {
                const FVector Velocity = Other->IsSimulatingPhysics() ? Other->GetPhysicsLinearVelocity()
                    : (Hit.GetActor() ? Hit.GetActor()->GetVelocity() : FVector::ZeroVector);
                LeaderSpeed = FMath::Max(0.0, FVector::DotProduct(Velocity, Direction(Along + (Offset + SampleStep) * Cm)) / Cm);
            }
            const double Room = FollowRoom(LeaderSpeed, Gap, Profile.StopClearance);
            TargetSpeed = FMath::Min(TargetSpeed, FollowSpeed(LeaderSpeed, Gap, Profile.StopClearance, Decel, Reaction));
            bEmergencyStop |= Gap <= Profile.StopClearance || FMath::Square(Speed) > 2.0 * Decel * FMath::Max(0.0, Room);
            break;
        }
    }
    const FVector Aim = Point(Along + FMath::Clamp(4.0 + FMath::Abs(Speed) * 0.4, 4.0, 10.0) * Cm);
    const FVector LocalAim = Body->GetComponentTransform().InverseTransformPositionNoScale(Aim);
    const double HeadingDegrees = FMath::RadiansToDegrees(FMath::Atan2(LocalAim.Y, LocalAim.X));
    const FPedals Input = Pedals(Speed, TargetSpeed, bEmergencyStop);
#if WITH_DEV_AUTOMATION_TESTS
    if (bFixtureSample)
    {
        UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=plan_intent distance_cm=%.1f speed=%.2f target=%.2f throttle=%.2f brake=%.2f"),
            Along, Speed, TargetSpeed, Input.Throttle, Input.Brake);
    }
#endif
    SetIntent(Input, HeadingDegrees / FMath::Max(1.0, Definition->SteeringAngle));
}

// ---- Seats ----

APlayerState* AMarburgumVehicle::GetOccupant(FName SeatId) const
{
    for (const FMarburgumVehicleOccupant& Entry : Occupants)
    {
        if (Entry.SeatId == SeatId)
        {
            return Entry.Occupant;
        }
    }
    return nullptr;
}

FName AMarburgumVehicle::FindSeatOf(const APlayerState* Who) const
{
    for (const FMarburgumVehicleOccupant& Entry : Occupants)
    {
        if (Who && Entry.Occupant == Who)
        {
            return Entry.SeatId;
        }
    }
    return NAME_None;
}

FName AMarburgumVehicle::GetDriverSeatId() const
{
    const FVehicleDefinition* Definition = GetDefinition();
    const FSeatDefinition* Seat = Definition ? DriverSeat(*Definition) : nullptr;
    return Seat ? FName(Seat->Id) : NAME_None;
}

bool AMarburgumVehicle::IsDriver(const APlayerState* Who) const
{
    return Who && GetDriverSeatId() != NAME_None && GetOccupant(GetDriverSeatId()) == Who;
}

FVector AMarburgumVehicle::GetSeatLocation(FName SeatId) const
{
    const FVehicleDefinition* Definition = GetDefinition();
    const FSeatDefinition* Seat = Definition ? FindSeat(*Definition, SeatId.ToString()) : nullptr;
    return Seat ? GetActorTransform().TransformPosition(SeatPointCm(*Seat)) : GetActorLocation();
}

FVector AMarburgumVehicle::GetDoorLocation(FName SeatId) const
{
    const FVehicleDefinition* Definition = GetDefinition();
    const FSeatDefinition* Seat = Definition ? FindSeat(*Definition, SeatId.ToString()) : nullptr;
    return Seat ? GetActorTransform().TransformPosition(DoorPointCm(*Seat)) : GetActorLocation();
}

FName AMarburgumVehicle::FindReachableSeat(const FVector& Location) const
{
    const FVehicleDefinition* Definition = GetDefinition();
    if (!Definition)
    {
        return NAME_None;
    }
    if (DamageEffects & WreckEffectFlag) return NAME_None;
    if (IsTooFastToBoard()) return NAME_None;
    const double Range = Definition->EnterRange * Cm;
    FName Best = NAME_None;
    double BestDistance = TNumericLimits<double>::Max();
    for (int32 Index = 0; Index < Definition->SeatCount; ++Index)
    {
        const FName Seat(Definition->Seats[Index].Id);
        if (GetOccupant(Seat) || IsSeatHeldByTraffic(Seat))
        {
            continue;
        }
        const FVector Door = GetDoorLocation(Seat);
        const double Distance = FVector::Dist2D(Door, Location);
        if (Distance > Range || FMath::Abs(Door.Z - Location.Z) > EnterHeightToleranceCm)
        {
            continue;
        }
        // The original walked up to the driver's door; the wheel comes first whenever it is in reach.
        const bool bDriver = FCString::Strcmp(Definition->Seats[Index].Role, TEXT("driver")) == 0;
        const double Score = bDriver ? -1.0 : Distance;
        if (Score < BestDistance)
        {
            BestDistance = Score;
            Best = Seat;
        }
    }
    return Best;
}

bool AMarburgumVehicle::TryEnterAuthority(AMarburgumCharacter& Who, FName SeatId, FName& OutReason)
{
    const FVehicleDefinition* Definition = GetDefinition();
    APlayerState* State = Who.GetPlayerState();
    OutReason = NAME_None;
    if (!HasAuthority() || !Definition || !State)
    {
        OutReason = TEXT("no_vehicle");
    }
    else if (DamageEffects & WreckEffectFlag)
    {
        OutReason = TEXT("wrecked");
    }
    else if (!Who.CanEnterVehicle())
    {
        OutReason = TEXT("incapacitated");
    }
    else if (Who.GetSeatedVehicle())
    {
        OutReason = TEXT("already_seated");
    }
    else
    {
        if (SeatId.IsNone())
        {
            SeatId = GetDriverSeatId();
        }
        const FSeatDefinition* Seat = FindSeat(*Definition, SeatId.ToString());
        const FVector Door = Seat ? GetDoorLocation(SeatId) : FVector::ZeroVector;
        if (!Seat)
        {
            OutReason = TEXT("no_seat");
        }
        else if (GetOccupant(SeatId) || IsSeatHeldByTraffic(SeatId))
        {
            // A traffic car's wheel is the AI driver's until a designed carjack exists (audit C-02).
            OutReason = TEXT("seat_taken");
        }
        else if (FVector::Dist2D(Door, Who.GetActorLocation()) > Definition->EnterRange * Cm
            || FMath::Abs(Door.Z - Who.GetActorLocation().Z) > EnterHeightToleranceCm)
        {
            OutReason = TEXT("too_far");
        }
        else if (IsTooFastToBoard())
        {
            OutReason = TEXT("moving");
        }
        else if (!HasClearPath(Who.GetActorLocation(), FVector(Door.X, Door.Y, Who.GetActorLocation().Z), &Who))
        {
            // Distance alone let players board through walls and closed doors (audit C-01).
            OutReason = TEXT("blocked");
        }
    }
    if (!OutReason.IsNone())
    {
        LogAuthority(TEXT("enter_refused"), State, SeatId, OutReason);
        return false;
    }

    FMarburgumVehicleOccupant& Entry = Occupants.AddDefaulted_GetRef();
    Entry.SeatId = SeatId;
    Entry.Occupant = State;
    Who.SeatAuthority(this, SeatId);
    if (SeatId == GetDriverSeatId())
    {
        Throttle = 0.f;
        Brake = 0.f;
        Steer = 0.f;
        bHandbrake = false;
    }
    OnRep_Occupants();
    LogAuthority(TEXT("entered"), State, SeatId, NAME_None);
    return true;
}

bool AMarburgumVehicle::TryExitAuthority(AMarburgumCharacter& Who, FName& OutReason)
{
    APlayerState* State = Who.GetPlayerState();
    const FName SeatId = FindSeatOf(State);
    OutReason = NAME_None;
    FVector Spot;
    if (!HasAuthority() || SeatId.IsNone() || Who.GetSeatedVehicle() != this)
    {
        OutReason = TEXT("not_seated");
    }
    else if (!FindExitSpot(SeatId, Who, Spot))
    {
        OutReason = TEXT("no_room");
    }
    if (!OutReason.IsNone())
    {
        LogAuthority(TEXT("exit_refused"), State, SeatId, OutReason);
        return false;
    }
    // Where the server took this player's view to be, from the car: the camera behind it while seated, not
    // where the player got in (ADR-056).
    if (const APlayerController* Viewer = Cast<APlayerController>(Who.GetController()))
    {
        FVector ViewAt;
        FRotator ViewRotation;
        Viewer->GetPlayerViewPoint(ViewAt, ViewRotation);
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=exit_view vehicle=%s player=%d view_m=%.1f"), LogPrefix,
            *VehicleId.ToString(), State->GetPlayerId(), FVector::Dist(ViewAt, GetActorLocation()) / Cm);
    }
    ReleaseAuthority(State);
    // Step out facing away from the car, the way the door opens.
    const FVector Away = (Spot - GetSeatLocation(SeatId)).GetSafeNormal2D();
    Who.UnseatAuthority(Spot, Away.IsNearlyZero() ? GetActorRotation().Yaw : Away.Rotation().Yaw);
    LogAuthority(TEXT("exited"), State, SeatId, NAME_None);
    return true;
}

void AMarburgumVehicle::ReleaseAuthority(const APlayerState* Who)
{
    const FName SeatId = FindSeatOf(Who);
    if (SeatId.IsNone())
    {
        return;
    }
    Occupants.RemoveAll([Who](const FMarburgumVehicleOccupant& Entry) { return Entry.Occupant == Who; });
    if (SeatId == GetDriverSeatId())
    {
        // Nobody at the wheel: the car holds its brake rather than rolling off.
        Throttle = 0.f;
        Brake = 1.f;
        Steer = 0.f;
        bHandbrake = false;
        bInputLive = false;
    }
    OnRep_Occupants();
}

void AMarburgumVehicle::PruneOccupantsAuthority()
{
    TArray<const APlayerState*> Gone;
    for (const FMarburgumVehicleOccupant& Entry : Occupants)
    {
        const AMarburgumCharacter* Rider = Entry.Occupant ? Cast<AMarburgumCharacter>(Entry.Occupant->GetPawn()) : nullptr;
        if (!Rider || Rider->GetSeatedVehicle() != this)
        {
            Gone.Add(Entry.Occupant);
        }
    }
    for (const APlayerState* State : Gone)
    {
        LogAuthority(TEXT("seat_released"), State, FindSeatOf(State), TEXT("left_world"));
        if (State)
        {
            ReleaseAuthority(State);
        }
        else
        {
            Occupants.RemoveAll([](const FMarburgumVehicleOccupant& Entry) { return Entry.Occupant == nullptr; });
            OnRep_Occupants();
        }
    }
}

bool AMarburgumVehicle::FindExitSpot(FName SeatId, const AMarburgumCharacter& Who, FVector& OutSpot) const
{
    const FVehicleDefinition* Definition = GetDefinition();
    const UCapsuleComponent* Capsule = Who.GetCapsuleComponent();
    if (!Definition || !Capsule)
    {
        return false;
    }
    // Out through this seat's door first, then the other doors, then off the nose and the tail.
    TArray<FVector> Tries;
    Tries.Add(GetDoorLocation(SeatId));
    for (int32 Index = 0; Index < Definition->SeatCount; ++Index)
    {
        if (SeatId != FName(Definition->Seats[Index].Id))
        {
            Tries.Add(GetDoorLocation(FName(Definition->Seats[Index].Id)));
        }
    }
    const double Clear = (Definition->BodyLength * 0.5 + DoorStepOut) * Cm;
    Tries.Add(GetActorLocation() + GetActorForwardVector() * Clear);
    Tries.Add(GetActorLocation() - GetActorForwardVector() * Clear);
    // Boxed in at every door: a ring around the car, nearest first, so nobody is trapped inside (audit C-04).
    const FVector Centre = GetActorLocation();
    const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
    for (const double RadiusM : ExitRingRadiiM)
    {
        const double Radius = (FMath::Max(Definition->BodyLength, Definition->BodyWidth) * 0.5 + RadiusM) * Cm;
        for (int32 Index = 0; Index < ExitRingSpots; ++Index)
        {
            const double Degrees = 360.0 * Index / ExitRingSpots + 22.5;
            Tries.Add(Centre + Forward.RotateAngleAxis(Degrees, FVector::UpVector) * Radius);
        }
    }
    const FVector From = GetSeatLocation(SeatId);

    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), HalfHeight);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumVehicleExit), false);
    IgnoreRiders(*this, Params);
    for (const FVector& Door : Tries)
    {
        FHitResult Ground;
        FVector Spot;
        float Surface = 0.f;
        if (GetWorld()->LineTraceSingleByChannel(Ground, Door + FVector(0.0, 0.0, ExitProbeUpCm), Door - FVector(0.0, 0.0, ExitProbeDownCm),
                ECC_Visibility, Params))
        {
            // Not onto the neighbouring car's roof, a pedestrian, or a wall face (audit C-14).
            const AActor* Under = Ground.GetActor();
            if (Ground.ImpactNormal.Z < MinExitGroundNormalZ || Cast<AMarburgumVehicle>(Under) || Cast<APawn>(Under))
            {
                continue;
            }
            Spot = Ground.ImpactPoint + FVector(0.0, 0.0, HalfHeight + 2.0);
        }
        else if (IsInWater(Door, Surface))
        {
            Spot = FVector(Door.X, Door.Y, Surface);
        }
        else
        {
            continue;
        }
        // The way out must not pass through a wall: from the seat to the spot, at the spot's height (audit C-01).
        if (!GetWorld()->OverlapBlockingTestByChannel(Spot, FQuat::Identity, ECC_Pawn, Shape, Params)
            && HasClearPath(FVector(From.X, From.Y, Spot.Z), Spot, &Who))
        {
            OutSpot = Spot;
            return true;
        }
    }
    return false;
}

bool AMarburgumVehicle::IsTooFastToBoard() const
{
    // The server reads the body itself, so a car sliding sideways or shunted this frame counts too; a client's
    // prompt reads the replicated motion, which trails it by at most one update.
    if (HasAuthority() && Body && Body->IsSimulatingPhysics())
    {
        return Body->GetPhysicsLinearVelocity().Size() > MaxBoardingSpeedMps * Cm;
    }
    return FMath::Abs(Motion.ForwardSpeed) > MaxBoardingSpeedMps;
}

bool AMarburgumVehicle::IsSeatHeldByTraffic(FName SeatId) const
{
    return bTrafficControlling && SeatId == GetDriverSeatId();
}

bool AMarburgumVehicle::HasClearPath(const FVector& From, const FVector& To, const AActor* Who) const
{
    FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumVehicleReach), false);
    IgnoreRiders(*this, Params);
    if (Who) Params.AddIgnoredActor(Who);
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Pawn, Params))
    {
        return true;
    }
    // Other people and cars are not walls; only the world's static geometry closes the way.
    const AActor* Blocker = Hit.GetActor();
    return Cast<APawn>(Blocker) != nullptr || Cast<AMarburgumVehicle>(Blocker) != nullptr;
}

int32 AMarburgumVehicle::DoorForSeat(FName SeatId) const
{
    // Doors: 0 front left, 1 front right, 2 rear left, 3 rear right. A seat without its own door uses the
    // front one on its side (the van's and lorry's cab doors).
    const FVehicleDefinition* Definition = GetDefinition();
    const FSeatDefinition* Seat = Definition ? FindSeat(*Definition, SeatId.ToString()) : nullptr;
    if (!Seat)
    {
        return INDEX_NONE;
    }
    const FVector Point = SeatPointCm(*Seat);
    const int32 Side = Point.Y < 0.0 ? 0 : 1;
    const int32 Rear = Point.X < 0.0 ? 2 : 0;
    const int32 Slot = Side + Rear;
    if (Rear && !Doors[Slot]->IsVisible())
    {
        return Side;
    }
    return Doors[Slot]->IsVisible() ? Slot : INDEX_NONE;
}

void AMarburgumVehicle::LogAuthority(const TCHAR* Event, const APlayerState* Who, FName SeatId, FName Reason) const
{
    // Seat names print as the catalogue spells them; an FName keeps whichever case the process saw first.
    const FVehicleDefinition* Definition = GetDefinition();
    const FSeatDefinition* Seat = Definition ? FindSeat(*Definition, SeatId.ToString()) : nullptr;
    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=%s vehicle=%s player=%d seat=%s reason=%s location=%s speed=%.2f"), LogPrefix,
        Event, *VehicleId.ToString(), Who ? Who->GetPlayerId() : -1, Seat ? Seat->Id : *SeatId.ToString(),
        Reason.IsNone() ? TEXT("-") : *Reason.ToString(), *GetActorLocation().ToString(), Motion.ForwardSpeed);
}

void AMarburgumVehicle::GetAll(const UWorld* World, TArray<AMarburgumVehicle*>& Out)
{
    Out.Reset();
    if (World)
    {
        for (TActorIterator<AMarburgumVehicle> It(World); It; ++It)
        {
            Out.Add(*It);
        }
    }
}

// ---- Client presentation ----

void AMarburgumVehicle::FollowServerMotion(float DeltaSeconds)
{
    if (Motion.Location.IsZero() && Motion.Rotation.Equals(FQuat::Identity))
    {
        return; // Nothing from the server yet: stay where the level put the car.
    }
    const FVector Target = Motion.Location;
    const FVector Current = GetActorLocation();
    if (!bHasMotion || FVector::Distance(Current, Target) > ServerStateSnap * Cm)
    {
        bHasMotion = true;
        SetActorLocationAndRotation(Target, Motion.Rotation, false, nullptr, ETeleportType::TeleportPhysics);
        return;
    }
    // A 30 Hz report should not show up as 30 Hz motion (the original's CharacterView-style blend).
    const float Blend = FMath::Min(1.f, static_cast<float>(ServerStateSharpness) * DeltaSeconds);
    const FQuat Rotation = FQuat::Slerp(GetActorQuat(), Motion.Rotation, Blend);
    SetActorLocationAndRotation(FMath::Lerp(Current, Target, Blend), Rotation, false, nullptr, ETeleportType::TeleportPhysics);
}

void AMarburgumVehicle::UpdateWheels(float DeltaSeconds)
{
    const FVehicleDefinition* Definition = GetDefinition();
    if (!Definition)
    {
        return;
    }
    const FTransform Transform = GetActorTransform();
    const FVector Up = Transform.GetUnitAxis(EAxis::Z);
    const double Reach = (Definition->SuspensionRestLength + Definition->WheelRadius) * Cm;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumVehicleWheelView), false);
    IgnoreRiders(*this, Params);

    // Rolling: the road speed over the tyre's radius.
    WheelSpin = FMath::Fmod(WheelSpin + static_cast<float>(Motion.ForwardSpeed / Definition->WheelRadius) * DeltaSeconds, 2.f * PI);
    const float SteerDegrees = FMath::RadiansToDegrees(Motion.SteerAngle);
    for (int32 Wheel = 0; Wheel < WheelCount; ++Wheel)
    {
        const FVector Mount = WheelAttachCm(*Definition, Wheel);
        const FVector Attach = Transform.TransformPosition(Mount);
        FHitResult Hit;
        double Drop = Definition->SuspensionRestLength * Cm; // hanging at full droop
        if (GetWorld()->LineTraceSingleByChannel(Hit, Attach, Attach - Up * Reach, ECC_Visibility, Params))
        {
            Drop = FMath::Max(0.0, Hit.Distance - Definition->WheelRadius * Cm);
        }
        Wheels[Wheel]->SetRelativeLocationAndRotation(Mount - FVector(0.0, 0.0, Drop),
            FRotator(-FMath::RadiansToDegrees(WheelSpin), Dynamics::IsFrontWheel(Wheel) ? SteerDegrees : 0.f, 0.f));
    }
}

void AMarburgumVehicle::OnRep_Occupants()
{
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }
    // A seat taken or left swings its door open while the occupant steps through (end_seat_pass).
    TSet<FName> Now;
    for (const FMarburgumVehicleOccupant& Entry : Occupants)
    {
        Now.Add(Entry.SeatId);
    }
    for (const FName& Seat : Now.Difference(ShownSeats).Union(ShownSeats.Difference(Now)))
    {
        const int32 Door = DoorForSeat(Seat);
        if (Door != INDEX_NONE)
        {
            DoorHold[Door] = static_cast<float>(DoorHoldSeconds);
        }
    }
    ShownSeats = MoveTemp(Now);
}

void AMarburgumVehicle::AnimateDoors(float DeltaSeconds)
{
    for (int32 Door = 0; Door < WheelCount; ++Door)
    {
        DoorHold[Door] = FMath::Max(0.f, DoorHold[Door] - DeltaSeconds);
        const float Target = DoorHold[Door] > 0.f ? static_cast<float>(DoorOpenRadians) : 0.f;
        const float Before = DoorAngle[Door];
        DoorAngle[Door] = FMath::FInterpConstantTo(DoorAngle[Door], Target, DeltaSeconds, static_cast<float>(DoorRadiansPerSecond));
        if (Before != DoorAngle[Door])
        {
            // Hinged on the forward edge: a left door's rear edge swings out to the left, a right door's to the right.
            const float Sign = Door % 2 == 0 ? 1.f : -1.f;
            const FQuat Swing(FVector::UpVector, Sign * DoorAngle[Door]);
            DoorHinges[Door]->SetRelativeRotation(RestDoorRotation[Door] * Swing);
        }
    }
}
