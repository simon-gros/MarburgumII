#pragma once

#include "MarburgumStreetContract.h"

namespace MarburgumII::TrafficDensity
{
    constexpr int32 CarsPerViewer = 16;
    constexpr int32 OriginalGlobalCap = 80;
    constexpr int32 OriginalAttemptsPerStep = 6;

    // Original Marburgum f8ae0827, project/data/population_groups.json: car scalars only.
    // Integer hundredths retain the source precision and make rounding after summation exact.
    inline constexpr uint8 WeekdayDensity[][Street::PeriodCount] = {
        {10, 50, 60, 50, 25}, {15, 90,100, 80, 30}, {10, 80, 50, 80, 25}, {8, 60, 40, 60, 15},
        {20, 90, 80, 50, 15}, { 5, 60, 40, 30, 10}, { 5, 20, 20, 20,  5}, {5, 30, 30, 25,  5}
    };
    inline constexpr uint8 WeekendDensity[][Street::PeriodCount] = {
        {10, 30, 51, 45, 25}, {15, 54, 85, 72, 30}, {10, 48, 42, 72, 25}, {8, 36, 34, 54, 15},
        { 8, 22, 27, 18,  6}, { 5, 36, 34, 27, 10}, { 5, 12, 17, 18,  5}, {5, 18, 26, 23,  5}
    };
    static_assert(UE_ARRAY_COUNT(WeekdayDensity) == Street::ZoneCount && UE_ARRAY_COUNT(WeekendDensity) == Street::ZoneCount);

    struct FTrafficHour
    {
        Street::EPeriod Period = Street::EPeriod::Day;
        bool bWeekend = false;

        // Local civil clock, Monday=0. Traffic uses its own original period boundaries,
        // not Marburgum II's shifted pedestrian hours. Weather does not scale car demand.
        static FTrafficHour At(int32 Weekday, double LocalHour)
        {
            if (Weekday < 0 || Weekday > 6 || !FMath::IsFinite(LocalHour) || LocalHour < 0 || LocalHour >= 24) { return {}; }
            int32 Period = 0;
            while (Period + 1 < Street::PeriodCount && LocalHour >= Street::PeriodStartHours[Period + 1]) { ++Period; }
            const double WeekHour = Weekday * 24 + LocalHour;
            return {static_cast<Street::EPeriod>(Period), WeekHour >= 116 && WeekHour < 164};
        }

        int32 DensityPercent(Street::EZone Zone, bool bHasNearestNode) const
        {
            if (!bHasNearestNode) { return 30; }
            const int32 Z = static_cast<int32>(Zone);
            if (Z >= Street::ZoneCount) { return 100; } // Original mapped node without a known zone.
            const int32 P = static_cast<int32>(Period);
            check(P < Street::PeriodCount);
            return bWeekend ? WeekendDensity[Z][P] : WeekdayDensity[Z][P];
        }
    };

    struct FTrafficBudget
    {
        explicit FTrafficBudget(FTrafficHour InHour, bool bInGraphReady) : Hour(InHour), bGraphReady(bInGraphReady) {}

        void AddViewer(Street::EZone Zone, bool bHasNearestNode)
        {
            if (bGraphReady)
            {
                DemandHundredths = FMath::Min(100 * OriginalGlobalCap,
                    DemandHundredths + CarsPerViewer * Hour.DensityPercent(Zone, bHasNearestNode));
            }
        }

        int32 Target() const { return (DemandHundredths + 50) / 100; }

        // Existing ambient cars consume the target. A zero deficit is never a despawn command.
        int32 AttemptLimit(int32 ExistingAmbient, int32 AttemptBudget = OriginalAttemptsPerStep) const
        {
            return FMath::Clamp(Target() - FMath::Max(0, ExistingAmbient), 0,
                FMath::Clamp(AttemptBudget, 0, OriginalAttemptsPerStep));
        }

    private:
        FTrafficHour Hour;
        bool bGraphReady;
        int32 DemandHundredths = 0;
    };

    // Apply after route eligibility, not in place of it. No density data means no thinning.
    inline double RoadAcceptance(double CarsPerKm, double MaxCarsPerKm)
    {
        if (!FMath::IsFinite(MaxCarsPerKm) || MaxCarsPerKm <= 0) { return 1.0; }
        if (!FMath::IsFinite(CarsPerKm)) { return 0.0; }
        return FMath::Clamp(CarsPerKm / MaxCarsPerKm, .1, 1.0);
    }
}
