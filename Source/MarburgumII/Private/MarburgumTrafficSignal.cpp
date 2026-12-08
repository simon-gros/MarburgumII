#include "MarburgumTrafficSignal.h"

EMarburgumSignalAspect AMarburgumTrafficSignal::AspectAt(EMarburgumSignalAxis Axis, double ServerSeconds) const
{
    const double Offset = ((static_cast<int64>(FMath::Max(0, JunctionId)) * 7919) % 97) * CycleSeconds / 97.0;
    double Phase = FMath::Fmod(ServerSeconds + Offset, CycleSeconds);
    if (Phase < 0.0) { Phase += CycleSeconds; }
    const double Start = Axis == EMarburgumSignalAxis::EastWest ? 0.0 : 6.0;
    if (Phase >= Start && Phase < Start + 5.0) { return EMarburgumSignalAspect::Green; }
    if (Phase >= Start + 5.0 && Phase < Start + 6.0) { return EMarburgumSignalAspect::Amber; }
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
