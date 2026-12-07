#include "MarburgumTrafficRoute.h"
#include "Components/SplineComponent.h"

AMarburgumTrafficRoute::AMarburgumTrafficRoute()
{
    Lane = CreateDefaultSubobject<USplineComponent>(TEXT("TrafficLane"));
    SetRootComponent(Lane);
}
