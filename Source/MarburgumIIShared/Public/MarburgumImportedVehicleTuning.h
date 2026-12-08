#pragma once

#include "MarburgumVehicleContract.h"

namespace MarburgumII::Vehicles
{
    // Marburgum-authored calibration factors, not GTA units or equations. Keep the
    // donor definition's dimensions, seat positions, mount geometry and mass.
    struct FImportedVehicleTuning
    {
        const TCHAR* Id;
        bool bFrontWheelDrive;
        double DriveScale;
        double BrakeScale;
        double SteeringLock;
        double GripScale;
        double HandbrakeScale;
        double SpringScale;
        double DamperScale;
    };

    inline constexpr FImportedVehicleTuning ImportedVehicleTunings[] = {
        { TEXT("renault_4_gtl"), true, 0.84, 0.89, 32.00, 0.92, 0.78, 0.85, 0.90 }, // Blista
        { TEXT("renault_clio_i"), true, 0.95, 1.00, 35.00, 0.98, 0.95, 1.00, 1.00 }, // Blista
        { TEXT("renault_clio_ii"), true, 1.02, 1.06, 36.00, 1.03, 1.02, 1.05, 1.04 }, // Blista
        { TEXT("vw_golf_ii"), true, 1.00, 1.00, 36.00, 1.00, 1.00, 1.00, 1.00 }, // Blista
        { TEXT("cimos_diana"), true, 0.75, 0.81, 33.00, 0.88, 0.79, 0.78, 0.88 }, // Blista
        { TEXT("bmw_e36_coupe"), false, 1.13, 1.09, 39.00, 1.04, 1.21, 1.12, 1.03 }, // Dominator / Futo
        { TEXT("mercedes_w202"), false, 1.06, 1.08, 37.00, 1.02, 1.10, 0.95, 1.04 }, // Dominator
        { TEXT("renault_laguna_i"), true, 1.03, 1.08, 34.00, 1.02, 0.92, 0.95, 1.10 }, // Blista
        { TEXT("vw_polo_6n"), true, 0.94, 1.02, 36.00, 1.00, 0.97, 1.00, 1.00 }, // Blista
        { TEXT("renault_megane_i"), true, 1.02, 1.06, 35.00, 1.02, 1.00, 1.03, 1.04 }, // Blista
        { TEXT("audi_a6_c5"), true, 1.12, 1.14, 36.00, 1.04, 0.96, 1.04, 1.14 }, // Blista
        { TEXT("vw_golf_iv"), true, 1.06, 1.10, 36.00, 1.04, 1.00, 1.08, 1.10 }, // Blista
        { TEXT("zastava_750"), false, 0.76, 0.82, 40.00, 0.91, 1.06, 0.90, 0.91 }, // Futo
        { TEXT("zastava_101"), true, 0.86, 0.89, 34.00, 0.91, 0.93, 0.92, 0.95 }, // Blista
        { TEXT("yugo_45"), true, 0.84, 0.88, 36.00, 0.92, 0.93, 0.96, 0.93 }, // Blista
        { TEXT("vw_golf_iii"), true, 1.04, 1.04, 36.00, 1.01, 1.00, 1.05, 1.05 }, // Blista
        { TEXT("opel_astra_f"), true, 1.00, 1.03, 35.00, 1.00, 0.96, 1.00, 1.02 }, // Blista
        { TEXT("opel_corsa_b"), true, 0.92, 0.98, 36.00, 0.97, 0.94, 0.98, 0.98 }, // Blista
        { TEXT("fiat_punto_176"), true, 0.94, 1.02, 37.00, 0.99, 0.97, 1.02, 1.01 }, // Blista
        { TEXT("skoda_felicia_791"), true, 0.90, 0.98, 35.00, 0.97, 0.94, 0.97, 0.98 }, // Blista
    };

    inline const FImportedVehicleTuning* FindImportedVehicleTuning(FName Id)
    {
        for (const FImportedVehicleTuning& Tuning : ImportedVehicleTunings)
        {
            if (Id == FName(Tuning.Id)) { return &Tuning; }
        }
        return nullptr;
    }

