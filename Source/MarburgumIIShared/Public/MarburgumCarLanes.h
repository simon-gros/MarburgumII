#pragma once

#include "CoreMinimal.h"

/**
 * The car lane network the traffic pilot drives (ADR-101, ADR-102).
 *
 * tools/lent-ground car-lanes builds it from the paving's own OpenStreetMap extract into
 * Content/Marburgum/Traffic/lent_car_lanes.json: one-way lanes (right-hand traffic) between junctions, cubic connectors
 * through each junction, and the signals that stop them. The file is in plan metres (x east, y south of the middle of
 * Stari most, z up from the Drava when the file has heights); everything here is in Unreal centimetres (X north, Y
 * east), converted once on load. A point's height is the surveyed walkable top; the game grounds it on the level near
 * there, a bridge lane on its deck (MarburgumCarLaneRoutes, ADR-104).
 *
 * Pure and engine-neutral apart from the JSON reader.
 */
namespace MarburgumII::CarLanes
{
    /** Relative to the project's Content directory. */
    inline constexpr const TCHAR* LanesFile = TEXT("Marburgum/Traffic/lent_car_lanes.json");
    /** The in-level screen of the lanes, written by MarburgumPartitionLevel -Ground (ADR-104). */
    inline constexpr const TCHAR* ScreenFile = TEXT("Marburgum/Traffic/lent_car_lanes_screen.json");
    inline constexpr const TCHAR* Format = TEXT("marburgumii.car_lanes");
    inline constexpr int32 Version = 1;

    /** A lane is on the paving at this share of its samples (the generator's rule). */
    inline constexpr float OnPavingShare = 0.95f;
    /** A connector at least this tight is comfortable for a car (the generator's rule, audit A-06). */
    inline constexpr double ComfortableRadiusM = 5.0;
    /**
     * A lane tighter than this is not driven by traffic (ADR-107): the pilot aims 4-10 m ahead and cuts a 6 m bend by over
     * a metre, onto the kerb. A connector is a short, slow turn and keeps ComfortableRadiusM.
     */
    inline constexpr double ComfortableLaneRadiusM = 8.0;
    /** The traffic pilot joins only routes this long (AMarburgumTrafficRoute::CanJoin). */
    inline constexpr double MinRouteLengthM = 4.0;
    /** A lane end and the connector leaving it meet within this (centimetres). */
    inline constexpr double SeamToleranceCm = 5.0;

    enum class ETurn : uint8 { Straight, Left, Right };
    enum class ESignalKind : uint8 { Junction, JunctionApproach, Crossing };

    struct FLane
    {
        int32 Id = INDEX_NONE;
        int64 FromNode = 0;
        int64 ToNode = 0;
        /** Unreal centimetres, in driving order; Z the surveyed top (0 in a file without heights). */
        TArray<FVector> Points;
        double SpeedLimitMps = 50.0 / 3.6;
        double WidthM = 3.0;
        double LengthM = 0.0;
        FString Highway;
        bool bBridge = false;
        bool bEnters = false;
        bool bLeaves = false;
        bool bMainNetwork = false;
        bool bDrivable = false;
        /** Share of the lane on the paving; negative when the file was built without the paving check. */
        float PavedShare = -1.0f;
        /** Connectors leaving the lane's end. */
        TArray<int32> Next;
        /** The in-level screen found a kerb-sized step, a steep grade or cross slope, or no ground on it (ApplyScreen). */
        bool bScreenFailed = false;
        /** Too short for the pilot to join, and folded into the connectors through it (ADR-107): never a route. */
        bool bFolded = false;
        /** Its tightest radius along it, metres; negative for a straight lane. */
        double MinRadiusM = -1.0;
    };

    struct FConnector
    {
        int32 Id = INDEX_NONE;
        int64 Node = 0;
        int32 From = INDEX_NONE;
        int32 To = INDEX_NONE;
        ETurn Turn = ETurn::Straight;
        double MinRadiusM = -1.0;
        TArray<FVector> Points;
        double LengthM = 0.0;
        /** The junction nodes it passes, in order: more than one where it was folded through a short lane. */
        TArray<int64> Nodes;
        /** Connectors through the same junction whose path crosses this one's or joins the same lane. */
        TArray<int32> Conflicts;
        /** Those of them this one gives way to (ADR-106). */
        TArray<int32> YieldsTo;
        /** The in-level screen found something standing in it (ApplyScreen, ADR-107). */
        bool bScreenFailed = false;
    };

    struct FStop
    {
        int32 Lane = INDEX_NONE;
        uint8 Phase = 0;
        /** Where the stop line is along the lane, metres from its start: its end at a junction, before the light on an approach. */
        double StopM = -1.0;
    };

    struct FSignal
    {
        int64 Node = 0;
        FVector At = FVector::ZeroVector;
        ESignalKind Kind = ESignalKind::Crossing;
        int64 Junction = 0;
        TArray<FStop> Stops;
    };

    struct FNetwork
    {
        TArray<FLane> Lanes;
        TArray<FConnector> Connectors;
        TArray<FSignal> Signals;
    };

    /** Plan metres (x east, y south, z up from the Drava) to Unreal centimetres (X north, Y east). */
    inline FVector FromPlan(double East, double South, double Up = 0.0)
    {
        return FVector(-South * 100.0, East * 100.0, Up * 100.0);
    }

    /** Reads the lanes file. False with OutError when it is not one. */
    MARBURGUMIISHARED_API bool Parse(const FString& Json, FNetwork& OutNetwork, FString& OutError);

    /**
     * What is inconsistent: ids out of order, a connector naming a lane that is not there or not joining its two lanes'
     * ends, a lane's Next not matching the connectors that leave it, a signal stopping a lane that does not end at it or
     * at its junction, or a stop line off its lane.
     * Empty when sound.
     */
    MARBURGUMIISHARED_API TArray<FString> Problems(const FNetwork& Network);

    /**
     * Reads the screen file and marks the lanes it failed. False with OutError when it is not one, or was made for another
     * lanes file (LanesFingerprint, MarburgumII::GroundFile::Fingerprint of the lanes text): then nothing is marked.
     */
    MARBURGUMIISHARED_API bool ApplyScreen(const FString& Json, const FString& LanesFingerprint, FNetwork& Network, FString& OutError);

    /** The pilot may drive this connector: long enough to join, and not tighter than a car turns comfortably. */
    MARBURGUMIISHARED_API bool IsComfortable(const FConnector& Connector);

    /** A lane, a connector turning one way and the lane after it. */
    struct FChain
    {
        int32 From = INDEX_NONE;
        int32 Connector = INDEX_NONE;
        int32 To = INDEX_NONE;
        bool IsValid() const { return Connector != INDEX_NONE; }
    };

    /**
     * The first chain (by connector id) fit to drive and judge: both lanes spawnable, the connector comfortable and
     * turning this way, the first lane 40-150 m (400 m for a bridge) and the next at least 30 m (20 m) long. bSignalled: the first lane is stopped by
     * a junction light (or is not). bBridge: one of the two lanes is a bridge (or neither is).
     */
    MARBURGUMIISHARED_API FChain FindChain(const FNetwork& Network, ETurn Turn, bool bSignalled = false, bool bBridge = false);

    /**
     * A lane traffic may be put on: drivable through, in the main network, on the paving (where that was checked) and not
     * failed by the in-level screen.
     */
    MARBURGUMIISHARED_API bool IsSpawnable(const FLane& Lane);
}
