# Legacy Lent parking checkpoint

`Data/World/legacy-lent-parking.v1.json` preserves the 144 enabled, non-modern-only original Lent parking rows. The terrain preflight marked 112 eligible for further checks; it did not establish that they were drivable. The other 32 failed the original preflight (17 blocked, 14 unsuitable ground, one slope). Tabor is a separate map and is not included in Lent. The Renault 4 mission car, `lent_hatchback`, is not replaced.

## Saved placements

All eight rows below independently reopened with the expected generated body and four wheels. Seven also passed two-client driving with zero impacts:

| Model | Original source IDs | Runtime result |
| --- | --- | --- |
| Golf II | `m_34_-111`, `m_-227_132`, `v_-241_128`, `m_177_-221` | Pass |
| W202 | `m_182_-219`, `m_-152_241`, `m_-246_133` | Pass |
| Golf II | `m_-241_134` | Saved, not qualified: driver exited 299 cm from the door. |

`m_-230_131` was rejected at apply time for driver access, with no map changes. Existing parked vehicles can change clearance; rescreen before each placement. Do not retry an apply against an already saved source ID. Batch probes are read-only and report candidates, not completed placements.

For this checkpoint's Windows editor smoke, use `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_m_177_-221 -DefinitionId city_hatchback_a -ShortRoute -TargetPassenger`. `-TargetPassenger` allows the fixture to select the tested car if the normal nearest-car prompt selects another; real seat reach, authority, motion, exit and impact checks still run. The ordinary mission smoke does not use this flag.

See [vehicle source art](../SourceArt/Vehicles/Maribor1990s/README.md) for the draft roster and the supplemental estate candidate. The one-off pilot importer reads split GLBs from `Saved/VehicleGeneration/Maribor1990s/drivable`; if recreating pilots, copy the corresponding tracked split GLBs to that location. An ordinary checkout already has the saved actors and their UE packages through Git LFS.

## Original smoke, fire and explosion assets

Epic Starter Content source packages are not distributed in this public repository. If you have the matching local Unreal Engine 5.8.4 sample, run `scripts/install-legacy-vehicle-fire-assets-windows.ps1 -EngineRoot <engine root>` before testing or cooking the original effects. The installer checks the hashes of 24 packages, refuses to overwrite different assets, and installs them at the original `/Game/StarterContent` paths. The damage lifecycle was tested without assuming visual smoke or audible playback from log markers alone.
