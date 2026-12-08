#include "MarburgumEditorMaps.h"
#include "MarburgumWholeLevel.h"
#include "MarburgumCombatContract.h"

#include "AssetCompilingManager.h"
#include "Components/PrimitiveComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogMarburgumLegacyRoadAudit, Log, All);

namespace
{
    constexpr int32 Ambient = 1;
    constexpr int32 Elevated = 2;
    constexpr int32 Roundabout = 4;
    constexpr double LegacyLaneWidthCm = 320.0;
    struct FLegacyRoadEdge { int32 From, To, Lanes, Speed, Way, Flags; };
    struct FLegacyRoadLane { int32 Edge, Lane; FVector Start, End, Forward; };

    bool Row(const TSharedPtr<FJsonValue>& Value, int32 Minimum, const TArray<TSharedPtr<FJsonValue>>*& Out)
    {
        if (!Value->TryGetArray(Out) || Out->Num() < Minimum) { return false; }
        for (int32 I = 0; I < Minimum; ++I)
        {
            double Number;
            if (!(*Out)[I]->TryGetNumber(Number) || !FMath::IsFinite(Number)) { return false; }
        }
        return true;
    }

    // Both straight lanes and curved connectors pass the same surface/body gates.
    const TCHAR* Screen(UWorld& World, TFunctionRef<FVector(double)> Point, TFunctionRef<FVector(double)> Direction,
        int32 Steps, double& FailedAt, FVector& Start, FVector& End)
    {
        FCollisionQueryParams Query(SCENE_QUERY_STAT(MB2LegacyRoadAudit), true);
        Query.bReturnFaceIndex = true;
        const FCollisionObjectQueryParams StaticOnly(ECC_WorldStatic);
        const auto Body = FCollisionShape::MakeBox(FVector(195.0, 86.0, 42.0));
        FVector PreviousBody = FVector::ZeroVector;
        FQuat PreviousFacing = FQuat::Identity;
        FVector PreviousPoint = Point(0);
        FailedAt = 0.0;
        double PreviousZ[2] = {};
        for (int32 I = 0; I <= Steps; ++I)
        {
            const double T = double(I) / Steps;
            const FVector Center = Point(T);
            const FVector Forward = Direction(T).GetSafeNormal2D();
            if (Forward.IsNearlyZero()) { return TEXT("degenerate_curve"); }
            const FVector Right(-Forward.Y, Forward.X, 0.0);
            const FQuat Facing = Forward.Rotation().Quaternion();
            FailedAt += FVector::Dist2D(PreviousPoint, Center);
            PreviousPoint = Center;
            double Z[2];
            for (int32 Side = 0; Side < 2; ++Side)
            {
                const FVector Track = Center + Right * (Side ? 68.0 : -68.0);
                FHitResult Hit;
                if (!World.LineTraceSingleByObjectType(Hit, FVector(Track.X, Track.Y, 10000),
                    FVector(Track.X, Track.Y, -1500), StaticOnly, Query)) { return TEXT("no_ground"); }
                const auto* Component = Hit.GetComponent();
                int32 Section = 0;
                const auto* Surface = Component ? Component->GetMaterialFromCollisionFaceIndex(Hit.FaceIndex, Section) : nullptr;
                if (!Surface || !Surface->GetName().Equals(TEXT("MI_LentAsphalt"))) { return TEXT("not_asphalt"); }
                Z[Side] = Hit.ImpactPoint.Z;
                if (Hit.ImpactNormal.Z < 0.94) { return TEXT("slope"); }
                if (I && FMath::Abs(Z[Side] - PreviousZ[Side]) > 12.0) { return TEXT("tire_step"); }
                PreviousZ[Side] = Z[Side];
            }
            if (FMath::Abs(Z[0] - Z[1]) > 16.0) { return TEXT("cross_slope"); }
            const FVector Ground(Center.X, Center.Y, (Z[0] + Z[1]) * 0.5);
            const FVector BodyCenter = Ground + FVector(0, 0, 82.0);
            if (World.OverlapAnyTestByObjectType(BodyCenter, Facing, StaticOnly, Body, Query) ||
                (I && (World.SweepTestByObjectType(PreviousBody, BodyCenter, Facing, StaticOnly, Body, Query) ||
                    (!PreviousFacing.Equals(Facing, 1.e-5) && World.SweepTestByObjectType(PreviousBody, BodyCenter, PreviousFacing, StaticOnly, Body, Query)))))
            {
                return TEXT("body_clearance");
            }
            PreviousBody = BodyCenter;
            PreviousFacing = Facing;
            if (!I) { Start.Z = Ground.Z; }
            if (I == Steps) { End.Z = Ground.Z; }
        }
        return nullptr;
    }
    const TCHAR* ScreenConnector(UWorld& World, const FLegacyRoadLane& In, const FLegacyRoadLane& Out,
        double Trim, double HandleFactor, double& Station, double& Radius, FVector& P0, FVector& P3)
    {
        P0 = (In.End - Trim * In.Forward) * FVector(1, 1, 0);
        P3 = (Out.Start + Trim * Out.Forward) * FVector(1, 1, 0);
        const FVector P1 = P0 + Trim * HandleFactor * In.Forward;
        const FVector P2 = P3 - Trim * HandleFactor * Out.Forward;
        const FVector A = P1 - P0, B = P2 - P1, C = P3 - P2;
        const auto Point = [=](double T) { const double S = 1 - T; return P0 * (S*S*S) + P1 * (3*S*S*T) + P2 * (3*S*T*T) + P3 * (T*T*T); };
        const auto Velocity = [=](double T) { const double S = 1 - T; return 3 * (A * (S*S) + 2 * B * S*T + C * (T*T)); };
        // Bound parametric sampling using the maximum derivative magnitude.
        const double MaxDerivative = 3 * FMath::Max3(A.Size2D(), B.Size2D(), C.Size2D());
        const int32 Steps = FMath::Max(32, FMath::CeilToInt(MaxDerivative / 25.0));
        Radius = TNumericLimits<double>::Max();
        for (int32 I = 0; I <= Steps; ++I)
        {
            const double T = double(I) / Steps;
            const FVector V = Velocity(T);
            const double Speed = V.Size2D();
            if (Speed < 1 || FVector::DotProduct(V, P3 - P0) <= 0) { return TEXT("degenerate_curve"); }
            const FVector Accel = 6 * ((1 - T) * (B - A) + T * (C - B));
            const double Cross = FMath::Abs(FVector::CrossProduct(V, Accel).Z);
            if (Cross > 1.e-6) { Radius = FMath::Min(Radius, Speed * Speed * Speed / Cross); }
        }
        // Conservative low-speed Golf proxy, not a proof of dynamically tracking the turn.
        if (Radius < 500.0) { return TEXT("turn_radius"); }
        return Screen(World, Point, Velocity, Steps, Station, P0, P3);
    }
}