    /**
     * Real-car reference for the models that are in the game (audit 2026-12-07 B-03): kerb mass, rated engine power
     * and top speed of the stated variant, from manufacturer catalogue listings (Docs/IMPORTED_VEHICLE_TUNING.md).
     * Geometry stays on the donor, because the generated shells and wheels are fitted to its mounts.
     */
    struct FImportedVehicleSpec
    {
        const TCHAR* Id;
        const TCHAR* Variant;
        double MassKg;
        double PowerKw;
        double TopSpeedKmh;
    };

    inline constexpr FImportedVehicleSpec ImportedVehicleSpecs[] = {
        { TEXT("vw_golf_ii"), TEXT("1.6 75 PS, 5-door manual"), 880.0, 55.0, 167.0 },
        { TEXT("mercedes_w202"), TEXT("C 180 122 PS, manual"), 1350.0, 90.0, 193.0 },
        { TEXT("opel_astra_f"), TEXT("Caravan 1.6i 75 PS"), 1065.0, 55.0, 163.0 },
        { TEXT("cimos_diana"), TEXT("Dyane 6 602 cc"), 600.0, 24.0, 120.0 },
        { TEXT("fiat_punto_176"), TEXT("1.1 55 PS"), 842.0, 40.0, 155.0 },
    };

    /** Share of rated engine power that reaches the wheels. */
    inline constexpr double DrivelineEfficiency = 0.85;
    /** Off-the-line drive force as a share of weight; caps the constant-power engine at low speed. */
    inline constexpr double LaunchForceShare = 0.32;
    /** Rolling resistance as a share of weight, reached at this reference speed (the model is linear in speed). */
    inline constexpr double RollingShare = 0.013;
    inline constexpr double RollingReferenceSpeed = 15.0;

    inline const FImportedVehicleSpec* FindImportedVehicleSpec(const TCHAR* Id)
    {
        for (const FImportedVehicleSpec& Spec : ImportedVehicleSpecs)
        {
            if (FCString::Strcmp(Spec.Id, Id) == 0) { return &Spec; }
        }
        return nullptr;
    }

    /**
     * Puts a reference spec on a donor definition. Springs, dampers, brakes and the handbrake scale with mass so the
     * car sits at the same height on the same mounts and stops at the same deceleration; the engine becomes constant
     * power and air drag is fitted so the top speed is the reference one.
     */
    inline void ApplyImportedVehicleSpec(FVehicleDefinition& Result, const FImportedVehicleSpec& Spec)
    {
        constexpr double G = 9.81;
        const double Ratio = Spec.MassKg / Result.Mass;
        Result.Mass = Spec.MassKg;
        Result.SuspensionStrength *= Ratio;
        Result.SuspensionDamping *= Ratio;
        Result.BrakeForce *= Ratio;
        Result.HandbrakeForce *= Ratio;
        Result.EngineForce = LaunchForceShare * Spec.MassKg * G;
        Result.PowerAtWheels = Spec.PowerKw * 1000.0 * DrivelineEfficiency;
        Result.RollingResistance = RollingShare * Spec.MassKg * G / RollingReferenceSpeed;
        const double Top = Spec.TopSpeedKmh / 3.6;
        // At the top speed all of the power goes into drag and rolling resistance.
        Result.Drag = FMath::Max(0.05, (Result.PowerAtWheels / Top - Result.RollingResistance * Top) / (Top * Top));
        Result.MaxSpeed = Top * 1.04;
    }

    /**
     * Generated asset folder (/Game/Vehicles/Generated/<Folder>/) to roster key. A placement whose shell lives in one
     * of these folders gets that profile even when ImportedTuningId was never set (audit 2026-12-07 B-02: the four
     * Lent Astras ran on generic handling). Every generated folder must appear here; Marburgum.Vehicles.GeneratedTuning
     * fails otherwise.
     */
    struct FImportedVehicleFolder
    {
        const TCHAR* Folder;
        const TCHAR* Id;
    };

