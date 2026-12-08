#pragma once
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace MarburgumII::TrafficSignalSmoke
{
    // Legacy graph junction 7737 is not tagged as signalized. Temporary test clock only.
    inline const FVector2D Conflict(-52314.614, -74761.308);
    inline const FVector2D Directions[] = {FVector2D(-2588.75, 7822.24).GetSafeNormal(), FVector2D(6522.93, 2172.27).GetSafeNormal()};
    inline constexpr double Approach[] = {1250, 1700};
    inline constexpr double Departure[] = {1500, 900};
    inline constexpr double StopBefore = 300;
    inline constexpr double ConflictHalf = 175;
    inline const FName SecondId(TEXT("legacy_lent_w202_pilot"));
    inline FVector2D Start(int32 I) { return Conflict - Directions[I] * Approach[I]; }
    inline FVector2D End(int32 I) { return Conflict + Directions[I] * Departure[I]; }
    inline double Station(int32 I, const FVector& At) { return FVector2D::DotProduct(FVector2D(At) - Conflict, Directions[I]); }
}
#endif
