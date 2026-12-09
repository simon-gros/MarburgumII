#include "MarburgumCarLaneRoutes.h"

#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "MarburgumTrafficRoute.h"
#include "MarburgumTrafficSignal.h"
#include "MarburgumWorldLoading.h"

namespace MarburgumCarLaneRoutes
{
    namespace
    {
        AMarburgumTrafficRoute* SpawnRoute(UWorld& World, const TArray<FVector>& Plan, double SpeedLimitMps,
            TFunctionRef<double(const FVector&)> GroundZ)
        {
            auto* Route = World.SpawnActor<AMarburgumTrafficRoute>();
            if (!Route) { return nullptr; }
            TArray<FVector> Points;
            Points.Reserve(Plan.Num());
            for (const FVector& P : Plan) { Points.Add(FVector(P.X, P.Y, GroundZ(P))); }
            constexpr auto Space = ESplineCoordinateSpace::World;
            Route->Lane->SetSplinePoints(Points, Space, false);
            for (int32 I = 0; I < Points.Num(); ++I) { Route->Lane->SetSplinePointType(I, ESplinePointType::CurveClamped, false); }
            Route->Lane->UpdateSpline();
            Route->SpeedLimit = FMath::Clamp(SpeedLimitMps, 1.0, 25.0);
            return Route;
        }
    }

    TArray<FVector> SurveyPoints(const MarburgumII::CarLanes::FNetwork& Network)
    {
        TArray<FVector> Out;
        for (const auto& Lane : Network.Lanes)
        {
            for (const FVector& P : Lane.Points) { Out.Add(Lane.bBridge ? FVector(P.X, P.Y, BridgeSurveyCm) : P); }
        }
        for (const auto& Connector : Network.Connectors)
        {
            const bool bBridge = Network.Lanes.IsValidIndex(Connector.From) && Network.Lanes.IsValidIndex(Connector.To)
                && Network.Lanes[Connector.From].bBridge && Network.Lanes[Connector.To].bBridge;
            for (const FVector& P : Connector.Points) { Out.Add(bBridge ? FVector(P.X, P.Y, BridgeSurveyCm) : P); }
        }
        return Out;
    }