    inline constexpr FImportedVehicleFolder ImportedVehicleFolders[] = {
        { TEXT("VWGolfII"), TEXT("vw_golf_ii") },
        { TEXT("MercedesW202"), TEXT("mercedes_w202") },
        { TEXT("OpelAstraFCaravan"), TEXT("opel_astra_f") },
        { TEXT("CimosDiana"), TEXT("cimos_diana") },
        { TEXT("FiatPunto176"), TEXT("fiat_punto_176") },
    };

    inline constexpr const TCHAR* GeneratedVehicleRoot = TEXT("/Game/Vehicles/Generated/");

    /** Generated-folder name of a package path under GeneratedVehicleRoot, or empty. */
    inline FString GeneratedVehicleFolder(const FString& PackageName)
    {
        if (!PackageName.StartsWith(GeneratedVehicleRoot)) { return FString(); }
        FString Rest = PackageName.RightChop(FCString::Strlen(GeneratedVehicleRoot));
        int32 Slash = INDEX_NONE;
        return Rest.FindChar(TEXT('/'), Slash) ? Rest.Left(Slash) : FString();
    }

    /** Roster key for a generated shell's package, or None for anything outside the known folders. */
    inline FName ImportedTuningIdForPackage(const FString& PackageName)
    {
        const FString Folder = GeneratedVehicleFolder(PackageName);
        for (const FImportedVehicleFolder& Entry : ImportedVehicleFolders)
        {
            if (!Folder.IsEmpty() && Folder.Equals(Entry.Folder, ESearchCase::CaseSensitive)) { return FName(Entry.Id); }
        }
        return NAME_None;
    }

    inline FVehicleDefinition ApplyImportedVehicleTuning(const FVehicleDefinition& Base, const FImportedVehicleTuning& Tuning)
    {
        FVehicleDefinition Result = Base;
        const FImportedVehicleSpec* Spec = FindImportedVehicleSpec(Tuning.Id);
        if (Spec)
        {
            ApplyImportedVehicleSpec(Result, *Spec);
        }
        Result.bFrontWheelDrive = Tuning.bFrontWheelDrive;
        // A reference spec already sets the engine; DriveScale only calibrates donors without one.
        if (!Spec) { Result.EngineForce *= Tuning.DriveScale; }
        Result.BrakeForce *= Tuning.BrakeScale;
        Result.SteeringAngle = Tuning.SteeringLock;
        Result.Grip *= Tuning.GripScale;
        Result.WetGrip *= Tuning.GripScale;
        Result.HandbrakeForce *= Tuning.HandbrakeScale;
        Result.SuspensionStrength *= Tuning.SpringScale;
        Result.SuspensionDamping *= Tuning.DamperScale;
        // Opt-in fits for the authored five-part Blueprints. Legacy catalogue definitions and
        // every other imported model keep their existing fit and calibration.
        const bool bDiana = FCString::Strcmp(Tuning.Id, TEXT("cimos_diana")) == 0;
        if (bDiana || FCString::Strcmp(Tuning.Id, TEXT("fiat_punto_176")) == 0)
        {
            Result.Name = bDiana ? TEXT("Cimos Diana") : TEXT("Fiat Punto 176");
            // Rounded measured source bounds; shell geometry is centered on these axles.
            Result.BodyLength = bDiana ? 4.023 : 3.778;
            Result.BodyWidth = 1.778;
            Result.BodyHeight = bDiana ? 1.491 : 1.447;
            Result.Wheelbase = bDiana ? 2.40 : 2.45;
            Result.TrackWidth = bDiana ? 1.16 : 1.346;
            Result.WheelRadius = bDiana ? 0.298 : 0.280;
            // Ten centimetres total visual stroke, centered at about four centimetres loaded
            // compression with the donor mass. The matching GLB shell has a 2.6 cm baked lift.
            Result.SuspensionRestLength = 0.10;
            Result.SuspensionTravel = 0.10;
            Result.SuspensionStrength = Result.Mass * 9.81 / (4.0 * 0.04);
            Result.SuspensionDamping = 3700.0 * Result.Mass / Base.Mass;
            Result.SteeringAngle = FMath::Min(Result.SteeringAngle, 34.0);
        }
        return Result;
    }
}
