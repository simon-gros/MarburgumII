#if WITH_DEV_AUTOMATION_TESTS
#include "MarburgumTrafficDensity.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumTrafficDensityTest, "Marburgum.Vehicles.TrafficDensity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumTrafficDensityTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::TrafficDensity;
    using MarburgumII::Street::EPeriod;
    using MarburgumII::Street::EZone;
    const auto Noon = FTrafficHour::At(1, 12);
    const auto Night = FTrafficHour::At(1, 3);
    const auto Weekend = FTrafficHour::At(5, 12);
    TestTrue(TEXT("Weekend starts Friday at 20:00"), !FTrafficHour::At(4, 19.999).bWeekend && FTrafficHour::At(4, 20).bWeekend);
    TestTrue(TEXT("Weekend ends Sunday at 20:00"), FTrafficHour::At(6, 19.999).bWeekend && !FTrafficHour::At(6, 20).bWeekend);
    for (int32 I = 0; I < MarburgumII::Street::PeriodCount; ++I)
    {
        const double Boundary = MarburgumII::Street::PeriodStartHours[I];
        TestTrue(TEXT("Traffic period starts on its exact boundary"), FTrafficHour::At(5, Boundary).Period == static_cast<EPeriod>(I));
        if (I > 0) { TestTrue(TEXT("Traffic retains the prior period up to the boundary"), FTrafficHour::At(5, Boundary - .01).Period == static_cast<EPeriod>(I-1)); }
    }
    TestTrue(TEXT("Missing clock fallback is ordinary noon"), FTrafficHour::At(-1, 100).Period == EPeriod::Day);
    TestEqual(TEXT("Weekday noon commercial"), Noon.DensityPercent(EZone::Commercial, true), 100);
    TestEqual(TEXT("Weekend noon commercial"), Weekend.DensityPercent(EZone::Commercial, true), 85);
    TestEqual(TEXT("Weekend industrial day"), Weekend.DensityPercent(EZone::Industrial, true), 27);
    TestEqual(TEXT("Quiet residential at night"), Night.DensityPercent(EZone::Residential, true), 8);
    TestEqual(TEXT("Unmapped viewer fallback is not the rural table"), Noon.DensityPercent(EZone::Rural, false), 30);
    TestEqual(TEXT("Recognized graph with unknown zone keeps full share"), Noon.DensityPercent(EZone::Count, true), 100);

    FTrafficBudget Missing(Noon, false), Mixed(Noon, true), Sat(Weekend, true), Split(Night, true);
    Missing.AddViewer(EZone::Commercial, true);
    TestEqual(TEXT("Missing graph has no demand"), Missing.Target(), 0);
    TestEqual(TEXT("No viewers means no demand"), Mixed.Target(), 0);
    Mixed.AddViewer(EZone::Commercial, true);
    Mixed.AddViewer(EZone::OldTown, true);
    TestEqual(TEXT("Mixed noon demand rounds to 26"), Mixed.Target(), 26);
    Split.AddViewer(EZone::School, true);
    Split.AddViewer(EZone::School, true);
    Split.AddViewer(EZone::School, true);
    TestEqual(TEXT("Sum three 0.8 demands then round, not each separately"), Split.Target(), 2);
    Sat.AddViewer(EZone::Commercial, true);
    TestEqual(TEXT("Weekend noon target reflects its own profile"), Sat.Target(), 14);
    TestEqual(TEXT("Deficit bounds attempts"), Mixed.AttemptLimit(24), 2);
    TestEqual(TEXT("Original attempt cap applies"), Mixed.AttemptLimit(0, 100), 6);
    TestEqual(TEXT("Caller can use a tighter cap"), Mixed.AttemptLimit(0, 2), 2);
    TestEqual(TEXT("Above target means no attempts, not forced removal"), Mixed.AttemptLimit(27), 0);
    for (int32 I = 0; I < 128; ++I) { Mixed.AddViewer(EZone::Commercial, true); }
    TestEqual(TEXT("Original global cap applies before any spawn"), Mixed.Target(), 80);

    TestEqual(TEXT("Busiest road always accepted"), RoadAcceptance(16, 16), 1.0);
    TestEqual(TEXT("A four-times quieter road has one quarter acceptance"), RoadAcceptance(4, 16), .25);
    TestEqual(TEXT("Very quiet eligible roads retain the 10% floor"), RoadAcceptance(.8, 16), .1);
    TestEqual(TEXT("Missing road density data does not thin eligible roads"), RoadAcceptance(0, 0), 1.0);
    return true;
}
#endif
