#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MarburgumCarLaneRoutes.h"
#include "MarburgumCarLaneDriveFixture.generated.h"

class AMarburgumVehicle;

/**
 * Drives the car lane network on the level itself (ADR-105). On a dedicated server started with -MB2CarLaneDrive, after
 * the level is in, it takes a few real junctions of lent_car_lanes.json (a right turn, straight on, a left turn, a
 * signalled junction and a bridge), puts each up as routes at the heights of the lanes' ground file, drives a Golf
 * through it with the traffic pilot and logs what happened. Then it exits: 0 if every drive passed.
 *
 *   UnrealEditor-Cmd MarburgumII.uproject /Game/World/lent -server -nullrhi -unattended -MB2CarLaneDrive
 *   (scripts\car-lane-drive-windows.ps1)
 *
 * Development builds only; it does nothing in a game a player plays.
 */
UCLASS()
class MARBURGUMII_API UMarburgumCarLaneDriveFixture : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

private:
    struct FDrive
    {
        const TCHAR* Name = TEXT("");
        MarburgumII::CarLanes::FChain Chain;
    };

    void StartDrive();
    double Needed() const;
    void FinishDrive(const TCHAR* Outcome);
    void Clear();

    MarburgumII::CarLanes::FNetwork Network;
    TFunction<double(const FVector&)> Ground;
    TArray<FDrive> Drives;
    int32 Current = INDEX_NONE;
    FMarburgumLaneRoutes Routes;
    TWeakObjectPtr<AMarburgumVehicle> Car;
    double StartedAt = -1.0;
    double ReadyAt = -1.0;
    bool bReached = false;
    double Progress = 0.0;
    double MaxOffset = 0.0;
    double MaxTilt = 0.0;
    int32 Passed = 0;
    bool bFinished = false;
};
