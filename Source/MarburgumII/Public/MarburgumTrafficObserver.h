#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MarburgumTrafficObserver.generated.h"

class AMarburgumVehicle;

/**
 * What a player sees of live traffic (ADR-108). On a client started with -MB2TrafficObserveSeconds=N it watches the
 * traffic cars the server sends it (cars spawned at run time, not placed in the level) and logs every 10 s: how many it
 * holds, how near the nearest is, its frame time; and for every car that arrives, how far away it was when it did and
 * whether the player could have seen it appear (in front of the camera with nothing in between). After N seconds it
 * logs a summary and quits. Development builds only.
 */
UCLASS()
class MARBURGUMII_API UMarburgumTrafficObserver : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

private:
    void Look(double Now);
    void Summary(const TCHAR* Event, double Now) const;

    double Seconds = 0.0;
    double StartedAt = -1.0;
    double NextLookAt = 0.0;
    TSet<TWeakObjectPtr<AMarburgumVehicle>> Known;
    int32 Arrived = 0;
    int32 ArrivedNear = 0;
    int32 ArrivedInView = 0;
    double NearestArrivalM = TNumericLimits<double>::Max();
    double NearestInViewArrivalM = TNumericLimits<double>::Max();
    int32 MaxHeld = 0;
    double SumHeld = 0.0;
    int32 Looks = 0;
    double FrameSum = 0.0;
    double FrameWorst = 0.0;
    int32 Frames = 0;
    bool bDone = false;
};