bool AuditMarburgumLegacyRoads(const FString& Path, double HalfExtentM, bool bBranches, bool bSignals, bool bCurvedSignals, bool bFixtureCrossings)
{
    FString Text;
    TSharedPtr<FJsonObject> Root;
    const TSharedPtr<FJsonObject>* Car = nullptr;
    const TArray<TSharedPtr<FJsonValue>> *Nodes = nullptr, *Edges = nullptr, *Ways = nullptr;
    if (!FMath::IsFinite(HalfExtentM) || HalfExtentM < 20.0 || HalfExtentM > 1280.0 ||
        !FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) ||
        !Root || Root->GetIntegerField(TEXT("schema_version")) != 1 ||
        !Root->TryGetObjectField(TEXT("car"), Car) || !(*Car)->TryGetArrayField(TEXT("nodes"), Nodes) ||
        !(*Car)->TryGetArrayField(TEXT("edges"), Edges) || !(*Car)->TryGetArrayField(TEXT("ways"), Ways))
    {
        UE_LOG(LogMarburgumLegacyRoadAudit, Error, TEXT("MB2ROAD invalid graph or extent"));
        return false;
    }
    TArray<FVector> Locations;
    TBitArray<> Signals(false, Nodes->Num());
    TBitArray<> FixtureNodes(false, Nodes->Num());
    for (const auto& Value : *Nodes)
    {
        const TArray<TSharedPtr<FJsonValue>>* Fields;
        if (!Row(Value, 4, Fields)) { return false; }
        const double Godot[3] = {(*Fields)[0]->AsNumber(), 0.0, (*Fields)[1]->AsNumber()};
        const int32 Flags = static_cast<int32>((*Fields)[2]->AsNumber());
        Signals[Locations.Num()] = (Flags & 2) != 0;
        FixtureNodes[Locations.Num()] = (Flags & 3) == 1;
        Locations.Add(MarburgumII::Combat::GodotPositionToUnreal(Godot));
    }
    const TBitArray<>& SurveyNodes = bFixtureCrossings ? FixtureNodes : Signals;
    if (bFixtureCrossings)
    {
        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD fixture_crossing_mode original_signal=0 saved=0"));
    }
    TArray<FLegacyRoadEdge> Graph;
    TSet<FIntPoint> Directed;
    for (const auto& Value : *Edges)
    {
        const TArray<TSharedPtr<FJsonValue>>* Fields;
        if (!Row(Value, 8, Fields)) { return false; }
        const auto Int = [Fields](int32 I) { return static_cast<int32>((*Fields)[I]->AsNumber()); };
        const FLegacyRoadEdge Edge{Int(0), Int(1), Int(2), Int(3), Int(5), Int(7)};
        if (!Locations.IsValidIndex(Edge.From) || !Locations.IsValidIndex(Edge.To) || !Ways->IsValidIndex(Edge.Way) ||
            Edge.Lanes < 1 || Edge.Lanes > 32 || Edge.Speed < 1) { return false; }
        Graph.Add(Edge);
        Directed.Add(FIntPoint(Edge.From, Edge.To));
    }
    FMarburgumWholeLevel Level(MarburgumEditorMaps::Lent);
    UWorld* World = Level.GetWorld();
    if (!World) { return false; }
    World->UpdateWorldComponents(true, false);
    FAssetCompilingManager::Get().FinishAllCompilation();
    const double Bound = HalfExtentM * 100.0;
    const auto Inside = [Bound](const FVector& P) { return FMath::Abs(P.X) <= Bound && FMath::Abs(P.Y) <= Bound; };
    int32 WindowEdges = 0, Skipped = 0, TooShort = 0, Screened = 0;
    TArray<FLegacyRoadLane> Clear;
    TArray<FLegacyRoadLane> SignalLanes;
    TMultiMap<int32, int32> ClearFrom;
    TMap<FString, int32> Rejected;
    for (int32 Index = 0; Index < Graph.Num(); ++Index)
    {
        const FLegacyRoadEdge& Edge = Graph[Index];
        const FVector A = Locations[Edge.From], B = Locations[Edge.To];
        if (!Inside(A) || !Inside(B)) { continue; }
        ++WindowEdges;
        if (!(Edge.Flags & Ambient) || (Edge.Flags & (Elevated | Roundabout))) { ++Skipped; continue; }
        if (FVector::DistSquared2D(A, B) < FMath::Square(400.0)) { ++TooShort; continue; }
        const FVector Forward = (B - A).GetSafeNormal2D();
        const FVector Right(-Forward.Y, Forward.X, 0.0);
        const bool bOneWay = !Directed.Contains(FIntPoint(Edge.To, Edge.From));
        for (int32 LaneIndex = 0; LaneIndex < Edge.Lanes; ++LaneIndex)
        {
            const FVector Offset = Right * LegacyLaneWidthCm * (LaneIndex + 0.5 - (bOneWay ? Edge.Lanes * 0.5 : 0.0));
            FLegacyRoadLane Lane{Index, LaneIndex, A + Offset, B + Offset, Forward};
            if (bCurvedSignals && (SurveyNodes[Edge.From] || SurveyNodes[Edge.To])) { SignalLanes.Add(Lane); }
            ++Screened;
            double Station = 0;
            const FVector Start = Lane.Start, End = Lane.End;
            const TCHAR* Reason = Screen(*World, [&](double T) { return FMath::Lerp(Start, End, T); },
                [&](double) { return Forward; }, FMath::CeilToInt(FVector::Dist2D(Start, End) / 50.0), Station, Lane.Start, Lane.End);
            if (Reason) { ++Rejected.FindOrAdd(Reason); }
            else { ClearFrom.Add(Edge.From, Clear.Add(Lane)); }
            UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD edge=%d from=%d to=%d way=%s lane=%d kph=%d result=%s station_cm=%.1f from_cm=%s to_cm=%s"),
                Index, Edge.From, Edge.To, *(*Ways)[Edge.Way]->AsString(), LaneIndex, Edge.Speed,
                Reason ? Reason : TEXT("clear"), Station, *Lane.Start.ToCompactString(), *Lane.End.ToCompactString());
        }
    }
    int32 JoinCandidates = 0;
    for (const FLegacyRoadLane& Incoming : Clear)
    {
        const FLegacyRoadEdge& Edge = Graph[Incoming.Edge];
        for (auto It = ClearFrom.CreateConstKeyIterator(Edge.To); It; ++It)
        {
            const FLegacyRoadLane& Next = Clear[It.Value()];
            if (Graph[Next.Edge].To == Edge.From || FVector::DistSquared(Incoming.End, Next.Start) > FMath::Square(25.0) ||
                FVector::DotProduct(Incoming.Forward, Next.Forward) < 0.94) { continue; }
            ++JoinCandidates;
            UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD candidate_join from_edge=%d from_lane=%d to_edge=%d to_lane=%d"),
                Incoming.Edge, Incoming.Lane, Next.Edge, Next.Lane);
        }
    }
    if (bSignals || bFixtureCrossings)
    {
        struct FThrough
        {
            int32 InEdge, InLane, OutEdge, OutLane;
            FVector Start, End, Forward;
            bool bEastWest;
            const TCHAR* Rejection;
        };
        TMultiMap<int32, int32> ClearTo;
        for (int32 I = 0; I < Clear.Num(); ++I)
        {
            const int32 Node = Graph[Clear[I].Edge].To;
            if (SurveyNodes[Node]) { ClearTo.Add(Node, I); }
        }
        int32 SignalNodes = 0, Tested = 0, ClearPaths = 0, BothAxes = 0, Pairs = 0, PairedNodes = 0;
        for (int32 Node = 0; Node < Locations.Num(); ++Node)
        {
            if (!SurveyNodes[Node] || !Inside(Locations[Node])) { continue; }
            ++SignalNodes;
            TArray<FThrough> Paths;
            for (auto InIt = ClearTo.CreateConstKeyIterator(Node); InIt; ++InIt)
            {
                const auto& In = Clear[InIt.Value()];
                for (auto OutIt = ClearFrom.CreateConstKeyIterator(Node); OutIt; ++OutIt)
                {
                    const auto& Out = Clear[OutIt.Value()];
                    if (FVector::Dist2D(In.End, Out.Start) > 25.0 || FVector::DotProduct(In.Forward, Out.Forward) < .985) { continue; }
                    const FVector Start = In.Start, End = Out.End;
                    const FVector Forward = (End - Start).GetSafeNormal2D();
                    // A straight fixture must stay within 25 cm of both screened lane centerlines at the seam.
                    if (FMath::Abs(FVector::CrossProduct(In.End - Start, Forward).Z) > 25.0 ||
                        FMath::Abs(FVector::CrossProduct(Out.Start - Start, Forward).Z) > 25.0 ||
                        FVector::Dist2D(Start, In.End) < 1000.0 || FVector::Dist2D(Out.Start, End) < 400.0) { continue; }
                    FThrough Through{In.Edge, In.Lane, Out.Edge, Out.Lane, Start, End, Forward,
                        FMath::Abs(In.Forward.Y) >= FMath::Abs(In.Forward.X), nullptr};
                    double Station = 0;
                    ++Tested;
                    Through.Rejection = Screen(*World, [=](double T) { return FMath::Lerp(Start, End, T); },
                        [=](double) { return Forward; }, FMath::CeilToInt(FVector::Dist2D(Start, End) / 25.0),
                        Station, Through.Start, Through.End);
                    if (!Through.Rejection) { ++ClearPaths; Paths.Add(Through); }
                    UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD signal_path node=%d axis=%s in=%d/%d out=%d/%d result=%s station_cm=%.1f start=%s end=%s"),
                        Node, Through.bEastWest ? TEXT("EW") : TEXT("NS"), Through.InEdge, Through.InLane, Through.OutEdge, Through.OutLane,
                        Through.Rejection ? Through.Rejection : TEXT("clear"), Station, *Through.Start.ToCompactString(), *Through.End.ToCompactString());
                }
            }
            if (Paths.ContainsByPredicate([](const FThrough& P) { return P.bEastWest; }) &&
                Paths.ContainsByPredicate([](const FThrough& P) { return !P.bEastWest; })) { ++BothAxes; }
            bool bPaired = false;
            for (const auto& EW : Paths)
            {
                if (!EW.bEastWest) { continue; }
                for (const auto& NS : Paths)
                {
                    if (NS.bEastWest) { continue; }
                    const double Denom = FVector::CrossProduct(EW.Forward, NS.Forward).Z;
                    if (FMath::Abs(Denom) < .85) { continue; }
                    const FVector Delta = NS.Start - EW.Start;
                    const double EStation = FVector::CrossProduct(Delta, NS.Forward).Z / Denom;
                    const double NStation = FVector::CrossProduct(Delta, EW.Forward).Z / Denom;
                    if (EStation < 1400 || NStation < 1400 || FVector::Dist2D(EW.Start, EW.End) - EStation < 750 ||
                        FVector::Dist2D(NS.Start, NS.End) - NStation < 750) { continue; }
                    const FVector Crossing = EW.Start + EStation * EW.Forward;
                    if (FVector::Dist2D(Crossing, Locations[Node]) > 650) { continue; }
                    ++Pairs;
                    bPaired = true;
                    UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD signal_pair node=%d ew=%d/%d>%d/%d ns=%d/%d>%d/%d ew_start=%s ew_end=%s ns_start=%s ns_end=%s conflict_xy=%s ew_conflict_cm=%.1f ns_conflict_cm=%.1f"),
                        Node, EW.InEdge, EW.InLane, EW.OutEdge, EW.OutLane, NS.InEdge, NS.InLane, NS.OutEdge, NS.OutLane,
                        *EW.Start.ToCompactString(), *EW.End.ToCompactString(), *NS.Start.ToCompactString(), *NS.End.ToCompactString(),
                        *FVector2D(Crossing).ToString(), EStation, NStation);
                }
            }
            if (bPaired) { ++PairedNodes; }
        }
        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD signal_summary nodes=%d tested_paths=%d clear_paths=%d both_axes_nodes=%d pairs=%d paired_nodes=%d saved=0"),
            SignalNodes, Tested, ClearPaths, BothAxes, Pairs, PairedNodes);
    }
    if (bCurvedSignals)
    {
        struct FPath
        {
            int32 Node, In, Out;
            bool bEastWest;
            FVector P0, P1, P2, P3;
            FVector Start, End;
            double Length = 0;
            TArray<FVector> Samples;
            TArray<double> Stations;
        };
        TMultiMap<int32, int32> From, To;
        TMap<FString, int32> Outcomes;
        TArray<FPath> Paths;
        int32 Tried = 0;
        for (int32 I = 0; I < SignalLanes.Num(); ++I)
        {
            const auto& Edge = Graph[SignalLanes[I].Edge];
            if (SurveyNodes[Edge.From]) { From.Add(Edge.From, I); }
            if (SurveyNodes[Edge.To]) { To.Add(Edge.To, I); }
        }
        for (int32 Node = 0; Node < Locations.Num(); ++Node)
        {
            if (!SurveyNodes[Node]) { continue; }
            for (auto InIt = To.CreateConstKeyIterator(Node); InIt; ++InIt)
            {
                for (auto OutIt = From.CreateConstKeyIterator(Node); OutIt; ++OutIt)
                {
                    const auto& In = SignalLanes[InIt.Value()];
                    const auto& Out = SignalLanes[OutIt.Value()];
                    if (Graph[In.Edge].From == Graph[Out.Edge].To || FVector::DotProduct(In.Forward, Out.Forward) < .5) { continue; }
                    const double InLength = FMath::Min(FVector::Dist2D(In.Start, In.End), 3500.0);
                    const double OutLength = FMath::Min(FVector::Dist2D(Out.Start, Out.End), 2500.0);
                    if (InLength < 1000 || OutLength < 500) { continue; }
                    for (const double Trim : {300.0, 500.0, 700.0})
                    {
                        if (InLength < Trim + 300 || OutLength < Trim + 200) { continue; }
                        FPath Candidate{Node, InIt.Value(), OutIt.Value(), FMath::Abs(In.Forward.Y) >= FMath::Abs(In.Forward.X)};
                        Candidate.Start = In.End - InLength * In.Forward;
                        Candidate.End = Out.Start + OutLength * Out.Forward;
                        Candidate.P0 = In.End - Trim * In.Forward;
                        Candidate.P3 = Out.Start + Trim * Out.Forward;
                        Candidate.P1 = Candidate.P0 + .65 * Trim * In.Forward;
                        Candidate.P2 = Candidate.P3 - .65 * Trim * Out.Forward;
                        const FVector A = Candidate.P1 - Candidate.P0, B = Candidate.P2 - Candidate.P1, C = Candidate.P3 - Candidate.P2;
                        const auto Sample = [&](double T)
                        {
                            if (T <= 1) { return FMath::Lerp(Candidate.Start, Candidate.P0, T); }
                            if (T >= 2) { return FMath::Lerp(Candidate.P3, Candidate.End, T - 2); }
                            const double Q = T - 1, S = 1 - Q;
                            return Candidate.P0 * (S*S*S) + Candidate.P1 * (3*S*S*Q) + Candidate.P2 * (3*S*Q*Q) + Candidate.P3 * (Q*Q*Q);
                        };
                        const auto Derivative = [&](double Q)
                        {
                            const double S = 1 - Q;
                            return 3 * (A * (S*S) + 2 * B * S*Q + C * (Q*Q));
                        };
                        const auto Direction = [&](double T)
                        {
                            return T <= 1 ? In.Forward : T >= 2 ? Out.Forward : Derivative(T - 1);
                        };
                        const int32 Steps = FMath::Max(32, FMath::CeilToInt(FMath::Max3(InLength - Trim, OutLength - Trim,
                            3 * FMath::Max3(A.Size2D(), B.Size2D(), C.Size2D())) / 25.0));
                        ++Tried;
                        bool bRadiusOK = true;
                        for (int32 K = 0; K <= Steps; ++K)
                        {
                            const double Q = double(K) / Steps;
                            const FVector V = Derivative(Q);
                            const double Speed = V.Size2D();
                            const FVector Accel = 6 * ((1 - Q) * (B - A) + Q * (C - B));
                            if (Speed < 1 || FVector::DotProduct(V, Candidate.P3 - Candidate.P0) <= 0 ||
                                Speed * Speed * Speed < 500 * FMath::Abs(FVector::CrossProduct(V, Accel).Z)) { bRadiusOK = false; break; }
                        }
                        if (!bRadiusOK) { ++Outcomes.FindOrAdd(TEXT("turn_radius_or_reverse")); continue; }
                        // Screen the exact straight/cubic/straight path continuously, including both seams.
                        FVector GroundStart, GroundEnd;
                        const TCHAR* Rejection = Screen(*World, [&](double T) { return Sample(T * 3); },
                            [&](double T) { return Direction(T * 3); }, Steps * 3, Candidate.Length, GroundStart, GroundEnd);
                        if (Rejection) { ++Outcomes.FindOrAdd(Rejection); continue; }
                        Candidate.Samples.Reserve(Steps * 3 + 1);
                        Candidate.Stations.Reserve(Steps * 3 + 1);
                        double Station = 0;
                        for (int32 K = 0; K <= Steps * 3; ++K)
                        {
                            const FVector Point = Sample(double(K) / Steps);
                            if (K) { Station += FVector::Dist2D(Point, Candidate.Samples.Last()); }
                            Candidate.Samples.Add(Point);
                            Candidate.Stations.Add(Station);
                        }
                        Candidate.Start = GroundStart;
                        Candidate.End = GroundEnd;
                        Paths.Add(MoveTemp(Candidate));
                    }
                }
            }
        }
        int32 Pairs = 0, SplitPairs = 0, SameNodeCandidates = 0, SplitNodeCandidates = 0;
        TSet<FIntPoint> Junctions, DistinctPaths, CandidateNodes;
        for (const auto& EW : Paths)
        {
            DistinctPaths.Add(FIntPoint(EW.In, EW.Out));
            if (!EW.bEastWest) { continue; }
            for (const auto& NS : Paths)
            {
                if (NS.bEastWest) { continue; }
                const bool bSplit = EW.Node != NS.Node;
                if (bSplit && (bFixtureCrossings || FVector::Dist2D(Locations[EW.Node], Locations[NS.Node]) > 2000 ||
                    (!Directed.Contains(FIntPoint(EW.Node, NS.Node)) && !Directed.Contains(FIntPoint(NS.Node, EW.Node))))) { continue; }
                const FIntPoint NodesKey(FMath::Min(EW.Node, NS.Node), FMath::Max(EW.Node, NS.Node));
                if (!CandidateNodes.Contains(NodesKey))
                {
                    CandidateNodes.Add(NodesKey);
                    if (bSplit) { ++SplitNodeCandidates; }
                    else { ++SameNodeCandidates; }
                }
                bool bFound = false;
                for (int32 I = 1; I < EW.Samples.Num() && !bFound; ++I)
                {
                    if (EW.Stations[I] < 1400 || EW.Length - EW.Stations[I-1] < 750) { continue; }
                    const FVector A = EW.Samples[I] - EW.Samples[I-1];
                    for (int32 J = 1; J < NS.Samples.Num(); ++J)
                    {
                        if (NS.Stations[J] < 1400 || NS.Length - NS.Stations[J-1] < 750) { continue; }
                        const FVector B = NS.Samples[J] - NS.Samples[J-1];
                        const double Denom = FVector::CrossProduct(A, B).Z;
                        if (FMath::Abs(Denom) < FMath::Max(1.e-6, .85 * A.Size2D() * B.Size2D())) { continue; }
                        const FVector Delta = NS.Samples[J-1] - EW.Samples[I-1];
                        const double T = FVector::CrossProduct(Delta, B).Z / Denom;
                        const double U = FVector::CrossProduct(Delta, A).Z / Denom;
                        if (T < 0 || T > 1 || U < 0 || U > 1) { continue; }
                        const double EStation = FMath::Lerp(EW.Stations[I-1], EW.Stations[I], T);
                        const double NStation = FMath::Lerp(NS.Stations[J-1], NS.Stations[J], U);
                        if (EStation < 1400 || NStation < 1400 || EW.Length - EStation < 750 || NS.Length - NStation < 750) { continue; }
                        const FVector Crossing = EW.Samples[I-1] + T * A;
                        if (FVector::Dist2D(Crossing, Locations[EW.Node]) > 650 || FVector::Dist2D(Crossing, Locations[NS.Node]) > 650) { continue; }
                        ++Pairs;
                        SplitPairs += bSplit ? 1 : 0;
                        Junctions.Add(NodesKey);
                        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD curved_signal_pair ew_node=%d ns_node=%d conflict=%s ew_station_cm=%.1f ns_station_cm=%.1f"),
                            EW.Node, NS.Node, *FVector2D(Crossing).ToString(), EStation, NStation);
                        for (const FPath* Leg : {&EW, &NS})
                        {
                            const auto& In = SignalLanes[Leg->In];
                            const auto& Out = SignalLanes[Leg->Out];
                            UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD curved_signal_leg axis=%s in=%d/%d out=%d/%d start=%s p0=%s p1=%s p2=%s p3=%s end=%s length_cm=%.1f"),
                                Leg->bEastWest ? TEXT("EW") : TEXT("NS"), In.Edge, In.Lane, Out.Edge, Out.Lane, *Leg->Start.ToCompactString(),
                                *Leg->P0.ToCompactString(), *Leg->P1.ToCompactString(), *Leg->P2.ToCompactString(), *Leg->P3.ToCompactString(),
                                *Leg->End.ToCompactString(), Leg->Length);
                        }
                        bFound = true;
                        break;
                    }
                }
            }
        }
        Outcomes.KeySort(TLess<FString>());
        for (const auto& Out : Outcomes)
        {
            UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD curved_signal_reject reason=%s count=%d"), *Out.Key, Out.Value);
        }
        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD curved_signal_summary tested=%d clear_shapes=%d clear_paths=%d same_node_candidates=%d split_node_candidates=%d pairs=%d split_pairs=%d junctions=%d saved=0"),
            Tried, Paths.Num(), DistinctPaths.Num(), SameNodeCandidates, SplitNodeCandidates, Pairs, SplitPairs, Junctions.Num());
    }
    if (bBranches)
    {
        int32 Tested = 0, Passed = 0, SharedApproaches = 0;
        TSet<int32> BranchNodes;
        TMap<FString, int32> Outcomes;
        for (const auto& In : Clear)
        {
            const auto& InEdge = Graph[In.Edge];
            TArray<int32, TInlineAllocator<8>> Choices;
            TSet<int32> Destinations;
            for (auto It = ClearFrom.CreateConstKeyIterator(InEdge.To); It; ++It)
            {
                const auto& To = Clear[It.Value()];
                const int32 Dest = Graph[To.Edge].To;
                if (Dest == InEdge.From || FVector::DotProduct(In.Forward, To.Forward) < -0.5) { continue; }
                Destinations.Add(Dest);
                Choices.Add(It.Value());
            }
            if (Destinations.Num() < 2) { continue; }
            for (const double Trim : {500.0, 700.0, 900.0, 1200.0})
            {
                if (FVector::Dist2D(In.Start, In.End) < Trim + 400.0) { continue; }
                TSet<int32> ClearDestinations;
                for (const int32 Index : Choices)
                {
                    const auto& To = Clear[Index];
                    if (FVector::Dist2D(To.Start, To.End) < Trim + 400.0) { continue; }
                    const auto& ToEdge = Graph[To.Edge];
                    for (const double Handle : {0.50, 0.65, 0.80})
                    {
                        FVector Start, End;
                        double Station = 0.0, Radius = 0.0;
                        const TCHAR* Reason = ScreenConnector(*World, In, To, Trim, Handle, Station, Radius, Start, End);
                        ++Tested;
                        ++Outcomes.FindOrAdd(Reason ? Reason : TEXT("clear"));
                        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD branch_candidate node=%d from_edge=%d from_lane=%d to_edge=%d to_lane=%d trim_cm=%.0f handle=%.2f result=%s station_cm=%.1f radius_cm=%.1f start=%s end=%s"),
                            InEdge.To, In.Edge, In.Lane, To.Edge, To.Lane, Trim, Handle, Reason ? Reason : TEXT("clear"), Station,
                            FMath::Min(Radius, 99999.0), *Start.ToCompactString(), *End.ToCompactString());
                        if (Reason) { continue; }
                        ++Passed;
                        ClearDestinations.Add(ToEdge.To);
                        break; // First screened connector for this outgoing lane and common cutback.
                    }
                }
                if (ClearDestinations.Num() >= 2)
                {
                    ++SharedApproaches;
                    BranchNodes.Add(InEdge.To);
                    UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD branch_approach node=%d edge=%d lane=%d trim_cm=%.0f distinct_exits=%d"),
                        InEdge.To, In.Edge, In.Lane, Trim, ClearDestinations.Num());
                    break;
                }
            }
        }
        for (const auto& Entry : Outcomes)
        {
            UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD branch_outcome=%s trials=%d"), *Entry.Key, Entry.Value);
        }
        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD branch_summary tested=%d clear=%d shared_approaches=%d distinct_nodes=%d saved=0"),
            Tested, Passed, SharedApproaches, BranchNodes.Num());
    }
    for (const auto& Entry : Rejected)
    {
        UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD rejection=%s count=%d"), *Entry.Key, Entry.Value);
    }
    UE_LOG(LogMarburgumLegacyRoadAudit, Display, TEXT("MB2ROAD summary half_extent_m=%.1f graph_edges=%d window_edges=%d skipped_flags=%d short_edges=%d screened_lanes=%d clear_lanes=%d candidate_joins=%d saved=0"),
        HalfExtentM, Graph.Num(), WindowEdges, Skipped, TooShort, Screened, Clear.Num(), JoinCandidates);
    return Screened > 0;
}
