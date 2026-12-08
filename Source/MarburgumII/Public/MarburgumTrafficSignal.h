#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MarburgumTrafficSignal.generated.h"

UENUM(BlueprintType)
enum class EMarburgumSignalAxis : uint8
{
    EastWest,
    NorthSouth
};

UENUM(BlueprintType)
enum class EMarburgumSignalAspect : uint8
{
    Red,
    Amber,
    Green
};

/** Share one clock between opposing approaches; never author independent clocks at the same junction. */
UCLASS()
class MARBURGUMII_API AMarburgumTrafficSignal : public AActor
{
    GENERATED_BODY()

public:
    static constexpr double CycleSeconds = 16.384;

    /** The original per-junction offset, keyed by a stable nonnegative node ID. */
    UPROPERTY(EditAnywhere, Category = "Traffic", meta = (ClampMin = "0"))
    int32 JunctionId = 0;

    UFUNCTION(BlueprintPure, Category = "Traffic")
    EMarburgumSignalAspect AspectAt(EMarburgumSignalAxis Axis, double ServerSeconds) const;

    static bool ShouldStop(EMarburgumSignalAspect Aspect, double FrontGap, double Speed, double Decel, double Reaction);
};
