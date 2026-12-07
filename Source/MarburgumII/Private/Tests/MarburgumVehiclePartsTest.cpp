#include "MarburgumVehiclePartPresentation.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarburgumVehiclePartsTest, "Marburgum.Vehicles.Parts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarburgumVehiclePartsTest::RunTest(const FString& Parameters)
{
    using namespace MarburgumII::VehicleParts;
    using namespace MarburgumII::VehicleCondition;
    using EPart = EMarburgumVehiclePart;
    const EOpening Openings[] = { EOpening::DoorFrontLeft, EOpening::DoorFrontRight, EOpening::DoorRearLeft,
        EOpening::DoorRearRight, EOpening::Bonnet, EOpening::Boot };
    const EPanel Panels[] = { EPanel::FrontBumper, EPanel::RearBumper, EPanel::Windscreen };
    const TCHAR* ExpectedSockets[] = { TEXT("Door0"), TEXT("Door1"), TEXT("Door2"), TEXT("Door3"),
        TEXT("Bonnet"), TEXT("Boot"), TEXT("FrontBumper"), TEXT("RearBumper"), TEXT("Windscreen") };
    TestEqual(TEXT("Pristine state has no missing bits"), MissingMask(FParts{}), uint16(0));
    FParts AllGone;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const EPart Part = static_cast<EPart>(Index);
        TestEqual(TEXT("Stable asset socket"), FString(Sockets[Index]), FString(ExpectedSockets[Index]));
        FParts OneGone;
        if (Index < OpeningCount)
        {
            auto& State = OneGone.Openings[static_cast<int32>(Openings[Index])];
            State = EOpeningState::Swinging;
            TestEqual(TEXT("Swinging does not disappear"), MissingMask(OneGone), uint16(0));
            State = AllGone.Openings[static_cast<int32>(Openings[Index])] = EOpeningState::Gone;
        }
        else
        {
            const int32 Panel = static_cast<int32>(Panels[Index - OpeningCount]);
            OneGone.Panels[Panel] = AllGone.Panels[Panel] = EPanelState::Gone;
        }
        const uint16 Missing = MissingMask(OneGone);
        TestEqual(TEXT("Only the matching part is missing"), Missing, Bit(Part));
        TestFalse(TEXT("Lost part is hidden"), ShouldShow(true, true, Missing, Part));
        TestTrue(TEXT("Other parts remain mounted"), ShouldShow(true, true, Missing, static_cast<EPart>((Index + 1) % Count)));
        TestFalse(TEXT("No orphan mesh without socket"), ShouldShow(true, false, 0, Part));
        TestFalse(TEXT("No visible part without mesh"), ShouldShow(false, true, 0, Part));
    }
    TestEqual(TEXT("All nine independent parts can disappear"), MissingMask(AllGone), uint16((1u << Count) - 1));
    return true;
}
#endif
