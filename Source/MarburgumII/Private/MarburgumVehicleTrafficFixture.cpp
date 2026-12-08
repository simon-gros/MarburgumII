#include "MarburgumVehicle.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInterface.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficBranchSmoke.h"
#include "MarburgumTrafficSignalSmoke.h"
#include "MarburgumPedestrian.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

void AMarburgumVehicle::TickLentTrafficFixture()
{
    static const FString ReadyFile = []()
    {
        FString Path;
        FParse::Value(FCommandLine::Get(), TEXT("MB2LentTrafficReadyFile="), Path);
        return Path;
    }();
    static const bool bPobreska = FParse::Param(FCommandLine::Get(), TEXT("MB2PobreskaTraffic"));
    static const bool bRecovery = bPobreska && FParse::Param(FCommandLine::Get(), TEXT("MB2TrafficRecovery"));
    static const bool bMovingCrossing = bRecovery && FParse::Param(FCommandLine::Get(), TEXT("MB2MovingTrafficCrossing"));
    static const bool bPedestrian = bMovingCrossing && FParse::Param(FCommandLine::Get(), TEXT("MB2PedestrianTrafficCrossing"));
    static const bool bLeadCar = bPobreska && FParse::Param(FCommandLine::Get(), TEXT("MB2TrafficLeadCar"));
    constexpr double BlockerStation = 2450.0;
    constexpr double BlockerHalfWidth = 100.0;
    constexpr double CrossingStartOffset = -110.0;
    constexpr double CrossingEndOffset = 270.0;
    constexpr double CrossingSpeed = 85.0; // cm/s, with a pause in the lane to verify a full stop.
    constexpr double BlockerHalfLength = 45.0;
    static const bool bMappedTaborska = FParse::Param(FCommandLine::Get(), TEXT("MB2MappedTaborskaTraffic"));
    static const bool bMappedLinked = bMappedTaborska && FParse::Param(FCommandLine::Get(), TEXT("MB2MappedTaborskaLinked"));
    static const bool bBranch = FParse::Param(FCommandLine::Get(), TEXT("MB2MappedBranchTraffic"));
    static const bool bReverseBranches = bBranch && FParse::Param(FCommandLine::Get(), TEXT("MB2ReverseBranchOrder"));
    static const bool bSignalCross = FParse::Param(FCommandLine::Get(), TEXT("MB2TemporarySignalCrossing"));
    namespace SignalSmoke = MarburgumII::TrafficSignalSmoke;
    const bool bScreenAsphalt = bMappedTaborska || bBranch || bSignalCross;
    const bool bStageStreet = bPobreska || bScreenAsphalt;
    static const bool bStreet = bStageStreet || FParse::Param(FCommandLine::Get(), TEXT("MB2TaborskaTraffic"));
    static const bool bSurvey = !bPobreska && bStreet && FParse::Param(FCommandLine::Get(), TEXT("MB2TaborskaSurvey"));
    static const bool bPobreskaSurvey = bPobreska && FParse::Param(FCommandLine::Get(), TEXT("MB2PobreskaSurvey"));
    static const bool bScreenOnly = bStageStreet && FParse::Param(FCommandLine::Get(), TEXT("MB2TrafficScreenOnly"));
    const FName PilotId = bStreet ? FName(TEXT("legacy_lent_golf_pilot")) : FName(TEXT("legacy_lent_m_177_-221"));
    if (ReadyFile.IsEmpty() || VehicleId != PilotId || GetNetMode() != NM_DedicatedServer || bFixtureFinished) { return; }
    UWorld* World = GetWorld();
    const double Now = World->GetTimeSeconds();
    if (!TrafficRoute)
    {
        const AGameStateBase* State = World->GetGameState();
        const bool bObserversReady = State && State->PlayerArray.Num() >= 2 && IFileManager::Get().FileExists(*ReadyFile);
        if (bStageStreet && FixturePendingRoute.IsValid())
        {
            if (!bObserversReady || GetWheelsOnGround() < 4 || FMath::Abs(GetForwardSpeed()) > 0.25) { return; }
            if (bLeadCar)
            {
                const auto* Lead = Cast<AMarburgumVehicle>(FixtureBlocker.Get());
                if (!Lead || Lead->GetWheelsOnGround() < 4 || FMath::Abs(Lead->GetForwardSpeed()) > 0.25) { return; }
            }
            if (bSignalCross)
            {
                auto* Other = Cast<AMarburgumVehicle>(FixtureBlocker.Get());
                auto* OtherRoute = FixtureMappedSections[0].Get();
                auto* Signal = FixturePendingRoute->Signal.Get();
                using A = EMarburgumSignalAspect;
                if (!Other || !OtherRoute || !Signal || Other->GetWheelsOnGround() < 4 || FMath::Abs(Other->GetForwardSpeed()) > .25) { return; }
                const auto Axis = EMarburgumSignalAxis::EastWest;
                if (Signal->AspectAt(Axis, Now) != A::Green || Signal->AspectAt(Axis, Now - .25) != A::Red) { return; }
                Other->TrafficRoute = OtherRoute;
            }
            if (bRecovery)
            {
                const USplineComponent& Road = *FixturePendingRoute->Lane;
                const FVector At = Road.GetLocationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World) + FVector(0, 0, 75.0);
                const FRotator Facing = Road.GetRotationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World);
                FActorSpawnParameters Spawn;
                Spawn.ObjectFlags |= RF_Transient;
                const FVector Right = FRotationMatrix(FRotator(0, Facing.Yaw, 0)).GetUnitAxis(EAxis::Y);
                AActor* Blocker = nullptr;
                if (bPedestrian)
                {
                    const double HalfHeight = GetDefault<AMarburgumPedestrian>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
                    const FVector Start = At + Right * -145.0 + FVector(0, 0, HalfHeight - 55.0);
                    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
                    if (auto* Person = World->SpawnActor<AMarburgumPedestrian>(AMarburgumPedestrian::StaticClass(), Start, Right.Rotation(), Spawn))
                    {
                        Person->NpcId = TEXT("traffic_crossing_fixture");
                        FixturePedestrianVitality = Person->GetVitalityPoints();
                        Person->ForceNetUpdate();
                        Blocker = Person;
                    }
                }
                else { Blocker = World->SpawnActor<AActor>(Spawn); }
                if (!Blocker)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=blocker_spawn"));
                    bFixtureFinished = true;
                    return;
                }
                if (!bPedestrian)
                {
                    UBoxComponent* Box = NewObject<UBoxComponent>(Blocker, TEXT("TrafficRecoveryBlocker"));
                    Blocker->SetRootComponent(Box);
                    Box->SetMobility(EComponentMobility::Movable);
                    Box->SetBoxExtent(FVector(BlockerHalfLength, BlockerHalfWidth, 75.0));
                    Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
                    Box->SetWorldLocationAndRotation(At + Right * (bMovingCrossing ? CrossingStartOffset : 0.0), Facing);
                    Box->RegisterComponent();
                }
                FixtureBlocker = Blocker;
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=blocker_set station_cm=%.1f"), BlockerStation);
            }
            TrafficRoute = FixturePendingRoute.Get();
            FixtureStartAt = Now;
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=fixture_started length_cm=%.1f"), TrafficRoute->Lane->GetSplineLength());
            return;
        }
        if (!bStageStreet && !(bSurvey ? IFileManager::Get().FileExists(*ReadyFile) : bObserversReady)) { return; }

        // The Golf's previously driven courtyard line. Sample road height, never save a map actor.
        const FVector2D Courtyard[] = {{22149,17751}, {21915,17443}, {21794,17202}, {21734,16964}, {21723,16840}};
        // Taborska ulica, OSM way 399257975, in its one-way direction. Stop before the service junction.
        const FVector2D Street[] = {{11183,3406}, {11200,3200}, {10804,2434}, {10620,1999}, {10438,1526}, {10340,1110}};
        // Pobreška cesta, OSM way 244708054. Eastbound lane, between junctions, offset from the centerline.
        const FVector2D Pobreska[] = {{14560,4500}, {14499,6000}, {14448,7500}, {14443,8900}};
        // Original road_graph.json edges 31846..31854, correctly projected as Unreal (-south, east) cm.
        const FVector2D MappedTaborska[] = {{-13932,9969}, {-13362,7738}, {-12796,6324}, {-12272,5137},
            {-11662,3999}, {-11233,3199}, {-10804,2434}, {-10621,1999}, {-10438,1526}, {-10323,1063}};
        using namespace MarburgumII::TrafficBranchSmoke;
        const FVector2D BranchApproach[] = {FVector2D(ApproachStart), FVector2D(Seam)};
        const FVector2D SignalApproach[] = {SignalSmoke::Start(0), SignalSmoke::End(0)};
        const TArrayView<const FVector2D> Plan = bSignalCross ? MakeArrayView(SignalApproach) : bBranch ? MakeArrayView(BranchApproach) : (bMappedTaborska ? MakeArrayView(MappedTaborska) :
            (bPobreska ? MakeArrayView(Pobreska) : (bStreet ? MakeArrayView(Street) : MakeArrayView(Courtyard))));
        FCollisionQueryParams GroundProbe(SCENE_QUERY_STAT(MB2LentTrafficFixture), false, this);
        if (bSurvey || bPobreskaSurvey)
        {
            for (int32 Station = 0; Station <= (bPobreskaSurvey ? 60 : 23); ++Station)
            {
                // Survey across the mapped carriageway at each station. Do not assign a route or move the car.
                const double Y = bPobreskaSurvey ? 4500 + Station * 100 : 3400 - Station * 100;
                const double X = bPobreskaSurvey ? 14620 + (Y - 4500) * (164.0 / 1500.0) : 11183 + (Y - 3406) * 0.37;
                FString Samples;
                for (int32 Offset = -800; Offset <= 1200; Offset += 50)
                {
                    FHitResult Hit;
                    if (World->LineTraceSingleByChannel(Hit, FVector(X + Offset, Y, bPobreskaSurvey ? 2000 : 1550), FVector(X + Offset, Y, 200), ECC_Visibility, GroundProbe))
                    {
                        Samples += FString::Printf(TEXT(" %d:%.0f/%.2f/%s"), Offset, Hit.ImpactPoint.Z, Hit.ImpactNormal.Z, *GetNameSafe(Hit.GetActor()));
                    }
                    else { Samples += FString::Printf(TEXT(" %d:-"), Offset); }
                }
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=street_survey x=%.0f y=%.0f%s"), X, Y, *Samples);
            }
            bFixtureFinished = true;
            return;
        }
        TArray<FVector> Waypoints;
        for (const FVector2D& XY : Plan)
        {
            FHitResult Hit;
            if (!World->LineTraceSingleByChannel(Hit, FVector(XY, bSignalCross ? 3500 : bBranch ? 2600 : (bStageStreet ? 2000 : (bStreet ? 1650 : 1310))), FVector(XY, bStageStreet ? 300 : 980), ECC_Visibility, GroundProbe)
                || Hit.ImpactNormal.Z < 0.9)
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=road_sample x=%.0f y=%.0f z=%.0f nz=%.2f hit=%s"),
                    XY.X, XY.Y, Hit.ImpactPoint.Z, Hit.ImpactNormal.Z, *GetNameSafe(Hit.GetActor()));
                bFixtureFinished = true;
                return;
            }
            Waypoints.Add(Hit.ImpactPoint);
        }
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transient;
        AMarburgumTrafficRoute* Lane = World->SpawnActor<AMarburgumTrafficRoute>(Spawn);
        if (!Lane) { bFixtureFinished = true; return; }
        Lane->SpeedLimit = bSignalCross ? 7.0 : bScreenAsphalt ? 10.0 / 3.6 : (bStreet ? 6.0 : 4.5);
        Lane->Lane->SetSplinePoints(Waypoints, ESplineCoordinateSpace::World);
        for (int32 Index = 0; Index < Waypoints.Num(); ++Index)
        {
            Lane->Lane->SetSplinePointType(Index, (bBranch || bSignalCross) ? ESplinePointType::Linear : ESplinePointType::CurveClamped, false);
        }
        Lane->Lane->UpdateSpline();
        const auto ScreenLane = [&](AMarburgumTrafficRoute* Candidate)
        {
            // Screen the continuous spline, not just its control points. Static queries intentionally
            // leave pedestrians and moving vehicles to the normal authority obstacle logic.
            const FCollisionObjectQueryParams StaticOnly(ECC_WorldStatic);
            const double Length = Candidate->Lane->GetSplineLength();
            const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / ((bBranch || bSignalCross) ? 25.0 : 50.0)));
            FCollisionQueryParams TrackProbe = GroundProbe;
            TrackProbe.bTraceComplex = bScreenAsphalt;
            TrackProbe.bReturnFaceIndex = bScreenAsphalt;
            double PreviousZ[2] = {0, 0};
            FVector PreviousCenter = FVector::ZeroVector;
            const TCHAR* Rejection = nullptr;
            for (int32 Step = 0; Step <= Steps; ++Step)
            {
                const double Along = Length * Step / Steps;
                const auto Point = [Candidate](double D) { return Candidate->Lane->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World); };
                const FVector Center = Point(Along);
                const FVector Forward = (Point(FMath::Min(Along + 50.0, Length)) - Point(FMath::Max(Along - 50.0, 0.0))).GetSafeNormal2D();
                const FVector Right(-Forward.Y, Forward.X, 0.0);
                double Heights[2] = {0, 0};
                for (int32 Side = 0; Side < 2; ++Side)
                {
                    const FVector Track = Center + Right * (Side ? 68.0 : -68.0);
                    FHitResult Surface;
                    if (!World->LineTraceSingleByObjectType(Surface, Track + FVector(0,0,85), Track - FVector(0,0,115), StaticOnly, TrackProbe)
                        || Surface.ImpactNormal.Z < 0.94 || (Step > 0 && FMath::Abs(Surface.ImpactPoint.Z - PreviousZ[Side]) > 12.0))
                    {
                        UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=track_rejected track=%s surface_z=%.1f previous_z=%.1f normal_z=%.3f hit=%s"),
                            *Track.ToString(), Surface.ImpactPoint.Z, PreviousZ[Side], Surface.ImpactNormal.Z, *GetNameSafe(Surface.GetActor()));
                        Rejection = TEXT("tire_track");
                        break;
                    }
                    if (bScreenAsphalt)
                    {
                        int32 Section = 0;
                        const auto* Component = Surface.GetComponent();
                        const auto* Material = Component ? Component->GetMaterialFromCollisionFaceIndex(Surface.FaceIndex, Section) : nullptr;
                        if (!Material || !Material->GetName().Equals(TEXT("MI_LentAsphalt")))
                        { Rejection = TEXT("not_asphalt"); break; }
                    }
                    PreviousZ[Side] = Heights[Side] = Surface.ImpactPoint.Z;
                }
                const FVector SweepCenter(Center.X, Center.Y, (Heights[0] + Heights[1]) * 0.5 + 82.0);
                if (!Rejection && FMath::Abs(Heights[0] - Heights[1]) > 16.0) { Rejection = TEXT("cross_slope"); }
                const FQuat Rotation = Forward.Rotation().Quaternion();
                const auto Envelope = FCollisionShape::MakeBox(FVector(195.0, 86.0, 42.0));
                if (!Rejection && ((bScreenAsphalt && World->OverlapAnyTestByObjectType(SweepCenter, Rotation, StaticOnly, Envelope, TrackProbe)) ||
                    (Step > 0 && World->SweepTestByObjectType(PreviousCenter, SweepCenter, Rotation, StaticOnly, Envelope,
                        bScreenAsphalt ? TrackProbe : GroundProbe))))
                { Rejection = TEXT("body_clearance"); }
                if (Rejection)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=%s distance_cm=%.1f at=%s"),
                        Rejection, Along, *Center.ToString());
                    return false;
                }
                PreviousCenter = SweepCenter;
            }
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=%s samples=%d length_cm=%.1f"),
                bBranch ? TEXT("branch_path_clear") : TEXT("street_screen_clear"), Steps + 1, Length);
            return true;
        };
        if (bStreet && !ScreenLane(Lane))
        {
            Lane->Destroy();
            bFixtureFinished = true;
            return;
        }
        if (bSignalCross)
        {
            constexpr auto Space = ESplineCoordinateSpace::World;
            AMarburgumVehicle* Other = nullptr;
            for (TActorIterator<AMarburgumVehicle> It(World); It; ++It)
            {
                if (It->VehicleId == SignalSmoke::SecondId) { Other = *It; break; }
            }
            auto* OtherRoute = World->SpawnActor<AMarburgumTrafficRoute>(Spawn);
            auto* Signal = World->SpawnActor<AMarburgumTrafficSignal>(Spawn);
            TArray<FVector> OtherPoints;
            for (const FVector2D XY : {SignalSmoke::Start(1), SignalSmoke::End(1)})
            {
                FHitResult Hit;
                if (World->LineTraceSingleByChannel(Hit, FVector(XY, 3500), FVector(XY, 300), ECC_Visibility, GroundProbe) &&
                    Hit.ImpactNormal.Z >= .9) { OtherPoints.Add(Hit.ImpactPoint); }
            }
            bool bClear = Other && !Other->TrafficRoute && Other->GetOccupants().IsEmpty() && OtherRoute && Signal && OtherPoints.Num() == 2;
            if (bClear)
            {
                OtherRoute->Lane->SetSplinePoints(OtherPoints, Space, false);
                for (int32 I = 0; I < 2; ++I) { OtherRoute->Lane->SetSplinePointType(I, ESplinePointType::Linear, false); }
                OtherRoute->Lane->UpdateSpline();
                bClear = ScreenLane(OtherRoute);
                if (bClear && !bScreenOnly)
                {
                    const FRotator Facing(0, (OtherPoints[1] - OtherPoints[0]).Rotation().Yaw, 0);
                    bClear = Other->SetActorLocationAndRotation(OtherPoints[0] + FVector(0,0,105), Facing, false, nullptr, ETeleportType::TeleportPhysics);
                    Other->ForceNetUpdate();
                }
            }
            if (!bClear)
            {
                Lane->Destroy();
                if (OtherRoute) { OtherRoute->Destroy(); }
                if (Signal) { Signal->Destroy(); }
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=signal_stage"));
                bFixtureFinished = true;
                return;
            }
            Signal->JunctionId = 7737;
            Lane->Signal = OtherRoute->Signal = Signal;
            Lane->SignalAxis = EMarburgumSignalAxis::EastWest;
            OtherRoute->SignalAxis = EMarburgumSignalAxis::NorthSouth;
            Lane->StopLineDistance = (SignalSmoke::Approach[0] - SignalSmoke::StopBefore) * Lane->Lane->GetSplineLength() / (SignalSmoke::Approach[0] + SignalSmoke::Departure[0]);
            OtherRoute->StopLineDistance = (SignalSmoke::Approach[1] - SignalSmoke::StopBefore) * OtherRoute->Lane->GetSplineLength() / (SignalSmoke::Approach[1] + SignalSmoke::Departure[1]);
            OtherRoute->SpeedLimit = Lane->SpeedLimit;
            FixtureMappedSections.Add(OtherRoute);
            FixtureBlocker = Other;
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=signal_geometry node=7737 original_signal=0 paths=2"));
        }
        if (bBranch)
        {
            constexpr auto Space = ESplineCoordinateSpace::World;
            const FVector Entry = Waypoints[1];
            const FVector In = (Waypoints[1] - Waypoints[0]).GetSafeNormal2D();
            bool bClear = true;
            for (int32 I = 0; I < 2; ++I)
            {
                auto* Exit = World->SpawnActor<AMarburgumTrafficRoute>(Spawn);
                if (!Exit) { bClear = false; break; }
                FixtureMappedSections.Add(Exit);
                Exit->SpeedLimit = Lane->SpeedLimit;
                const FVector Out = (Ends[I] - TurnEnds[I]).GetSafeNormal2D();
                const FVector ExitSpan = Ends[I] - TurnEnds[I];
                auto* Spline = Exit->Lane.Get();
                Spline->SetSplinePoints({Entry, TurnEnds[I], Ends[I]}, Space, false);
                Spline->SetTangentsAtSplinePoint(0, In * (3 * TurnHandleCm), In * (3 * TurnHandleCm), Space, false);
                Spline->SetTangentsAtSplinePoint(1, Out * (3 * TurnHandleCm), ExitSpan, Space, false);
                Spline->SetTangentsAtSplinePoint(2, ExitSpan, ExitSpan, Space, false);
                Spline->UpdateSpline();
                if (!Lane->CanJoin(Exit) || !ScreenLane(Exit)) { bClear = false; break; }
            }
            if (!bClear)
            {
                for (const auto& Ref : FixtureMappedSections) { if (auto* Exit = Ref.Get()) { Exit->Destroy(); } }
                Lane->Destroy();
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=branch_geometry"));
                bFixtureFinished = true;
                return;
            }
            Lane->Exits = {FixtureMappedSections[bReverseBranches ? 1 : 0].Get(), FixtureMappedSections[bReverseBranches ? 0 : 1].Get()};
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=branch_geometry node=8187 choices=2 reversed=%d"), bReverseBranches);
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=street_screen_clear paths=3"));
        }
        if (bStageStreet)
        {
            if (bScreenOnly)
            {
                Lane->Destroy();
                bFixtureFinished = true;
                return;
            }
            const FVector Start = Waypoints[0] + FVector(0, 0, 105);
            const FRotator Facing(0.0, (Waypoints[1] - Waypoints[0]).Rotation().Yaw, 0.0);
            if (bScreenAsphalt)
            {
                // Keep both observers in relevancy for the full ~97 m route without standing in the lane.
                APlayerStart* ObserverStart = nullptr;
                const FVector Right = FRotationMatrix(Facing).GetUnitAxis(EAxis::Y);
                for (const double Offset : {400.0, -400.0, 550.0, -550.0, 700.0, -700.0})
                {
                    const FVector XY = Waypoints[0] + Right * Offset;
                    FHitResult Floor;
                    if (!World->LineTraceSingleByChannel(Floor, XY + FVector(0,0,250), XY - FVector(0,0,200), ECC_Visibility, GroundProbe) ||
                        Floor.ImpactNormal.Z < 0.9) { continue; }
                    const FVector ObserverAt = Floor.ImpactPoint + FVector(0,0,100);
                    if (World->OverlapBlockingTestByChannel(ObserverAt, FQuat::Identity, ECC_Pawn,
                        FCollisionShape::MakeCapsule(46, 96), GroundProbe)) { continue; }
                    ObserverStart = World->SpawnActor<APlayerStart>(ObserverAt, (Waypoints[1] - ObserverAt).Rotation(), Spawn);
                    if (ObserverStart) { break; }
                }
                if (!ObserverStart)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=observer_start"));
                    Lane->Destroy();
                    bFixtureFinished = true;
                    return;
                }
                ObserverStart->PlayerStartTag = bSignalCross ? TEXT("mb2_temporary_signal_observe") : bBranch ? TEXT("mb2_mapped_branch_observe") : TEXT("mb2_mapped_taborska_observe");
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=observer_start at=%s"), *ObserverStart->GetActorLocation().ToString());
            }
            if (!SetActorLocationAndRotation(Start, Facing, false, nullptr, ETeleportType::TeleportPhysics))
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=staging"));
                Lane->Destroy();
                bFixtureFinished = true;
                return;
            }
            if (bLeadCar)
            {
                AMarburgumVehicle* Lead = nullptr;
                static const FName LeadId(TEXT("legacy_lent_w202_pilot"));
                for (TActorIterator<AMarburgumVehicle> It(World); It; ++It)
                {
                    if (It->VehicleId == LeadId) { Lead = *It; break; }
                }
                const FVector LeadAt = Lane->Lane->GetLocationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World) + FVector(0, 0, 105);
                const double LeadYaw = Lane->Lane->GetRotationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World).Yaw;
                if (!Lead || Lead->TrafficRoute || !Lead->GetOccupants().IsEmpty() ||
                    !Lead->SetActorLocationAndRotation(LeadAt, FRotator(0, LeadYaw, 0), false, nullptr, ETeleportType::TeleportPhysics))
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=lead_stage"));
                    Lane->Destroy();
                    bFixtureFinished = true;
                    return;
                }
                FixtureBlocker = Lead;
                Lead->ForceNetUpdate();
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=lead_staged station_cm=%.1f"), BlockerStation);
            }
            if (bMappedLinked)
            {
                // Copy the original Hermite spans, not independently fitted pieces. Every tyre/body
                // sample above still describes the same path, including the two shared boundaries.
                constexpr int32 Boundaries[] = {0, 3, 6, 9};
                constexpr auto Space = ESplineCoordinateSpace::World;
                const auto* Original = Lane->Lane.Get();
                bool bValid = true;
                double TotalLength = 0;
                for (int32 Part = 0; Part < 3 && bValid; ++Part)
                {
                    auto* Section = World->SpawnActor<AMarburgumTrafficRoute>(Spawn);
                    if (!Section) { bValid = false; break; }
                    Section->SpeedLimit = Lane->SpeedLimit;
                    FixtureMappedSections.Add(Section);
                    auto* Spline = Section->Lane.Get();
                    TArray<FVector> Locations;
                    for (int32 I = Boundaries[Part]; I <= Boundaries[Part + 1]; ++I)
                    {
                        Locations.Add(Original->GetLocationAtSplinePoint(I, Space));
                    }
                    Spline->SetSplinePoints(Locations, Space, false);
                    for (int32 I = 0; I < Locations.Num(); ++I)
                    {
                        const int32 Source = Boundaries[Part] + I;
                        Spline->SetTangentsAtSplinePoint(I, Original->GetArriveTangentAtSplinePoint(Source, Space),
                            Original->GetLeaveTangentAtSplinePoint(Source, Space), Space, false);
                    }
                    Spline->UpdateSpline();
                    TotalLength += Spline->GetSplineLength();
                    for (int32 Sample = 0; Sample <= (Locations.Num() - 1) * 32; ++Sample)
                    {
                        const float K = Sample / 32.f;
                        if (FVector::DistSquared(Spline->GetLocationAtSplineInputKey(K, Space),
                            Original->GetLocationAtSplineInputKey(Boundaries[Part] + K, Space)) > 1.0)
                        { bValid = false; break; }
                    }
                    if (Part > 0)
                    {
                        auto* Previous = FixtureMappedSections[Part - 1].Get();
                        bValid = bValid && Previous->CanJoin(Section);
                        Previous->Exits.Add(Section);
                    }
                }
                bValid = bValid && FMath::Abs(TotalLength - Original->GetSplineLength()) < 2.0;
                Lane->Destroy();
                if (!bValid)
                {
                    for (const auto& Ref : FixtureMappedSections) { if (auto* Section = Ref.Get()) { Section->Destroy(); } }
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=linked_geometry"));
                    bFixtureFinished = true;
                    return;
                }
                Lane = FixtureMappedSections[0].Get();
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=linked_geometry sections=3 length_cm=%.1f"), TotalLength);
            }
            FixturePendingRoute = Lane;
            ForceNetUpdate();
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=street_staged at=%s"), *Start.ToString());
            return;
        }
        FixtureStartAt = Now;
        TrafficRoute = Lane;
        UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=fixture_started length_cm=%.1f"), Lane->Lane->GetSplineLength());
        return;
    }

    if (bSignalCross)
    {
        constexpr auto Space = ESplineCoordinateSpace::World;
        using A = EMarburgumSignalAspect;
        const auto* Other = Cast<AMarburgumVehicle>(FixtureBlocker.Get());
        const AMarburgumVehicle* Cars[] = {this, Other};
        const AMarburgumTrafficRoute* Routes[] = {TrafficRoute.Get(), FixtureMappedSections[0].Get()};
        bool bValid = Other && Routes[1] && Other->TrafficRoute == Routes[1];
        bool Occupied[2] = {};
        bool Stopped[2] = {};
        for (int32 I = 0; I < 2 && bValid; ++I)
        {
            const auto* Vehicle = Cars[I];
            const auto* Route = Routes[I];
            const double Progress = Route->Lane->GetDistanceAlongSplineAtLocation(Vehicle->GetActorLocation(), Space);
            const double HalfLength = Vehicle->GetDefinition()->BodyLength * 50;
            const double Station = SignalSmoke::Station(I, Vehicle->GetActorLocation());
            const double Gap = Route->StopLineDistance - Progress - HalfLength;
            const auto Aspect = Route->Signal->AspectAt(Route->SignalAxis, Now);
            const bool Still = FMath::Abs(Vehicle->GetForwardSpeed()) < .25 && Vehicle->GetWheelsOnGround() == 4;
            bValid = Vehicle->GetImpactCount() == 0 && Vehicle->GetOccupants().IsEmpty();
            if (I == 1 && FixtureSignalEntries[I] < 0 && Aspect == A::Red)
            {
                bValid &= Gap >= 0;
                if (Gap > 0 && Gap < 230 && Still)
                {
                    if (FixtureStillAt < 0) { FixtureStillAt = Now; }
                    if (!bFixtureBlockerCleared && Now - FixtureStillAt >= 1.0)
                    {
                        bFixtureBlockerCleared = true;
                        FixtureSignalRedGap = Gap;
                        UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=signal_red_hold gap_cm=%.1f hold_s=%.2f"), Gap, Now - FixtureStillAt);
                    }
                }
                else { FixtureStillAt = -1; }
            }
            if (Gap < 0 && FixtureSignalEntries[I] < 0)
            {
                bValid &= Aspect == A::Green && (I == 0 || (bFixtureBlockerCleared && FixtureSignalClears[0] >= 0));
                FixtureSignalEntries[I] = Now;
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=signal_entry axis=%d green=%d"), I, Aspect == A::Green);
            }
            Occupied[I] = Station + HalfLength > -SignalSmoke::ConflictHalf && Station - HalfLength < SignalSmoke::ConflictHalf;
            if (Station - HalfLength >= SignalSmoke::ConflictHalf && FixtureSignalClears[I] < 0)
            {
                FixtureSignalClears[I] = Now;
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=signal_clear axis=%d"), I);
            }
            const double Remaining = Route->Lane->GetSplineLength() - Progress;
            Stopped[I] = FixtureSignalClears[I] >= 0 && Still && Remaining >= 200 && Remaining <= 430;
        }
        if (!bValid || (Occupied[0] && Occupied[1]) || Now - FixtureStartAt > 60)
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=signal_invariant valid=%d overlap=%d elapsed=%.2f"),
                bValid, Occupied[0] && Occupied[1], Now - FixtureStartAt);
            bFixtureFinished = true;
        }
        else if (Stopped[0] && Stopped[1])
        {
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=fixture_stopped red_gap_cm=%.1f impacts=0"), FixtureSignalRedGap);
            bFixtureFinished = true;
        }
        return;
    }

    const double LocalDistance = TrafficRoute->Lane->GetDistanceAlongSplineAtLocation(GetActorLocation(), ESplineCoordinateSpace::World);
    double Distance = LocalDistance;
    double Remaining = TrafficRoute->Lane->GetSplineLength() - LocalDistance;
    if (bBranch)
    {
        using namespace MarburgumII::TrafficBranchSmoke;
        if (GetImpactCount() || !GetOccupants().IsEmpty())
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=branch_impact_or_occupied impacts=%d"), GetImpactCount());
            bFixtureFinished = true;
            return;
        }
        if (TrafficRoute != FixturePendingRoute.Get())
        {
            const int32 Branch = FixtureMappedSections.IndexOfByPredicate([this](const auto& Ref) { return Ref.Get() == TrafficRoute; });
            if (Branch == INDEX_NONE || (FixtureMappedSectionIndex && FixtureMappedSectionIndex != Branch + 1))
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=unexpected_branch"));
                bFixtureFinished = true;
                return;
            }
            if (FixtureMappedSectionIndex == 0)
            {
                if (GetForwardSpeed() <= 1.4 || GetWheelsOnGround() < 4)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=branch_handoff speed=%.2f wheels=%d"), GetForwardSpeed(), GetWheelsOnGround());
                    bFixtureFinished = true;
                    return;
                }
                FixtureMappedSectionIndex = Branch + 1;
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=branch_handoff edge=%d speed_mps=%.2f"), ExitEdges[Branch], GetForwardSpeed());
            }
            if (const auto* Approach = FixturePendingRoute.Get()) { Distance += Approach->Lane->GetSplineLength(); }
        }
    }
    if (bMappedLinked)
    {
        const int32 Section = FixtureMappedSections.IndexOfByPredicate([this](const auto& Ref) { return Ref.Get() == TrafficRoute; });
        if (Section < 0 || Section < FixtureMappedSectionIndex || Section > FixtureMappedSectionIndex + 1 ||
            GetImpactCount() || !GetOccupants().IsEmpty())
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=linked_invariant section=%d impacts=%d"), Section, GetImpactCount());
            bFixtureFinished = true;
            return;
        }
        if (Section != FixtureMappedSectionIndex)
        {
            if (GetForwardSpeed() <= 1.4 || GetWheelsOnGround() < 4)
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=linked_handoff speed=%.2f wheels=%d"), GetForwardSpeed(), GetWheelsOnGround());
                bFixtureFinished = true;
                return;
            }
            FixtureMappedSectionIndex = Section;
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=lane_handoff index=%d speed_mps=%.2f"), Section, GetForwardSpeed());
        }
        for (int32 I = 0; I < FixtureMappedSections.Num(); ++I)
        {
            if (I == Section) { continue; }
            const auto* Piece = FixtureMappedSections[I].Get();
            if (!Piece)
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=lost_linked_section"));
                bFixtureFinished = true;
                return;
            }
            (I < Section ? Distance : Remaining) += Piece->Lane->GetSplineLength();
        }
    }
    if (bLeadCar)
    {
        auto* Lead = Cast<AMarburgumVehicle>(FixtureBlocker.Get());
        const auto* FollowerDef = GetDefinition();
        const auto* LeadDef = Lead ? Lead->GetDefinition() : nullptr;
        if (!LeadDef || !FollowerDef || Lead->GetImpactCount() || GetImpactCount() ||
            !Lead->GetOccupants().IsEmpty() || !GetOccupants().IsEmpty())
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=lead_invariant"));
            bFixtureFinished = true;
            return;
        }
        const double LeadDistance = TrafficRoute->Lane->GetDistanceAlongSplineAtLocation(Lead->GetActorLocation(), ESplineCoordinateSpace::World);
        const double Gap = LeadDistance - Distance - (LeadDef->BodyLength + FollowerDef->BodyLength) * 50.0;
        if (Gap < 120.0)
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=lead_gap gap_cm=%.1f"), Gap);
            bFixtureFinished = true;
            return;
        }
        const bool bBothStill = FMath::Abs(GetForwardSpeed()) < 0.25 && FMath::Abs(Lead->GetForwardSpeed()) < 0.25;
        if (!bFixtureBlockerCleared)
        {
            if (bBothStill && Distance > 1100 && Gap <= 410)
            {
                if (FixtureStillAt < 0) { FixtureStillAt = Now; }
                if (Now - FixtureStillAt >= 3.0)
                {
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=lead_held follower_cm=%.1f gap_cm=%.1f hold_s=%.2f"), Distance, Gap, Now - FixtureStillAt);
                    Lead->TrafficRoute = TrafficRoute;
                    bFixtureBlockerCleared = true;
                    FixtureStillAt = -1.0;
                }
            }
            else { FixtureStillAt = -1.0; }
        }
        else
        {
            if (!bFixturePassedBlocker && Distance > BlockerStation && LeadDistance > 3550 && GetForwardSpeed() > 1.0)
            {
                bFixturePassedBlocker = true;
                UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=lead_following follower_cm=%.1f lead_cm=%.1f gap_cm=%.1f"), Distance, LeadDistance, Gap);
            }
            if (bFixturePassedBlocker && bBothStill && Distance > 3000 && LeadDistance > 3950 && Gap <= 410)
            {
                if (FixtureStillAt < 0) { FixtureStillAt = Now; }
                if (Now - FixtureStillAt >= 1.5)
                {
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=lead_stopped follower_cm=%.1f lead_cm=%.1f gap_cm=%.1f impacts=0"), Distance, LeadDistance, Gap);
                    bFixtureFinished = true;
                }
            }
            else { FixtureStillAt = -1.0; }
        }
        if (!bFixtureFinished && Now - FixtureStartAt > 45.0)
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=lead_timeout follower_cm=%.1f lead_cm=%.1f gap_cm=%.1f follower_mps=%.2f lead_mps=%.2f"),
                Distance, LeadDistance, Gap, GetForwardSpeed(), Lead->GetForwardSpeed());
            bFixtureFinished = true;
        }
        return;
    }
    if (bRecovery)
    {
        if (GetImpactCount() != 0 || !FixtureBlocker.IsValid() || !GetOccupants().IsEmpty())
        {
            UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=recovery_invariant impacts=%d"), GetImpactCount());
            bFixtureFinished = true;
            return;
        }
        double CrossingOffset = 0.0;
        double CrossingHalfWidth = BlockerHalfWidth;
        double ObstacleHalfLength = BlockerHalfLength;
        if (bMovingCrossing)
        {
            const auto& Road = *TrafficRoute->Lane;
            const FVector At = Road.GetLocationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World) + FVector(0, 0, 75.0);
            const double Yaw = Road.GetRotationAtDistanceAlongSpline(BlockerStation, ESplineCoordinateSpace::World).Yaw;
            const FVector Right = FRotationMatrix(FRotator(0, Yaw, 0)).GetUnitAxis(EAxis::Y);
            if (bPedestrian)
            {
                auto* Person = CastChecked<AMarburgumPedestrian>(FixtureBlocker.Get());
                CrossingHalfWidth = ObstacleHalfLength = Person->GetCapsuleComponent()->GetScaledCapsuleRadius();
                CrossingOffset = FVector::DotProduct(Person->GetActorLocation() - At, Right);
                if (FixturePedestrianVitality <= 0 || Person->GetVitalityPoints() != FixturePedestrianVitality ||
                    Person->IsIncapacitatedAuthority() || !Person->GetActorEnableCollision() ||
                    Person->GetCapsuleComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=pedestrian_integrity"));
                    bFixtureFinished = true;
                    return;
                }
                if (!bFixtureCrossingStarted && Now - FixtureStartAt >= 2.0 && GetForwardSpeed() > 1.4)
                {
                    bFixtureCrossingStarted = true;
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=crossing_started car_speed=%.2f"), GetForwardSpeed());
                }
                if (bFixtureCrossingStarted)
                {
                    Person->SetTrafficFixtureGoal(At + Right * (FixtureCrossingReleaseAt >= 0.0 ? 230.0 : 0.0));
                }
            }
            else
            {
                CrossingOffset = FixtureCrossingReleaseAt >= 0.0
                    ? FMath::Min(CrossingEndOffset, (Now - FixtureCrossingReleaseAt) * CrossingSpeed)
                    : FMath::Min(0.0, CrossingStartOffset + FMath::Max(0.0, Now - FixtureStartAt - 2.0) * CrossingSpeed);
                const FVector Destination = At + Right * CrossingOffset;
                if (!FixtureBlocker->GetActorLocation().Equals(Destination, 0.1) &&
                    !FixtureBlocker->SetActorLocation(Destination, false, nullptr, ETeleportType::None))
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=crossing_motion"));
                    bFixtureFinished = true;
                    return;
                }
                if (!FixtureBlocker->GetActorEnableCollision())
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=crossing_lost_collision"));
                    bFixtureFinished = true;
                    return;
                }
                if (!bFixtureCrossingStarted && CrossingOffset > CrossingStartOffset)
                {
                    if (GetForwardSpeed() <= 1.4)
                    {
                        UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=crossing_not_approaching speed=%.2f"), GetForwardSpeed());
                        bFixtureFinished = true;
                        return;
                    }
                    bFixtureCrossingStarted = true;
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=crossing_started car_speed=%.2f"), GetForwardSpeed());
                }
            }
        }
        if (!bFixtureBlockerCleared)
        {
            const auto* Definition = GetDefinition();
            if (!Definition)
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=recovery_no_vehicle_definition"));
                bFixtureFinished = true;
                return;
            }
            const double Gap = BlockerStation - ObstacleHalfLength - Distance - Definition->BodyLength * 50.0;
            if (Distance > 1000 && Gap >= 140 && Gap <= 410 && FMath::Abs(GetForwardSpeed()) < 0.25)
            {
                if (FixtureStillAt < 0) { FixtureStillAt = Now; }
                const double ClearanceOffset = CrossingHalfWidth + Definition->BodyWidth * 50.0;
                if (Now - FixtureStillAt >= 3.0 && FixtureCrossingReleaseAt < 0.0)
                {
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=blocker_held distance_cm=%.1f gap_cm=%.1f hold_s=%.2f impacts=0"),
                        Distance, Gap, Now - FixtureStillAt);
                    FixtureCrossingReleaseAt = Now;
                }
                if (FixtureCrossingReleaseAt >= 0.0 && (!bMovingCrossing || CrossingOffset >= ClearanceOffset))
                {
                    if (bMovingCrossing)
                    {
                        UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=crossing_clear offset_cm=%.1f collision=1"), CrossingOffset);
                    }
                    else
                    {
                        FixtureBlocker->SetActorEnableCollision(false);
                    }
                    bFixtureBlockerCleared = true;
                    FixtureStillAt = -1;
                    UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=blocker_cleared"));
                }
            }
            else
            {
                if (bMovingCrossing && FixtureStillAt >= 0.0 && Now - FixtureStillAt >= 1.0 &&
                    CrossingOffset < CrossingHalfWidth + Definition->BodyWidth * 50.0)
                {
                    UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=crept_before_crossing_clear speed=%.2f offset_cm=%.1f"),
                        GetForwardSpeed(), CrossingOffset);
                    bFixtureFinished = true;
                    return;
                }
                FixtureStillAt = -1;
            }
            if (!bFixtureBlockerCleared && Now - FixtureStartAt > (bMovingCrossing ? 30.0 : 22.0))
            {
                UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=blocker_hold_timeout distance_cm=%.1f gap_cm=%.1f speed=%.2f"),
                    Distance, Gap, GetForwardSpeed());
                bFixtureFinished = true;
            }
            return;
        }
        if (!bFixturePassedBlocker && Distance > BlockerStation + 300 && GetForwardSpeed() > 1.0)
        {
            bFixturePassedBlocker = true;
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=blocker_passed distance_cm=%.1f speed=%.2f"), Distance, GetForwardSpeed());
        }
    }
    if ((!bRecovery || bFixturePassedBlocker) && (!bBranch || FixtureMappedSectionIndex > 0) && Distance > (bBranch ? 3100 : (bMappedTaborska ? 9000 : (bPobreska ? 3500 : (bStreet ? 1800 : 550)))) && Remaining >= 220 && Remaining < 420 && FMath::Abs(GetForwardSpeed()) < 0.25 && GetImpactCount() == 0)
    {
        if (FixtureStillAt < 0) { FixtureStillAt = Now; }
        if (Now - FixtureStillAt >= 1.0)
        {
            UE_LOG(LogTemp, Display, TEXT("MB2TRAFFIC role=server event=fixture_stopped distance_cm=%.1f remaining_cm=%.1f impacts=0"), Distance, Remaining);
            bFixtureFinished = true;
        }
    }
    else { FixtureStillAt = -1; }
    if (!bFixtureFinished && Now - FixtureStartAt > (bScreenAsphalt ? 60.0 : (bRecovery ? 38.0 : 28.0)))
    {
        UE_LOG(LogTemp, Error, TEXT("MB2TRAFFIC role=server event=fixture_failed reason=stop_timeout progress_cm=%.1f remaining_cm=%.1f speed=%.2f impacts=%d"),
            Distance, Remaining, GetForwardSpeed(), GetImpactCount());
        bFixtureFinished = true;
    }
}
#endif
