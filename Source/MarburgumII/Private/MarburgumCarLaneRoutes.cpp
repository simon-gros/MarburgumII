#include "MarburgumCarLaneRoutes.h"

#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "MarburgumTrafficRoute.h"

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
#if WITH_EDITOR
                Route->SetActorLabel(FString::Printf(TEXT("CarConnector_%d"), ConnectorId));
#endif
                Route->Exits.Add(*To);
                (*From)->Exits.Add(Route);
                Out.Connectors.Add(ConnectorId, Route);
            }
        }
        return Out;
    }
}
