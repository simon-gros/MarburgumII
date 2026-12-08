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

/** What a car has decided about the light ahead; held from amber until the next green (ADR-098). */
enum class EMarburgumSignalCommit : uint8
{
    None,
    Go,
    Stop
};

/** Share one clock between opposing approaches; never author independent clocks at the same junction. */
UCLASS()
class MARBURGUMII_API AMarburgumTrafficSignal : public AActor
{
    GENERATED_BODY()

public:
    /** Marburgum II's own cycle (MarburgumTrafficSignalContract.h, ADR-098). */
    static const double CycleSeconds;

    /** The original per-junction offset, keyed by a stable nonnegative node ID. */
    UPROPERTY(EditAnywhere, Category = "Traffic", meta = (ClampMin = "0"))
    int32 JunctionId = 0;

    UFUNCTION(BlueprintPure, Category = "Traffic")
    EMarburgumSignalAspect AspectAt(EMarburgumSignalAxis Axis, double ServerSeconds) const;

    /** The aspect a signal with this JunctionId shows; AspectAt is this for the actor's own ID. */
    static EMarburgumSignalAspect AspectFor(int32 Junction, EMarburgumSignalAxis Axis, double ServerSeconds);

    /** Seconds into the cycle at world time zero for this JunctionId (the original author's offset hash). */
    static double OffsetFor(int32 Junction);

    /** Amber with no decision yet: stop if the car can stop comfortably before the line. */
    static bool ShouldStop(EMarburgumSignalAspect Aspect, double FrontGap, double Speed, double Decel, double Reaction);

    struct FDecision
    {
        bool bStop = false;
        EMarburgumSignalCommit Commit = EMarburgumSignalCommit::None;
    };

    /**
     * The stop/go latch (audit A-01). Green clears it. At amber or red a car without a decision takes one: Go if
     * its front is already past the line or it cannot stop comfortably, otherwise Stop. A Go car never reacts to
     * red; a Stop car holds until green, even a little past the line (OverrunToleranceM).
     */
    static FDecision Decide(EMarburgumSignalAspect Aspect, EMarburgumSignalCommit Commit, double FrontGap, double Speed,
        double Decel, double Reaction);

    /**
     * What is wrong with this signal and every route bound to it (ADR-099): another signal with the same JunctionId
     * (the two would change together), no route using it, and each bound route's SignalProblems().
     */
    TArray<FString> BindingProblems() const;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
    /** The server logs a warning for every binding problem; cars otherwise ignore a bad binding silently. */
    virtual void BeginPlay() override;
};
