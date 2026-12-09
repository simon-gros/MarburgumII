#include "MarburgumCarLanes.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MarburgumII::CarLanes
{
    namespace
    {
        bool ReadPoints(const TSharedPtr<FJsonObject>& Row, TArray<FVector>& Out)
        {
            const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
            if (!Row->TryGetArrayField(TEXT("points"), Points) || Points == nullptr || Points->Num() < 2) { return false; }
            Out.Reserve(Points->Num());
            for (const TSharedPtr<FJsonValue>& Value : *Points)
            {
                const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
                if (!Value.IsValid() || !Value->TryGetArray(Pair) || Pair == nullptr || (Pair->Num() != 2 && Pair->Num() != 3)) { return false; }
                Out.Add(FromPlan((*Pair)[0]->AsNumber(), (*Pair)[1]->AsNumber(), Pair->Num() == 3 ? (*Pair)[2]->AsNumber() : 0.0));
            }
            return true;
        }

        double PolylineLengthM(const TArray<FVector>& Points)
        {
            double Length = 0.0;
            for (int32 I = 1; I < Points.Num(); ++I) { Length += FVector::Dist2D(Points[I - 1], Points[I]); }
            return Length / 100.0;
        }

        int64 ReadId(const TSharedPtr<FJsonObject>& Row, const TCHAR* Field)
        {
            double Value = 0.0;
            Row->TryGetNumberField(Field, Value);
            return static_cast<int64>(Value);
        }
    }

    bool Parse(const FString& Json, FNetwork& OutNetwork, FString& OutError)
    {
        OutNetwork = FNetwork();
        TSharedPtr<FJsonObject> Root;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
        {
            OutError = TEXT("not JSON");
            return false;
        }
        FString FileFormat;
        if (!Root->TryGetStringField(TEXT("format"), FileFormat) || FileFormat != Format)
        {
            OutError = FString::Printf(TEXT("not a car lanes file (format %s)"), Format);
            return false;
        }
        int32 FileVersion = 0;
        if (!Root->TryGetNumberField(TEXT("version"), FileVersion) || FileVersion != Version)
        {
            OutError = FString::Printf(TEXT("car lanes version %d, this build reads %d"), FileVersion, Version);
            return false;
        }
        const TArray<TSharedPtr<FJsonValue>>* Lanes = nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Connectors = nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Signals = nullptr;
        if (!Root->TryGetArrayField(TEXT("lanes"), Lanes) || !Root->TryGetArrayField(TEXT("connectors"), Connectors)
            || !Root->TryGetArrayField(TEXT("signals"), Signals))
        {
            OutError = TEXT("no lanes, connectors or signals");
            return false;
        }
        OutNetwork.Lanes.Reserve(Lanes->Num());
        for (int32 Index = 0; Index < Lanes->Num(); ++Index)
        {
            const TSharedPtr<FJsonObject> Row = (*Lanes)[Index].IsValid() ? (*Lanes)[Index]->AsObject() : nullptr;
            FLane Lane;
            if (!Row.IsValid() || !ReadPoints(Row, Lane.Points))
            {
                OutError = FString::Printf(TEXT("lane %d has no points"), Index);
                return false;
            }
            Lane.Id = static_cast<int32>(ReadId(Row, TEXT("id")));
            Lane.FromNode = ReadId(Row, TEXT("from_node"));
            Lane.ToNode = ReadId(Row, TEXT("to_node"));
            double SpeedKmh = 50.0;
            Row->TryGetNumberField(TEXT("speed_kmh"), SpeedKmh);
            Lane.SpeedLimitMps = SpeedKmh / 3.6;
            Row->TryGetNumberField(TEXT("width_m"), Lane.WidthM);
            Row->TryGetStringField(TEXT("highway"), Lane.Highway);
            Row->TryGetBoolField(TEXT("bridge"), Lane.bBridge);
            Row->TryGetBoolField(TEXT("enters"), Lane.bEnters);
            Row->TryGetBoolField(TEXT("leaves"), Lane.bLeaves);
            Row->TryGetBoolField(TEXT("main_network"), Lane.bMainNetwork);
            Row->TryGetBoolField(TEXT("drivable"), Lane.bDrivable);
            Row->TryGetBoolField(TEXT("folded"), Lane.bFolded);
            Row->TryGetNumberField(TEXT("min_radius_m"), Lane.MinRadiusM);
            double Paved = -1.0;
            if (Row->TryGetNumberField(TEXT("paved_share"), Paved)) { Lane.PavedShare = static_cast<float>(Paved); }
            const TArray<TSharedPtr<FJsonValue>>* Next = nullptr;
            if (Row->TryGetArrayField(TEXT("next"), Next))
            {
                for (const TSharedPtr<FJsonValue>& Value : *Next) { Lane.Next.Add(static_cast<int32>(Value->AsNumber())); }
            }
            Lane.LengthM = PolylineLengthM(Lane.Points);
            OutNetwork.Lanes.Add(MoveTemp(Lane));
        }
        OutNetwork.Connectors.Reserve(Connectors->Num());
        for (int32 Index = 0; Index < Connectors->Num(); ++Index)
        {
            const TSharedPtr<FJsonObject> Row = (*Connectors)[Index].IsValid() ? (*Connectors)[Index]->AsObject() : nullptr;
            FConnector Connector;
            if (!Row.IsValid() || !ReadPoints(Row, Connector.Points))
            {
                OutError = FString::Printf(TEXT("connector %d has no points"), Index);
                return false;
            }
            Connector.Id = static_cast<int32>(ReadId(Row, TEXT("id")));
            Connector.Node = ReadId(Row, TEXT("node"));
            Connector.From = static_cast<int32>(ReadId(Row, TEXT("from")));
            Connector.To = static_cast<int32>(ReadId(Row, TEXT("to")));
            Row->TryGetNumberField(TEXT("min_radius_m"), Connector.MinRadiusM);
            FString Turn;
            Row->TryGetStringField(TEXT("turn"), Turn);
            Connector.Turn = Turn == TEXT("left") ? ETurn::Left : Turn == TEXT("right") ? ETurn::Right : ETurn::Straight;
            Connector.LengthM = PolylineLengthM(Connector.Points);
            const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
            if (Row->TryGetArrayField(TEXT("nodes"), Nodes)) { for (const TSharedPtr<FJsonValue>& N : *Nodes) { Connector.Nodes.Add(static_cast<int64>(N->AsNumber())); } }
            if (Connector.Nodes.IsEmpty()) { Connector.Nodes.Add(Connector.Node); }
            for (const TCHAR* Field : { TEXT("conflicts"), TEXT("yields_to") })
            {
                const TArray<TSharedPtr<FJsonValue>>* Ids = nullptr;
                if (!Row->TryGetArrayField(Field, Ids)) { continue; }
                TArray<int32>& Into = FCString::Strcmp(Field, TEXT("conflicts")) == 0 ? Connector.Conflicts : Connector.YieldsTo;
                for (const TSharedPtr<FJsonValue>& Id : *Ids) { Into.Add(static_cast<int32>(Id->AsNumber())); }
            }
            OutNetwork.Connectors.Add(MoveTemp(Connector));
        }
        for (int32 Index = 0; Index < Signals->Num(); ++Index)
        {
            const TSharedPtr<FJsonObject> Row = (*Signals)[Index].IsValid() ? (*Signals)[Index]->AsObject() : nullptr;
            if (!Row.IsValid())
            {
                OutError = FString::Printf(TEXT("signal %d is not an object"), Index);
                return false;
            }
            FSignal Signal;
            Signal.Node = ReadId(Row, TEXT("node"));
            Signal.Junction = ReadId(Row, TEXT("junction"));
            const TArray<TSharedPtr<FJsonValue>>* At = nullptr;
            if (Row->TryGetArrayField(TEXT("at"), At) && At && At->Num() == 2)
            {
                Signal.At = FromPlan((*At)[0]->AsNumber(), (*At)[1]->AsNumber());
            }
            FString Kind;
            Row->TryGetStringField(TEXT("kind"), Kind);
            Signal.Kind = Kind == TEXT("junction") ? ESignalKind::Junction
                : Kind == TEXT("junction_approach") ? ESignalKind::JunctionApproach : ESignalKind::Crossing;
            const TArray<TSharedPtr<FJsonValue>>* Stops = nullptr;
            if (Row->TryGetArrayField(TEXT("stops"), Stops))
            {
                for (const TSharedPtr<FJsonValue>& Value : *Stops)
                {
                    const TSharedPtr<FJsonObject> Stop = Value.IsValid() ? Value->AsObject() : nullptr;
                    if (!Stop.IsValid()) { continue; }
                    FStop Entry{ static_cast<int32>(ReadId(Stop, TEXT("lane"))), static_cast<uint8>(ReadId(Stop, TEXT("phase"))) };
                    Stop->TryGetNumberField(TEXT("stop_m"), Entry.StopM);
                    Signal.Stops.Add(Entry);
                }
            }
            OutNetwork.Signals.Add(MoveTemp(Signal));
        }
        return true;
    }

    TArray<FString> Problems(const FNetwork& Network)
    {
        TArray<FString> Out;
        const int32 LaneCount = Network.Lanes.Num();
        for (int32 I = 0; I < LaneCount; ++I)
        {
            if (Network.Lanes[I].Id != I) { Out.Add(FString::Printf(TEXT("lane %d has id %d"), I, Network.Lanes[I].Id)); }
        }
        TArray<TArray<int32>> Leaving;
        Leaving.SetNum(LaneCount);
        for (int32 I = 0; I < Network.Connectors.Num(); ++I)
        {
            const FConnector& C = Network.Connectors[I];
            if (C.Id != I) { Out.Add(FString::Printf(TEXT("connector %d has id %d"), I, C.Id)); }
            if (!Network.Lanes.IsValidIndex(C.From) || !Network.Lanes.IsValidIndex(C.To))
            {
                Out.Add(FString::Printf(TEXT("connector %d joins lanes %d and %d, which are not there"), I, C.From, C.To));
                continue;
            }
            Leaving[C.From].Add(I);
            const FLane& From = Network.Lanes[C.From];
            const FLane& To = Network.Lanes[C.To];
            if (From.ToNode != C.Node || To.FromNode != C.Nodes.Last() || From.bFolded || To.bFolded)
            {
                Out.Add(FString::Printf(TEXT("connector %d at node %lld joins lanes that do not meet there"), I, C.Node));
            }
            const double In = FVector::Dist2D(From.Points.Last(), C.Points[0]);
            const double OutGap = FVector::Dist2D(C.Points.Last(), To.Points[0]);
            if (In > SeamToleranceCm || OutGap > SeamToleranceCm)
            {
                Out.Add(FString::Printf(TEXT("connector %d misses its lanes by %.1f / %.1f cm"), I, In, OutGap));
            }
        }
        for (const FConnector& C : Network.Connectors)
        {
            for (const int32 Other : C.YieldsTo)
            {
                if (!C.Conflicts.Contains(Other)) { Out.Add(FString::Printf(TEXT("connector %d yields to %d, which it does not conflict with"), C.Id, Other)); }
                else if (Network.Connectors.IsValidIndex(Other) && Network.Connectors[Other].YieldsTo.Contains(C.Id))
                {
                    Out.Add(FString::Printf(TEXT("connectors %d and %d yield to each other"), C.Id, Other));
                }
            }
        }
        for (int32 I = 0; I < LaneCount; ++I)
        {
            TArray<int32> Listed = Network.Lanes[I].Next;
            Listed.Sort();
            Leaving[I].Sort();
            if (Listed != Leaving[I]) { Out.Add(FString::Printf(TEXT("lane %d's next list does not match its connectors"), I)); }
        }
        for (const FSignal& Signal : Network.Signals)
        {
            for (const FStop& Stop : Signal.Stops)
            {
                // At the light or its junction, or (moved off folded short lanes) ending within 60 m of the light: a light on a
                // chain of several stubs stops the last full lane before them, up to about 40 m short of it in Lent.
                if (!Network.Lanes.IsValidIndex(Stop.Lane)
                    || (Network.Lanes[Stop.Lane].ToNode != Signal.Node && Network.Lanes[Stop.Lane].ToNode != Signal.Junction
                        && FVector::Dist2D(Network.Lanes[Stop.Lane].Points.Last(), Signal.At) > 6000.0))
                {
                    Out.Add(FString::Printf(TEXT("signal at node %lld stops lane %d, which does not end there"), Signal.Node, Stop.Lane));
                }
                else if (Stop.StopM <= 0.0 || Stop.StopM > Network.Lanes[Stop.Lane].LengthM + 0.05)
                {
                    Out.Add(FString::Printf(TEXT("signal at node %lld puts lane %d's stop line at %.2f m, off its %.2f m"), Signal.Node, Stop.Lane, Stop.StopM, Network.Lanes[Stop.Lane].LengthM));
                }
            }
        }
        return Out;
    }

    bool ApplyScreen(const FString& Json, const FString& LanesFingerprint, FNetwork& Network, FString& OutError)
    {
        TSharedPtr<FJsonObject> Root;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
        {
            OutError = TEXT("not JSON");
            return false;
        }
        FString FileFormat, Fingerprint;
        if (!Root->TryGetStringField(TEXT("format"), FileFormat) || FileFormat != TEXT("marburgumii.car_lanes_screen"))
        {
            OutError = TEXT("not a car lanes screen (format marburgumii.car_lanes_screen)");
            return false;
        }
        if (!Root->TryGetStringField(TEXT("lanes_fingerprint"), Fingerprint) || Fingerprint != LanesFingerprint)
        {
            OutError = FString::Printf(TEXT("the screen is for lanes %s, these are %s (scripts/partition-world ground)"), *Fingerprint, *LanesFingerprint);
            return false;
        }
        const TArray<TSharedPtr<FJsonValue>>* Flagged = nullptr;
        if (!Root->TryGetArrayField(TEXT("flagged"), Flagged))
        {
            OutError = TEXT("no flagged lanes");
            return false;
        }
        for (const TSharedPtr<FJsonValue>& Value : *Flagged)
        {
            const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
            double Lane = -1.0;
            if (Row.IsValid() && Row->TryGetNumberField(TEXT("lane"), Lane) && Network.Lanes.IsValidIndex(static_cast<int32>(Lane)))
            {
                Network.Lanes[static_cast<int32>(Lane)].bScreenFailed = true;
            }
        }
        const TArray<TSharedPtr<FJsonValue>>* Connectors = nullptr;
        if (Root->TryGetArrayField(TEXT("flagged_connectors"), Connectors))
        {
            for (const TSharedPtr<FJsonValue>& Value : *Connectors)
            {
                const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
                double Id = -1.0;
                if (Row.IsValid() && Row->TryGetNumberField(TEXT("connector"), Id) && Network.Connectors.IsValidIndex(static_cast<int32>(Id)))
                {
                    Network.Connectors[static_cast<int32>(Id)].bScreenFailed = true;
                }
            }
        }
        return true;
    }

    FChain FindChain(const FNetwork& Network, ETurn Turn, bool bSignalled, bool bBridge)
    {
        TSet<int32> Stopped;
        for (const FSignal& S : Network.Signals)
        {
            if (S.Kind == ESignalKind::Crossing) { continue; }
            for (const FStop& Stop : S.Stops) { Stopped.Add(Stop.Lane); }
        }
        for (const FConnector& C : Network.Connectors)
        {
            if (C.Turn != Turn || !IsComfortable(C) || Stopped.Contains(C.From) != bSignalled) { continue; }
            if (!Network.Lanes.IsValidIndex(C.From) || !Network.Lanes.IsValidIndex(C.To)) { continue; }
            const FLane& From = Network.Lanes[C.From];
            const FLane& To = Network.Lanes[C.To];
            if (!IsSpawnable(From) || !IsSpawnable(To) || (From.bBridge || To.bBridge) != bBridge) { continue; }
            // The Drava bridges' lanes run their whole length, about 290 m.
            if (From.LengthM < 40.0 || From.LengthM > (bBridge ? 400.0 : 150.0) || To.LengthM < (bBridge ? 20.0 : 30.0)) { continue; }
            return { C.From, C.Id, C.To };
        }
        return {};
    }

    bool IsComfortable(const FConnector& Connector)
    {
        // A straight connector has no curvature at all (radius -1 in the file).
        return !Connector.bScreenFailed && Connector.LengthM >= MinRouteLengthM && (Connector.MinRadiusM < 0.0 || Connector.MinRadiusM >= ComfortableRadiusM);
    }

    bool IsSpawnable(const FLane& Lane)
    {
        return Lane.bDrivable && Lane.bMainNetwork && !Lane.bScreenFailed && !Lane.bFolded && Lane.LengthM >= MinRouteLengthM
            && (Lane.MinRadiusM < 0.0 || Lane.MinRadiusM >= ComfortableLaneRadiusM)
            && (Lane.PavedShare < 0.0f || Lane.PavedShare >= OnPavingShare);
    }
}
