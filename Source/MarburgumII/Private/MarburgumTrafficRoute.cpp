#include "MarburgumTrafficRoute.h"
#include "Components/SplineComponent.h"
#include "EngineUtils.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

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

namespace
{
    /** The lane from its stop line to JunctionReachCm beyond it, as a 2D polyline. */
    TArray<FVector2D> JunctionPath(const AMarburgumTrafficRoute& Route)
    {
        TArray<FVector2D> Points;
        if (!IsValid(Route.Lane) || Route.Lane->GetNumberOfSplinePoints() < 2) { return Points; }
        const double Length = Route.Lane->GetSplineLength();
        const double From = FMath::Clamp(Route.StopLineDistance, 0.0, Length);
        const double To = FMath::Min(Length, From + AMarburgumTrafficRoute::JunctionReachCm);
        constexpr double Step = 100.0;
        for (double At = From; ; At = FMath::Min(To, At + Step))
        {
            Points.Add(FVector2D(Route.Lane->GetLocationAtDistanceAlongSpline(At, ESplineCoordinateSpace::World)));
            if (At >= To) { break; }
        }
        return Points;
    }

    /** Proper crossing of two segments; touching at an end does not count. */
    bool SegmentsCross(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
    {
        const FVector2D R = B - A, S = D - C;
        const double Denominator = FVector2D::CrossProduct(R, S);
        if (FMath::Abs(Denominator) < UE_KINDA_SMALL_NUMBER) { return false; } // Parallel lanes do not cross.
        const double T = FVector2D::CrossProduct(C - A, S) / Denominator;
        const double U = FVector2D::CrossProduct(C - A, R) / Denominator;
        constexpr double Edge = 1e-6;
        return T > Edge && T < 1.0 - Edge && U > Edge && U < 1.0 - Edge;
    }
}

bool AMarburgumTrafficRoute::CrossesInJunction(const AMarburgumTrafficRoute& A, const AMarburgumTrafficRoute& B)
{
    const TArray<FVector2D> First = JunctionPath(A);
    const TArray<FVector2D> Second = JunctionPath(B);
    for (int32 I = 1; I < First.Num(); ++I)
    {
        for (int32 J = 1; J < Second.Num(); ++J)
        {
            if (SegmentsCross(First[I - 1], First[I], Second[J - 1], Second[J])) { return true; }
        }
    }
    return false;
}

TArray<FString> AMarburgumTrafficRoute::SignalProblems() const
{
    TArray<FString> Problems;
    const double Length = IsValid(Lane) ? Lane->GetSplineLength() : 0.0;
    if (!IsValid(Signal))
    {
        if (StopLineDistance > 0.0)
        {
            Problems.Add(FString::Printf(TEXT("%s has a stop line at %.0f cm but no signal"), *GetName(), StopLineDistance));
        }
        return Problems;
    }
    if (StopLineDistance <= 0.0 || StopLineDistance >= Length)
    {
        Problems.Add(FString::Printf(TEXT("%s: stop line %.0f cm is outside the lane (0, %.0f cm); cars would ignore %s"),
            *GetName(), StopLineDistance, Length, *Signal->GetName()));
        return Problems;
    }
    const UWorld* World = GetWorld();
    if (!World) { return Problems; }
    for (TActorIterator<AMarburgumTrafficRoute> It(const_cast<UWorld*>(World)); It; ++It)
    {
        const AMarburgumTrafficRoute* Other = *It;
        if (Other == this || Other->Signal != Signal || Other->SignalAxis != SignalAxis) { continue; }
        if (Other->StopLineDistance <= 0.0 || !IsValid(Other->Lane) || Other->StopLineDistance >= Other->Lane->GetSplineLength()) { continue; }
        if (CrossesInJunction(*this, *Other))
        {
            Problems.Add(FString::Printf(TEXT("%s crosses %s past the stop lines on the same axis of %s; both would get green together"),
                *GetName(), *Other->GetName(), *Signal->GetName()));
        }
    }
    return Problems;
}

#if WITH_EDITOR
EDataValidationResult AMarburgumTrafficRoute::IsDataValid(FDataValidationContext& Context) const
{
    EDataValidationResult Result = Super::IsDataValid(Context);
    for (const FString& Problem : SignalProblems())
    {
        Context.AddError(FText::FromString(Problem));
        Result = EDataValidationResult::Invalid;
    }
    return Result;
}
#endif
