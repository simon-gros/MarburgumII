# Imported vehicle tuning

The 20 IDs in `MarburgumImportedVehicleTuning.h` match the Maribor 1990s import roster. These are first-pass calibrations for our own dynamics. The GTA V Enhanced 1.0.1158.16 comparison informs relative differences (Blista for compact FWD; Dominator and Futo for different RWD responses). The game does not require Rockstar data or equations. The Audi entry assumes a front-drive variant, not quattro.

Set `ImportedTuningId` on each imported `AMarburgumVehicle` placement to its exact roster key, while keeping `DefinitionId` for donor geometry, seat offsets, mass and speed cap. A placement without `ImportedTuningId` resolves from its shell's folder under `/Game/Vehicles/Generated/` through `ImportedVehicleFolders` (Golf II, W202, Astra F Caravan, Diana, Punto 176), and the parking commandlet now writes the key onto every placement it spawns. A new generated folder must be added to that table: `Marburgum.Vehicles.GeneratedTuning` fails otherwise (traffic audit 2026-12-07 B-02; before this the four Lent Astras used generic estate handling). Do not assign the Renault 4 import profile to the original mission car. The Cimos Diana and Punto profiles are ready for setup, not approval of their held meshes.

## Reference specs (ADR-097)

The five models in the game carry a real-car spec in `ImportedVehicleSpecs`: kerb mass, rated power and top speed of one stated variant. Their engine is constant power (`PowerAtWheels` = 85 % of rated, launch capped at 0.32 g), and air drag is fitted so the flat-road top speed is the reference one. Springs, dampers, brakes and the handbrake scale with mass, so a car sits at the same height on the same mounts and stops at the same deceleration. Geometry (length, wheelbase, track, wheel radius) stays on the donor, because the generated shells and wheels are fitted to its mounts; the Diana and Punto keep their measured fits. `DriveScale` no longer applies to a model with a spec.

| Roster key | Variant | Kerb kg | kW | Top km/h | Point-mass 0-100 (s) | Source |
|---|---|---|---|---|---|---|
| `vw_golf_ii` | 1.6 75 PS, 5-door manual | 880 | 55 | 167 | 11.1 (catalogue about 13) | [auto-data.net](https://www.auto-data.net/en/volkswagen-golf-ii-5-door-1.6-75hp-8761) |
| `mercedes_w202` | C 180 122 PS | 1350 | 90 | 193 | 10.5 (catalogue 12-13) | [auto-data.net](https://auto-data.net/en/mercedes-benz-c-class-w202-c-180-122hp-12643) |
| `opel_astra_f` | Caravan 1.6i 75 PS | 1065 | 55 | 163 | 12.5 | [auto-data.net](https://auto-data.net/en/opel-astra-f-caravan-1.6i-75hp-2480) |
| `cimos_diana` | Dyane 6 602 cc | 600 | 24 | 120 | 18.3 | [Wikipedia: Citroën Dyane](https://en.wikipedia.org/wiki/Citro%C3%ABn_Dyane) |
| `fiat_punto_176` | 1.1 55 PS | 842 | 40 | 155 | 13.4 (catalogue 16-17) | [auto-data.net](https://www.auto-data.net/en/fiat-punto-i-176-1.1-55hp-6997) |

Catalogue figures vary by source (Golf II 870-890 kg; W202 1250-1350 kg; Astra 1015-1065 kg; Dyane 594-610 kg). The Diana figures are the Citroën Dyane 6's; no Cimos-specific sheet was found. Without gears the model reaches 100 km/h 15-20 % sooner than the catalogues; `Marburgum.Vehicles.Dynamics` gates the top speed within 5 % and reports 0-100.

Profiles independently tune driven axle, drive force, brakes, handbrake, grip, max steering angle, spring and damping. The current dynamics do not implement AWD split, individual gears, a full tyre-slip curve or traffic AI profiles. Before approving a placement, compare stopping distance, turn-in and handbrake recovery against the two pilots at in-game noon.
