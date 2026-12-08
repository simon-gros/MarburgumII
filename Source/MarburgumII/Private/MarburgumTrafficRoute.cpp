#include "MarburgumTrafficRoute.h"
#include "Components/SplineComponent.h"

AMarburgumTrafficRoute::AMarburgumTrafficRoute()
{
    Lane = CreateDefaultSubobject<USplineComponent>(TEXT("TrafficLane"));
    SetRootComponent(Lane);
}

bool AMarburgumTrafficRoute::CanJoin(const AMarburgumTrafficRoute* Next) const
{
    if (!IsValid(Next) || Next == this || Next->GetWorld() != GetWorld() || !IsValid(Lane) || !IsValid(Next->Lane) ||
        Lane->IsClosedLoop() || Lane->GetNumberOfSplinePoints() < 2 || Next->Lane->GetNumberOfSplinePoints() < 2)
    {
        return false;
    }
    const double End = Lane->GetSplineLength();
    if (End < 400 || Next->Lane->GetSplineLength() < 400) { return false; }
    constexpr auto Space = ESplineCoordinateSpace::World;
    const FVector Seam = Lane->GetLocationAtDistanceAlongSpline(End, Space);
    const FVector Start = Next->Lane->GetLocationAtDistanceAlongSpline(0, Space);
    const FVector Arrival = (Seam - Lane->GetLocationAtDistanceAlongSpline(End - 100, Space)).GetSafeNormal2D();
    const FVector Departure = (Next->Lane->GetLocationAtDistanceAlongSpline(100, Space) - Start).GetSafeNormal2D();
    // Kinematic graph edges could turn on the spot. A physical car needs a smooth, joined connector.
    return FVector::DistSquared(Seam, Start) <= FMath::Square(25.0) && FVector::DotProduct(Arrival, Departure) >= 0.94;
}

AMarburgumTrafficRoute* AMarburgumTrafficRoute::ChooseExit(FRandomStream& Random) const
{
    TArray<AMarburgumTrafficRoute*, TInlineAllocator<8>> Preferred, Fallback;
    for (AMarburgumTrafficRoute* Candidate : Exits)
    {
        if (CanJoin(Candidate))
        {
            (Candidate->bAmbientPreferred ? Preferred : Fallback).AddUnique(Candidate);
        }
    }
    const auto& Pool = Preferred.IsEmpty() ? Fallback : Preferred;
    return Pool.IsEmpty() ? nullptr : Pool[Random.RandRange(0, Pool.Num() - 1)];
}
