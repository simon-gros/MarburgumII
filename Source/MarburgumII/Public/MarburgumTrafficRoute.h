#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MarburgumTrafficSignal.h"
#include "MarburgumTrafficRoute.generated.h"

class USplineComponent;

/** An authored, one-way traffic lane. No car is spawned or controlled by placing a route alone. */
UCLASS()
class MARBURGUMII_API AMarburgumTrafficRoute : public AActor
{
    GENERATED_BODY()

public:
    AMarburgumTrafficRoute();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Traffic")
    TObjectPtr<USplineComponent> Lane;

    UPROPERTY(EditAnywhere, Category = "Traffic", meta = (ClampMin = "1.0", ClampMax = "25.0", Units = "m/s"))
    double SpeedLimit = 12.0;

    /** Ordered, directed exits through authored lane connectors. Closed loops ignore exits. */
    UPROPERTY(EditInstanceOnly, Category = "Traffic|Routing")
    TArray<TObjectPtr<AMarburgumTrafficRoute>> Exits;

    UPROPERTY(EditInstanceOnly, Category = "Traffic|Routing")
    bool bAmbientPreferred = true;

    /** For a junction connector: the lane that leads into it (ADR-106). */
    UPROPERTY(Transient)
    TObjectPtr<AMarburgumTrafficRoute> Feeder;

    /** For a junction connector: the connectors through the same junction it gives way to (ADR-106). */
    UPROPERTY(Transient)
    TArray<TObjectPtr<AMarburgumTrafficRoute>> YieldTo;

    AMarburgumTrafficRoute* ChooseExit(FRandomStream& Random) const;
    bool CanJoin(const AMarburgumTrafficRoute* Next) const;

    UPROPERTY(EditAnywhere, Category = "Traffic|Signal")
    TObjectPtr<AMarburgumTrafficSignal> Signal;

    UPROPERTY(EditAnywhere, Category = "Traffic|Signal")
    EMarburgumSignalAxis SignalAxis = EMarburgumSignalAxis::EastWest;

    /** Distance along this spline to the painted line, not the desired vehicle center. */
    UPROPERTY(EditAnywhere, Category = "Traffic|Signal", meta = (ClampMin = "0", Units = "cm"))
    double StopLineDistance = 0.0;

    /**
     * What is wrong with this route's signal binding (ADR-099, audit A-16/A-04): a stop line outside the lane or
     * without a signal, or a route on the same signal and axis whose path crosses this one past the stop lines
     * (both would get green together). Empty when sound or unsignalled.
     */
    TArray<FString> SignalProblems() const;

    /** True if the two lanes cross within the junction, from each stop line to JunctionReachCm beyond it. */
    static bool CrossesInJunction(const AMarburgumTrafficRoute& A, const AMarburgumTrafficRoute& B);
    static constexpr double JunctionReachCm = 4000.0;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
