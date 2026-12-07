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

    inline FVehicleDefinition ApplyImportedVehicleTuning(const FVehicleDefinition& Base, const FImportedVehicleTuning& Tuning)
    {
        FVehicleDefinition Result = Base;
        Result.bFrontWheelDrive = Tuning.bFrontWheelDrive;
        Result.EngineForce *= Tuning.DriveScale;
        Result.BrakeForce *= Tuning.BrakeScale;
        Result.SteeringAngle = Tuning.SteeringLock;
        Result.Grip *= Tuning.GripScale;
        Result.WetGrip *= Tuning.GripScale;
        Result.HandbrakeForce *= Tuning.HandbrakeScale;
        Result.SuspensionStrength *= Tuning.SpringScale;
        Result.SuspensionDamping *= Tuning.DamperScale;
        return Result;
    }
}
