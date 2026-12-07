#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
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
};
