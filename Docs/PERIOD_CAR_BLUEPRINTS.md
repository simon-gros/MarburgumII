# Cimos Diana and Fiat Punto 176

Place **BP_CimosDiana** or **BP_FiatPunto176** from `/Game/Vehicles/Generated` in a level to use Marburgum II's regular replicated vehicle actor, controls, seats, and ground-contact model. These are opt-in assets; no world placements, mission vehicles, traffic routes, or existing vehicle definitions were replaced. Both builds use a four-seat city-hatchback donor calibration, not factory handling measurements.

Each car uses a shell and four hub-local visual wheel meshes, with collision owned by the native vehicle actor. Source material colors are imported with the GLB; doors are baked shut. The suspension and steering are calibrated to fit the reworked arches around a nominally loaded ride height. This is not a continuous clearance guarantee, a city route test, or a full vehicle handling qualification.

Source parts and fit receipts: `SourceArt/Vehicles/Maribor1990s/drivable`. The optional Blender refit script requires the preserved localized five-part source files and their manifests. The already-fitted GLBs in source control are sufficient to import in a scratch project checkout.

With the Windows UE 5.8.4 editor target built, run `scripts/import-period-cars.py` using the editor's Python commandlet and `MARBURGUM_PERIOD_CAR_MODE=reopen` to verify both imported Blueprints in a transient map. For a fresh import only, set the mode to `import`; the importer expects both target content folders to be absent.
