#include "MarburgumTrafficSignal.h"
#include "EngineUtils.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficSignalContract.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

const double AMarburgumTrafficSignal::CycleSeconds = MarburgumII::TrafficSignal::CycleSeconds;

EMarburgumSignalAspect AMarburgumTrafficSignal::AspectAt(EMarburgumSignalAxis Axis, double ServerSeconds) const
{
    return AspectFor(JunctionId, Axis, ServerSeconds);
}

double AMarburgumTrafficSignal::OffsetFor(int32 Junction)
{
    // The per-junction offset is the original author's own; only the cycle under it is new (ADR-098).
    return ((static_cast<int64>(FMath::Max(0, Junction)) * 7919) % 97) * MarburgumII::TrafficSignal::CycleSeconds / 97.0;
}

EMarburgumSignalAspect AMarburgumTrafficSignal::AspectFor(int32 Junction, EMarburgumSignalAxis Axis, double ServerSeconds)
{
    double Phase = FMath::Fmod(ServerSeconds + OffsetFor(Junction), MarburgumII::TrafficSignal::CycleSeconds);
    if (Phase < 0.0) { Phase += MarburgumII::TrafficSignal::CycleSeconds; }
    constexpr double Half = MarburgumII::TrafficSignal::GreenSeconds + MarburgumII::TrafficSignal::AmberSeconds + MarburgumII::TrafficSignal::AllRedSeconds;
    const double Start = Axis == EMarburgumSignalAxis::EastWest ? 0.0 : Half;
    if (Phase >= Start && Phase < Start + MarburgumII::TrafficSignal::GreenSeconds) { return EMarburgumSignalAspect::Green; }
    if (Phase >= Start + MarburgumII::TrafficSignal::GreenSeconds && Phase < Start + MarburgumII::TrafficSignal::GreenSeconds + MarburgumII::TrafficSignal::AmberSeconds)
    {
        return EMarburgumSignalAspect::Amber;
    }
    return EMarburgumSignalAspect::Red;
}

bool AMarburgumTrafficSignal::ShouldStop(EMarburgumSignalAspect Aspect, double FrontGap, double Speed, double Decel, double Reaction)
{
    if (FrontGap < 0.0 || Aspect == EMarburgumSignalAspect::Green) { return false; }
    if (Aspect == EMarburgumSignalAspect::Red) { return true; }
    const double ForwardSpeed = FMath::Max(0.0, Speed);
    const double StopDistance = FMath::Square(ForwardSpeed) / (2.0 * FMath::Max(0.1, Decel)) + ForwardSpeed * Reaction;
    return FrontGap >= StopDistance;
}

AMarburgumTrafficSignal::FDecision AMarburgumTrafficSignal::Decide(EMarburgumSignalAspect Aspect, EMarburgumSignalCommit Commit,
    double FrontGap, double Speed, double Decel, double Reaction)
{
    using C = EMarburgumSignalCommit;
    if (Aspect == EMarburgumSignalAspect::Green) { return {}; }
    if (Commit == C::Go) { return { false, C::Go }; }
    if (Commit == C::Stop)
    {
        // Deep in the box the safe thing is to clear it, not to stop where crossing traffic will drive.
        if (FrontGap < -MarburgumII::TrafficSignal::OverrunToleranceM) { return { false, C::Go }; }
        return { true, C::Stop };
    }
    if (FrontGap < 0.0) { return { false, C::Go }; }
    const bool bStop = ShouldStop(Aspect, FrontGap, Speed, Decel, Reaction);
    return { bStop, bStop ? C::Stop : C::Go };
}

TArray<FString> AMarburgumTrafficSignal::BindingProblems() const
{
    TArray<FString> Problems;
    UWorld* World = GetWorld();
    if (!World) { return Problems; }
    for (TActorIterator<AMarburgumTrafficSignal> It(World); It; ++It)
    {
        if (*It != this && It->JunctionId == JunctionId)
        {
            Problems.Add(FString::Printf(TEXT("%s shares JunctionId %d with %s; the two lights would change together"),
                *GetName(), JunctionId, *It->GetName()));
        }
    }
    int32 Bound = 0;
    for (TActorIterator<AMarburgumTrafficRoute> It(World); It; ++It)
    {
        if (It->Signal != this) { continue; }
        ++Bound;
        Problems.Append(It->SignalProblems());
    }
    if (Bound == 0) { Problems.Add(FString::Printf(TEXT("%s is not used by any traffic route"), *GetName())); }
    return Problems;
}

#if WITH_EDITOR
EDataValidationResult AMarburgumTrafficSignal::IsDataValid(FDataValidationContext& Context) const
{
    EDataValidationResult Result = Super::IsDataValid(Context);
    for (const FString& Problem : BindingProblems())
    {
        Context.AddError(FText::FromString(Problem));
        Result = EDataValidationResult::Invalid;
    }
    return Result;
}
#endif

void AMarburgumTrafficSignal::BeginPlay()
{
    Super::BeginPlay();
    if (!HasAuthority()) { return; }
    for (const FString& Problem : BindingProblems())
    {
        UE_LOG(LogTemp, Warning, TEXT("MB2TRAFFIC role=server event=signal_binding_invalid %s"), *Problem);
    }
}
