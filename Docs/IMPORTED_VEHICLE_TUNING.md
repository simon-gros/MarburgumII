# Imported vehicle tuning

The 20 IDs in `MarburgumImportedVehicleTuning.h` match the Maribor 1990s import roster. These are first-pass calibrations for our own dynamics. The GTA V Enhanced 1.0.1158.16 comparison informs relative differences (Blista for compact FWD; Dominator and Futo for different RWD responses). The game does not require Rockstar data or equations. The Audi entry assumes a front-drive variant, not quattro.

Set `ImportedTuningId` on each imported `AMarburgumVehicle` placement to its exact roster key, while keeping `DefinitionId` for donor geometry, seat offsets, mass and speed cap. The existing Golf Mk2 and W202 pilots resolve automatically from their generated mesh folders. Do not assign the Renault 4 import profile to the original mission car. The Cimos Diana and Punto profiles are ready for setup, not approval of their held meshes.

Profiles independently tune driven axle, drive force, brakes, handbrake, grip, max steering angle, spring and damping. The current dynamics do not implement AWD split, individual gears, a full tyre-slip curve or traffic AI profiles. Before approving a placement, compare stopping distance, turn-in and handbrake recovery against the two pilots at in-game noon.