    TOptional<double> FindGround(const UWorld& World, const FVector& Survey)
    {
        constexpr double WalkableNormalZ = 0.7;
        constexpr double WindowCm = 300.0;
        const bool bBridge = Survey.Z >= BridgeSurveyCm * 0.5;
        const FVector From = bBridge ? FVector(Survey.X, Survey.Y, 30000.0) : Survey + FVector(0.0, 0.0, WindowCm);
        const FVector To = bBridge ? FVector(Survey.X, Survey.Y, -5000.0) : Survey - FVector(0.0, 0.0, WindowCm);
        FCollisionQueryParams Params(SCENE_QUERY_STAT(MarburgumCarLaneGround), true);
        TArray<FHitResult> Hits;
        World.LineTraceMultiByObjectType(Hits, From, To, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllStaticObjects), Params);
        TOptional<double> Best;
        for (const FHitResult& Hit : Hits)
        {
            if (Hit.ImpactNormal.Z < WalkableNormalZ) { continue; }
            const double Z = Hit.ImpactPoint.Z;
            if (bBridge) { if (!Best || Z > *Best) { Best = Z; } }
            else if (!Best || FMath::Abs(Z - Survey.Z) < FMath::Abs(*Best - Survey.Z)) { Best = Z; }
        }
        return Best;
    }

    TFunction<double(const FVector&)> GroundLookup(const MarburgumII::CarLanes::FNetwork& Network, const TArray<TOptional<double>>& Ground)
    {
        TMap<FIntPoint, double> Heights;
        const TArray<FVector> Survey = SurveyPoints(Network);
        for (int32 I = 0; I < Survey.Num() && I < Ground.Num(); ++I)
        {
            if (Ground[I].IsSet()) { Heights.Add(FIntPoint(FMath::RoundToInt(Survey[I].X), FMath::RoundToInt(Survey[I].Y)), *Ground[I]); }
        }
        return [Heights = MoveTemp(Heights)](const FVector& P)
        {
            const double* Z = Heights.Find(FIntPoint(FMath::RoundToInt(P.X), FMath::RoundToInt(P.Y)));
            return Z ? *Z : P.Z;
        };
    }

    TFunction<double(const FVector&)> GroundOnLevel(UWorld& World, const MarburgumII::CarLanes::FNetwork& Network, const FString& LanesText)
    {
        bool bFromFile = false;
        const TArray<TOptional<double>> Ground = MarburgumII::WorldLoading::GroundOf(World, MarburgumII::CarLanes::LanesFile, LanesText,
            SurveyPoints(Network), &FindGround, TEXT("car_lanes"), bFromFile);
        return GroundLookup(Network, Ground);
    }

    FMarburgumLaneRoutes Spawn(UWorld& World, const MarburgumII::CarLanes::FNetwork& Network, const TSet<int32>& LaneIds,
        TFunctionRef<double(const FVector&)> GroundZ)
    {
        using namespace MarburgumII::CarLanes;
        FMarburgumLaneRoutes Out;
        for (const int32 Id : LaneIds)
        {
            if (!Network.Lanes.IsValidIndex(Id)) { continue; }
            const FLane& Lane = Network.Lanes[Id];
            if (AMarburgumTrafficRoute* Route = SpawnRoute(World, Lane.Points, Lane.SpeedLimitMps, GroundZ))
            {
                Route->Tags.Add(FName(*FString::Printf(TEXT("CarLane_%d"), Id)));
#if WITH_EDITOR
                Route->SetActorLabel(FString::Printf(TEXT("CarLane_%d"), Id));
#endif
                Out.Lanes.Add(Id, Route);
            }
        }
        for (const int32 Id : LaneIds)
        {
            AMarburgumTrafficRoute* const* From = Out.Lanes.Find(Id);
            if (!From) { continue; }
            for (const int32 ConnectorId : Network.Lanes[Id].Next)
            {
                if (!Network.Connectors.IsValidIndex(ConnectorId)) { continue; }
                const FConnector& Connector = Network.Connectors[ConnectorId];
                AMarburgumTrafficRoute* const* To = Out.Lanes.Find(Connector.To);
                if (!To || !IsComfortable(Connector)) { continue; }
                const double Limit = FMath::Min(Network.Lanes[Id].SpeedLimitMps, Network.Lanes[Connector.To].SpeedLimitMps);
                AMarburgumTrafficRoute* Route = SpawnRoute(World, Connector.Points, Limit, GroundZ);
                if (!Route) { continue; }
                Route->Tags.Add(FName(*FString::Printf(TEXT("CarConnector_%d"), ConnectorId)));
#if WITH_EDITOR
                Route->SetActorLabel(FString::Printf(TEXT("CarConnector_%d"), ConnectorId));
#endif
                Route->Exits.Add(*To);
                Route->Feeder = *From;
                (*From)->Exits.Add(Route);
                Out.Connectors.Add(ConnectorId, Route);
            }
        }
        // Right of way (ADR-106): each connector route knows the spawned connectors it gives way to.
        for (const auto& Pair : Out.Connectors)
        {
            for (const int32 Other : Network.Connectors[Pair.Key].YieldsTo)
            {
                if (AMarburgumTrafficRoute* const* Yield = Out.Connectors.Find(Other)) { Pair.Value->YieldTo.Add(*Yield); }
            }
        }
        // Lights. A signal's JunctionId keys its cycle offset; give each junction its index among the file's junctions
        // in node order, so the same junction keeps the same offset for as long as the file is the same.
        TArray<int64> Junctions;
        for (const FSignal& Signal : Network.Signals) { Junctions.AddUnique(Signal.Junction); }
        Junctions.Sort();
        constexpr double StopBeforeEndCm = 50.0;
        for (const FSignal& Signal : Network.Signals)
        {
            for (const FStop& Stop : Signal.Stops)
            {
                AMarburgumTrafficRoute* const* Route = Out.Lanes.Find(Stop.Lane);
                if (!Route) { continue; }
                AMarburgumTrafficSignal*& Light = Out.Signals.FindOrAdd(Signal.Junction);
                if (!Light)
                {
                    Light = World.SpawnActor<AMarburgumTrafficSignal>(Signal.At, FRotator::ZeroRotator);
                    if (!Light) { continue; }
                    Light->JunctionId = Junctions.IndexOfByKey(Signal.Junction);
                }
                (*Route)->Signal = Light;
                (*Route)->SignalAxis = Stop.Phase == 0 ? EMarburgumSignalAxis::EastWest : EMarburgumSignalAxis::NorthSouth;
                // The file's stop line, but never closer to the lane's end than StopBeforeEndCm: the pilot ignores a line at
                // or past the end of its route.
                const double Length = (*Route)->Lane->GetSplineLength();
                const double Wanted = Stop.StopM > 0.0 ? Stop.StopM * 100.0 : Length;
                (*Route)->StopLineDistance = FMath::Clamp(Wanted, 1.0, FMath::Max(1.0, Length - StopBeforeEndCm));
            }
        }
        return Out;
    }
}
