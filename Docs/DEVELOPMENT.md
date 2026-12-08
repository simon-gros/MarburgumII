# Development environment

**Current preflight (20 November evening):** Both **Source validation** and **Validate historical research archives** GitHub workflows completed **success** at `8a01818` after ADR-077's Rust-only archive fixes; the [morning failure](DEVELOPMENT_REVIEW_2026-11-20_MORNING.md) is historical. Separate Development packages show signed-in encrypted account relay PASS (`44106bc`), staged two-building interiors PASS (`a0d0b89`) and localized Story/Photography staged evidence (`9b88369`). ADR-079 strict crowds pass in **editor** but need a matching clean staged rerun. No complete latest-head single-package or owner acceptance is claimed. [Evening review](DEVELOPMENT_REVIEW_2026-11-20_EVENING.md).

## One-build verification requirement (20 November evening)

Use the exact clean latest source SHA and account-service revision; seal **UE code + local UFS floors, physical cut-door content, zoned street graph, schema-6 gameplay/Photography, bilingual fonts/ICU, asset manifests and encrypted admission/packet handler**. Generate a matching UE 5.8.3 Linux Client and Server package. Repeat staged signed-in encrypted account/relay/negative cases; ADR-079 strict day/night 2–3-client crowd matrix; two-building interior door/lag/late-join/stream; Chapter IV/Photography in English and Slovene; and original mission, shop, combat, vehicle, chat, world, swim/condition and restart regression. Require build stamps, cooked hashes, logs and explicit owner decision. Older tests on different SHAs **must not be silently combined**.

The [evening review](DEVELOPMENT_REVIEW_2026-11-20_EVENING.md) and [research candidate list](GAMEPLAY_RESEARCH_ROADMAP_2026-11-20.md) distinguish packaged implementation, source-only work and proposed additions. GFX-00 GPU frame-time analysis should run **without competing Unreal sessions** and preserve the baseline. No new runtime check was executed by this documentation update.


## Required toolchains

Unreal Engine **5.8.4 exactly**, its corresponding platform-native C++ toolchain, Git and Git LFS, .NET SDK 11 (pinned by `global.json`) and Rust stable. Python is not used (ADR-018).

No Unreal binaries are distributed here. You must separately install the engine and satisfy its license and platform-specific dependencies.

## Windows (primary, ADR-093)

Windows 11 with Visual Studio 2026 (18), the MSVC v14.5x toolset and a Windows 11 SDK; Rust stable on the MSVC host; .NET 11 SDK; Git LFS.

```powershell
$env:UE_ROOT = 'D:\path\to\UnrealEngine-5.8.4'
.\scripts\check-engine-version.ps1
.\scripts\build-windows.ps1 MarburgumIIEditor
.\scripts\build-windows.ps1 MarburgumIIServer   # source-built engine only
.\scripts\build-windows.ps1 MarburgumIIClient   # source-built engine only
.\scripts\package-windows.ps1                   # Saved\StagedBuilds\Windows{Server,Client}, then BUILD_STAMP
```

The `.ps1` scripts are the Windows twins of the `.sh` ones: same checks, same exit codes, same `BUILD_STAMP` keys (plus `platform=Win64`). `build-windows.ps1` calls the engine's `Engine\Build\BatchFiles\Build.bat` for `Win64 Development`; `package-windows.ps1` calls `RunUAT.bat BuildCookRun` with the same maps as `package-linux.sh`.

The Epic Games Launcher engine builds the Editor target but refuses `MarburgumIIServer` and `MarburgumIIClient` ("Server targets are not currently supported from this engine distribution"). Build 5.8.4 from source (`git clone --depth 1 --branch 5.8.4-release https://github.com/EpicGames/UnrealEngine.git`, then `Setup.bat` and `GenerateProjectFiles.bat`; the GitHub account must be linked to an Epic account) and point `UE_ROOT` at it.

MSVC rejects names that shadow a class member or a global (C4458/C4459 are errors under UE's warning level) and Unreal declares a `Windows` namespace. Don't name locals after inherited members (`Owner`, `Slot`, `Character`, `Padding`), don't reuse catalogue names (`Items`, `Skills`, `Attributes`) inside `using namespace MarburgumII::Gameplay`, and don't declare file-scope names such as `Key` in a translation unit that unity-builds with engine container headers.

Every shell script has a PowerShell twin (`x-linux.sh` -> `x-windows.ps1`, `x.sh` -> `x.ps1`; `mb2 validate` enforces it). The smoke twins share `scripts\lib\MarburgumSmoke.psm1`: each role runs in its own job object, so a wall-clock limit or a stop ends everything it started and nothing outlives the runner. In editor mode the first run on a machine builds the derived-data cache and can time clients out; run it again.

## Linux / CachyOS (secondary)

```bash
git clone https://github.com/simon-gros/MarburgumII.git
cd MarburgumII
git lfs install

export UE_ROOT=/absolute/path/to/UnrealEngine-5.8.4
./scripts/check-engine-version.sh "$UE_ROOT"
./scripts/build-linux.sh
```

`check-engine-version.sh` compares the engine's `MajorVersion.MinorVersion.PatchVersion` to `.unreal-engine-version` and rejects any mismatch. `build-linux.sh` invokes the Unreal-supplied `Engine/Build/BatchFiles/Linux/Build.sh` to build `MarburgumIIEditor Linux Development`. The script does not install or compile Unreal Engine from source; the specified engine must already be usable.

If the engine was built from source, a local installation GUID may be required for desktop double-click workflows. Register or choose the association on the local machine; don't replace the portable `EngineAssociation` in the committed project with your own GUID.


## Client/server targets

The game is designed as an MMORPG from Stage 0. On Linux use `UE_ROOT` pointing to **exactly 5.8.4** and build separate executable targets:

```bash
./scripts/build-linux.sh MarburgumIIEditor
./scripts/build-linux.sh MarburgumIIClient
./scripts/build-linux.sh MarburgumIIServer
```

The unqualified build script invocation defaults to the Editor target. A combined `MarburgumII` Game target is for local development only. Source validation alone proves no network behaviour; use the network smoke below. See [NETWORK_ARCHITECTURE.md](NETWORK_ARCHITECTURE.md).

## Test map, packaging and network smoke (Linux)

```bash
./scripts/create-maps.sh              # regenerate Content/Maps/FrontEnd, NetSmoke and Lent (+ Content/Blockout/Materials) with the C++ commandlet `-run=MarburgumCreateMaps`; build the Editor first
./scripts/create-swim-content.sh      # regenerate A_Swim (the original swim cycle on the mannequin) and the Drava water volumes in /Game/World/lent (`-run=MarburgumSwimContent`, ADR-032)
./scripts/create-vehicle-content.sh   # regenerate the five catalogue cars (the original procedural bodywork), M_Vehicle, A_EnterVehicle/A_ExitVehicle and the lent_hatchback placement (`-run=MarburgumVehicleContent`, ADR-039)
./scripts/create-combat-content.sh    # regenerate A_FightGuard/A_FightJab/A_FightHeavy (the original fight clips on the mannequin) and the CC0 impact sounds in /Game/Audio/Combat (`-run=MarburgumCombatContent`, ADR-041)
./scripts/create-weather-content.sh   # the rain/snow curtain, cloud material and MPC_Weather under /Game/Marburgum/Weather (look, ADR-062); set PM_asphalt/PM_paving/PM_cobblestone/PM_concrete on Lent's paved materials and import the CC0 and wet footsteps into /Game/Audio/Footsteps (`-run=MarburgumWeatherContent`, ADR-061); the landscape surface map is `lent-ground surface-kinds`, the wet steps `scripts/mb2.sh generate wet-footsteps`. Run `look` before `-run=MarburgumRebuildGround` (its paving and landscape materials read MPC_Weather); `-run=MarburgumRebuildGround -MaterialsOnly` rebuilds just those materials
# Lent and the 24 windows round it, five by five (ADR-090; the middle nine are ADR-045's), 2,560 m square round Stari most.
# Window names and data come from the original's project/assets/terrain ($ORIGINAL); the LiDAR tiles from its tools/fetch_lidar.sh.
WINDOWS=lent,ljudski_vrt,center,avtobusna,pristan,titov_most,kurilnica,magdalena,pobreska,vrbanska,vinarska,mestni_park,tomsiceva,praprotnikova,smetanova,zelezniska,studenci,greenwich,preradoviceva,mejna,radvanjska,cesta_zmage,tabor,nasipna,crnogorska
./scripts/fetch-lent-osm.sh           # only to refresh the committed OpenStreetMap extract (Overpass)
# Buildings (ADR-034, ADR-045): join the windows' footprints across their edges, then rebuild every building as a closed shell,
# place the ones that are not in the level yet with the neighbours' bridges and river sheets, and write placed_buildings.txt.
# -CheckOnly builds and checks without saving. Only the shells listed in Data/World/lent_ground/open_shells.txt get their street
# door cut (ADR-076, ADR-090); -Only=<id> cuts one more for that run, -AllDoors every eligible shell.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- merge-buildings --windows $WINDOWS \
    --terrain "$ORIGINAL/project/assets/terrain" --out Data/World/lent_ground/buildings.json
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildFacades -unattended -nop4 -nosplash -nullrhi
# Ground (ADR-040, ADR-045, ADR-090): heights, paving and surface mask from the survey and OpenStreetMap, then the level, the river
# volumes and the car. The nine tiles under the square reach 1,436 m from Stari most, past its ±1,280 m edge; the ring reads 25.
LAZ=$(printf '%s,' ~/marburgum-data/arso-2014/gkot/TM_{548,549,550}_{156,157,158}.laz)
LAZ_RING=$(printf '%s,' ~/marburgum-data/arso-2014/gkot/TM_{547,548,549,550,551}_{155,156,157,158,159}.laz)
ORTHO=$(for w in ${WINDOWS//,/ }; do printf '%s,' "$ORIGINAL/project/assets/terrain/${w}_albedo.jpg"; done)
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- --laz "$LAZ" \
    --osm Data/World/lent_ground/osm_lent.json.gz --buildings Data/World/lent_ground/buildings.json \
    --placed Data/World/lent_ground/placed_buildings.txt --ortho "$ORTHO" --out Data/World/lent_ground \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json   # and the street people's walk graph (ADR-044)
# Every walk node's district (ADR-068): the zone and activity of the original's nearest walk node, from its road graph.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- street-zones \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json --road-graph "$ORIGINAL/project/data/road_graph.json"
# The places that draw people in (ADR-069): the original's bus stops, cafés, restaurants, bars, fast food, shops and sights,
# each pinned to a walk node with a spot clear of the carriageway, the buildings and the river, written into the walk graph.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- --mode attractors --osm Data/World/lent_ground/osm_lent.json.gz \
    --buildings Data/World/lent_ground/buildings.json --placed Data/World/lent_ground/placed_buildings.txt --out Data/World/lent_ground \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json --road-graph "$ORIGINAL/project/data/road_graph.json"
# The ground tool records deeper wall footings for buildings whose surveyed ground falls more than 2.5 m below their base
# (ground.json buildings.deep_footings_m, ADR-053); rebuild the façades once more so their walls reach it.
# The distant ring round the square (ADR-054): the 25 survey tiles round the square out to ±2,432 m (ADR-090), meeting the new
# landscape's edge. Then the weather's surface map from the new mask.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- ring --laz "$LAZ_RING" \
    --heights Data/World/lent_ground/heights.bin --out Data/World/lent_ground
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- surface-kinds --surface Data/World/lent_ground/surface.png \
    --out Content/Marburgum/Ground/lent_surface.bin
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildFacades -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildGround -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumSwimContent -Steps=water -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumVehicleContent -Steps=place -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildGround -Verify -unattended -nop4 -nosplash -nullrhi   # every paved triangle: ray and capsule check
# The car lanes the traffic pilot drives (ADR-101): from the same extract and carriageway widths as the paving, clipped to the
# square, screened against the paving with the buildings; summary in the file (drivable share, lanes on paving, tight turns).
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- car-lanes --osm Data/World/lent_ground/osm_lent.json.gz \
    --buildings Data/World/lent_ground/buildings.json --placed Data/World/lent_ground/placed_buildings.txt \
    --top Data/World/lent_ground/top.bin --out Content/Marburgum/Traffic/lent_car_lanes.json
# then ground and screen them on the whole level (ADR-104): scripts/partition-world ground writes lent_car_lanes_ground.json.
# Place names (ADR-063): the register's districts and the heritage register's bespoke landmarks from the original's data,
# the named streets and squares from the OpenStreetMap extract, in one file the server and the client read; then put the
# launch map's Lent area back to the original's areas.json strip, so the quarters name the rest.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- places --osm Data/World/lent_ground/osm_lent.json.gz \
    --districts "$ORIGINAL/project/data/districts.json" --landmarks "$ORIGINAL/project/data/landmarks.json" \
    --out Content/Marburgum/Places/lent_places.json
# Street lamps (ADR-065): masts along the lit roads, lanterns along lit paths and round lit squares, and every mapped lamp,
# from the same extract, the streets, top.bin and the walk graph (run after the ground tool and the walk graph); then
# the two lamp meshes and their materials.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- --mode lamps --osm Data/World/lent_ground/osm_lent.json.gz \
    --buildings Data/World/lent_ground/buildings.json --placed Data/World/lent_ground/placed_buildings.txt --out Data/World/lent_ground \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json --lamps Content/Marburgum/Lights/lent_street_lights.json
./scripts/create-weather-content.sh lamps
# Trees and bushes (GFX-01, VQ-022): the original game's surveyed plants of the 25 windows, kept only where they stand on
# grass (no paving within reach, clear of buildings, river, bridges and the walk graph), from heights.bin, top.bin and
# surface.png (run after the ground tool and the walk graph). The species meshes are the original's, under /Game/Vegetation.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- --mode plants --osm Data/World/lent_ground/osm_lent.json.gz \
    --buildings Data/World/lent_ground/buildings.json --placed Data/World/lent_ground/placed_buildings.txt --out Data/World/lent_ground \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json --terrain "$ORIGINAL/project/assets/terrain" \
    --vegetation "$ORIGINAL/project/data/vegetation.json" --plants Content/Marburgum/Vegetation/lent_plants.json
# Street furniture (GFX-01, VQ-023): the original's street kit at every bus platform (post, and shelter and bench where
# mapped), every mapped bench and bollard, and along fence, wall and bollard runs, clear of the carriageway, buildings,
# river, bridges, the walk graph and the trees (run after the plants); then the kit's collision and instancing.
cargo run --release --manifest-path tools/lent-ground/Cargo.toml -- --mode furniture --osm Data/World/lent_ground/osm_lent.json.gz \
    --buildings Data/World/lent_ground/buildings.json --placed Data/World/lent_ground/placed_buildings.txt --out Data/World/lent_ground \
    --walk-graph Content/Marburgum/Street/lent_walk_graph.json --plants Content/Marburgum/Vegetation/lent_plants.json \
    --furniture Content/Marburgum/Furniture/lent_street_furniture.json
./scripts/create-weather-content.sh plants      # the trees' materials
./scripts/create-weather-content.sh furniture   # the street kit's collision and instancing
# Lit windows (ADR-066): the window glass and MPC_LitWindows, then the façades again, which write each pane's household
# into the glass's texture coordinates 2 and 3 and make MI_facade_glass a child of M_WindowGlass.
./scripts/create-weather-content.sh windows
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildFacades -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumCreateMaps -LentArea -unattended -nop4 -nosplash -nullrhi
# The visual audit's corrections (ADR-072): the Slovene sign font, shop signs onto their façades, placed people on their
# feet, player starts 1 m above their surface. Idempotent; run after -FictionLent and after every façade or ground rebuild.
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumVisualFixes -unattended -nop4 -nosplash -nullrhi
# Interiors (ADR-076): measure every footprint's ground floor in the rebuilt level, cut the listed shells' doors on those floors,
# run the visual corrections once more and audit every footprint.
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumInteriorAudit -WriteFloors -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumRebuildFacades -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumVisualFixes -unattended -nop4 -nosplash -nullrhi
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumInteriorAudit -unattended -nop4 -nosplash -nullrhi
# World Partition (ADR-091): /Game/World/lent streams on clients in 128 m cells within 512 m, with one merged Nanite mesh
# per 256 m cell (HLOD) for the rest of the map; the server keeps it whole. The commandlets above load every actor
# (FMarburgumWholeLevel) and keep the streaming rules on save; MarburgumRebuildGround splits its new landscape into
# streaming proxies. A client holds only the cells round its player, so the street lamps, plants and street furniture take
# their ground from <placement file>_ground.json beside each, worked out on the whole level. Convert once, then redo the
# ground files and the HLODs after every façade, ground or bridge change, and the ground files after a placement file changes:
./scripts/partition-world.sh            # convert (once), settings, ground, hlods
./scripts/partition-world.sh ground     # after content, lamp, plant or furniture changes
./scripts/partition-world.sh hlods      # after content changes
# The editor commandlets on the five by five load all of it and need more than a 16 GB process limit; run them, and
# the editor-mode smokes, as their own unit (systemd-run --user ... -p MemoryMax=28G, as for packaging below).
# Read-only world and asset audit into Saved/VisualAudit/<name>; -Probe="X,Y;..." lists every surface under a point
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -run=MarburgumWorldAudit -Out="$PWD/Saved/VisualAudit/<name>" -unattended -nop4 -nosplash -nullrhi
# Rendered survey of all 25 windows (aerials, three street views per window, the angler, the deck and the edges; per-view frame/GPU percentiles and VRAM in stats.tsv, the renderer's
# settings and render inventory in render_config.json); MB2_SURVEY_VIEWS for close-ups, MB2_SURVEY_PLAYER_VIEW=1 for the HUD
MB2_SURVEY_PORT=27891 ./scripts/visual-survey-linux.sh editor <name>
# GFX-00 rendering baseline: the survey plus river/quay/roof cameras and the HUD view at morning, noon, dusk, night,
# overcast, rain noon and rain night, and at the Hotel Lent door; baseline.csv/json in Saved/GfxBaseline/<name>.
# MB2_GFX_SCENES=noon,night for a subset. staged = the packaged builds (the only numbers a frame budget may use).
MB2_SURVEY_PORT=27891 ./scripts/gfx-baseline-linux.sh staged <name>
# Fixed-camera screenshots of a level for before/after evidence (centimetres; name@eye@target@fov;...)
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor" "$PWD/MarburgumII.uproject" /Game/World/lent -game -RenderOffScreen -windowed -ForceRes -ResX=1920 -ResY=1080 \
    "-MB2ViewShots=overview@-6000,-6000,11000@17000,-6000,2000@60" -MB2ViewShotDir=/abs/dir
./scripts/package-linux.sh            # BuildCookRun: Saved/StagedBuilds/LinuxServer and LinuxClient, then the build stamp
./scripts/build-stamp.sh check        # Is the staged build current? Commit, executable digests, build_fresh: yes|NO (why)
./scripts/net-smoke-linux.sh          # Gate 0B against the packaged builds
./scripts/net-smoke-linux.sh editor   # same test with uncooked UnrealEditor -server / -game processes
./scripts/ui-capture-linux.sh         # Stage 0C rendered-client UI captures against the packaged builds
./scripts/chat-smoke-linux.sh         # CHAT-001: dedicated server + sender/recipient/bystander clients
./scripts/interaction-smoke-linux.sh  # Gate 1: interaction, receipts, race, server restart, admission refusals
./scripts/lent-smoke-linux.sh         # Lent slice: location, NPC, saved mission, objective/journal, restart, privacy
./scripts/condition-smoke-linux.sh    # Player condition: running costs breath, server-decided, saved at logout/stop, restart
./scripts/swim-smoke-linux.sh         # Swimming (ADR-032): swim, sink, held breath, wade out, drown, recovery, saved wait, restart
./scripts/vehicle-smoke-linux.sh      # Driving (ADR-039): parked car, enter clip, driver + passenger, throttle, steer, brake, reverse, exits, exit view (ADR-056)
MB2_VEHICLE_NET_CULL_M=9 ./scripts/vehicle-smoke-linux.sh   # The same with the car sent within 9 m: only the occupants keep it live (ADR-056)
./scripts/combat-smoke-linux.sh       # Fighting (ADR-041): the drinker fights back, guard, jab, heavy swing, too soon, NPC and player floored
./scripts/street-smoke-linux.sh editor # Street people (ADR-044): pedestrian graph/spawn/walk, fights, incident responses, car run-over/dodge
./scripts/street-hours-smoke-linux.sh editor # Streets by the hour (ADR-067): day, evening, late, night, Friday night, Sunday, rain, people going home at 21:00
./scripts/street-district-smoke-linux.sh editor # The street's districts (ADR-068): six zones' stops at Tuesday 10:00, 19:00, Wednesday 03:00 and Sunday noon
./scripts/street-places-smoke-linux.sh editor # Places that draw people in (ADR-069): five stops by cafés, sights, shops and bus stops at Tuesday 10:00, 22:30 and Sunday 11:00
```

**Packaging memory since ADR-082 (Lumen with ray tracing and mesh distance fields):** shaders are cooked for Vulkan SM5 and SM6 with ray-tracing permutations, and every static mesh gets a distance field. The first cook after a pull recompiles every shader (about 25 minutes on the 24-thread host) and peaked at **23.5 GB** of memory with `-ubtargs="-WaitMutex -MaxParallelActions=6"` and `-AdditionalCookerOptions=-ini:Engine:[DevOptions.Shaders]:PercentageUnusedShaderCompilingThreads=75`. A package run inside a 16 GB process limit is killed; run it as its own unit, e.g. `systemd-run --user --unit=mb2-<name> --collect -p MemoryMax=28G -p MemorySwapMax=0 --setenv=HOME=$HOME --setenv=PATH=$PATH bash <script>`.

`package-linux.sh` ends by writing `Saved/StagedBuilds/BUILD_STAMP`: the commit the staged trees came from, whether the tree was clean, and the SHA-256 of both executables. Every staged smoke appends `build-stamp.sh check` to its `summary.txt`, so its evidence names the build it ran and says `build_fresh: NO (…)` when the executables changed, the game's inputs (`Source`, `Config`, `Content`, `Data`, `Plugins`) differ from the packaged commit, or the tree has uncommitted edits. A smoke against a stale build still runs but is not evidence for the current source.

The smoke script starts one headless dedicated server on port 27701 (override with `MB2_SMOKE_PORT`; every smoke script has its own default port in the 27701–27716 and 27761–27764 ranges, never 7777, which playtests use). It runs one client through a refused mutation, an idempotent operation and a disconnect/reconnect, then two concurrent clients. Logs and `summary.txt` go to `Saved/NetSmoke/<UTC timestamp>/`. A nonzero exit means a failed expectation. Map generation is the editor-only C++ commandlet in `MarburgumIIEditorTools`; the PythonScriptPlugin and EditorScriptingUtilities plugins are disabled.

The UI capture script runs real `MarburgumIIClient` processes with `-RenderOffScreen -ForceRes` (a GPU is required; no display is needed) and screenshots the composited window, UMG included, whenever the session settles in a new phase. It captures the front-end at four resolutions, the UI-01 component gallery, a connection failure against an unused port (`MB2_CAPTURE_DEAD_PORT`, default 27704), and a server-loss scenario: the client joins a packaged dedicated server, the script stops the server, waits for the client to show reconnecting, restarts the server and expects automatic recovery. PNGs, logs and `summary.txt` go to `Saved/UICapture/<UTC timestamp>/`.

The chat smoke starts a packaged server and three clients: A sends general, private, invalid and burst messages, B replies privately, C is the bystander. Each client checks its own deliveries and exits nonzero on any mismatch; the script also counts server-accepted messages and greps every log for private bodies. A and C render offscreen and save screenshots of their chat panel (`MB2_CHAT_RENDER` selects which roles render). Evidence goes to `Saved/ChatSmoke/<UTC timestamp>/`.

The interaction smoke runs two server sessions on one world store in `Saved/InteractSmoke/<UTC timestamp>/`. Phase 1 starts with one injected write fault (`-MB2StoreFaultInjection` and `world-store.json.fail`) and runs clients A and B: a refused faulty commit, a grant, a replay of the same operation id, an out-of-range request, a second grant and a race for the last unit. The script then checks the store file (3 grants, stock 0, 3 receipts) and restarts the server. Phase 2 checks restored inventories and stock, a replay answered `Duplicate`, a keyless client, a duplicate login and a malformed key (both refused at admission), and a later session of the same character. The store must be byte-identical afterwards. A, D and A3 render offscreen one at a time; on the test host a second offscreen Vulkan client could not create its device while another was rendering, so the script also retries a renderer whose Vulkan device creation fails before connecting.

The Lent smoke runs `/Game/Maps/Lent` twice on one world store in `Saved/LentSmoke/<UTC timestamp>/`. Phase 1 (one injected write fault): M starts at the riverside angler. Its faulty first talk is refused and leaves no mission and no item behind. The mission is then accepted with its start item in one commit, the same operation is replayed (`Duplicate`), the next step is refused for want of a fish, and the journal opens. Meanwhile W, on Stari most, is refused out of range, sees none of M's progress, inventory or location, and walks north until the server places it in Lent. K, without a character key, is refused. The script checks the store file (schema 2, one commit) and restarts the server. Phase 2: M2 sees its mission, objective and rod restored, and the replay is still a `Duplicate`. T walks from the bridge into Lent for the location banner. The store must be byte-identical afterwards. M, M2 and T render offscreen one at a time.

The Lent smoke also qualifies movement time (ADR-019). F, a `-nullrhi` adversary, runs its own world clock at 2.5× real time (`-MB2LentClockRate=2.5`) while it walks from the bridge into Lent. `scripts/mb2.sh movement-check` reads, for every walker (W, F and T), the server's spawn and Lent-entry positions and the client's walk start. Each walker must have covered no more than `MaxWalkSpeed` × (elapsed + `MovementTimeDiscrepancyMaxTimeMargin`) + 0.5 m. The server must log `event=time_discrepancy` for F and for no one else. Honest walkers also fail if their world clock ran ahead of real time. Results go to `movement.txt` and `summary.txt`. For a negative control, disable detection on the server: `MB2_LENT_SERVER_ARGS='-ini:Game:[/Script/Engine.GameNetworkManager]:bMovementTimeDiscrepancyDetection=False' ./scripts/lent-smoke-linux.sh` must FAIL with F `TOO FAST`. `MB2_LENT_CLIENT_ARGS='-ini:Game:[/Script/Engine.WorldSettings]:MinUndilatedFrameTime=0.0005'` restores the engine's frame-time floor on the clients and must FAIL with W `clock_runs_fast`. `cargo test --manifest-path tools/mb2/Cargo.toml` unit-tests the bound without Unreal. Since ADR-020 the bound also allows (run − walk speed) × the seconds the server itself simulated the pawn running (`run_s` on the server's `event=area` lines); the smoke walkers never run, so for them it is the walking bound.

The condition smoke (ADR-020) runs `/Game/Maps/Lent` twice on one world store in `Saved/ConditionSmoke/<UTC timestamp>/`. Every client starts at `arrival` and runs east along the promenade. Phase 1: R, a new character, arrives rested (server, prediction, HUD and Character panel). It runs at 4.4 m/s and is winded after about ten seconds. It walks while still asking to run, runs again once breath is back, and leaves the moment it is winded again. C, a `-nullrhi` adversary, ignores its breath and claims a full bar on every move. The server must still wind it after about ten seconds, correct it and hold it to walking speed. The script checks that the server saved both at logout and checks the store (revision 2, R winded with at most 5 stamina, no custody). Phase 2 restarts the server: R2 arrives winded from the store, walks although it asks to run, runs once breath is back and rests to full, which removes its entry. S runs and is still connected when the script stops the server; the stop must save it. The final store is revision 4. R and R2 render offscreen and save `rested`, `character`, `running`, `winded` and `rested-again` screenshots.

Server-side rules also have an editor automation test:

```bash
"$UE_ROOT/Engine/Binaries/Linux/UnrealEditor-Cmd" "$PWD/MarburgumII.uproject" -ExecCmds="Automation RunTests Marburgum;Quit" \
    -unattended -nullrhi -stdout -TestExit="Automation Test Queue Empty"   # Marburgum.Chat.TextPolicy, Marburgum.Server.MissionRules
```

### Development qualifications through ADR-059 (12 November 2026)

The commands above describe **regeneration order**, not proof that the whole map and all scripts pass as a single packaged release. The new default `/Game/World/lent` covers **nine 512 m original windows** in one 1,536 m square. Use an explicit original-game content root `$ORIGINAL` and locally available nine LiDAR LAZ tiles/orthophoto inputs. **Do not** commit unrelated licensed originals, full paid map source, raw proprietary files or private credentials when rebuilding.

`lent-ground merge-buildings` must run before `MarburgumRebuildFacades`; the placed-building manifest must exist before generating ground and pedestrian walk graph, and the façades are rebuilt once more after the ground tool so they take its deep footings (ADR-053). `lent-ground street-zones` and `lent-ground --mode attractors` run after every walk-graph build, since the ground tool writes the graph without zones or places (ADR-068, ADR-069); `mb2 validate street` fails on a node without a zone, or a graph without places. `lent-ground ring` runs after the ground tool, since it meets the new `heights.bin` at the square's edge, and before `MarburgumRebuildGround`, which builds and places the ring (ADR-054). Generate ground/paving, then resample **all** Drava water volumes and re-place the hatchback after the ground changes. Regenerate swim, vehicle and combat animation assets after ADR-042/043's foot IK fixes before cooking. Include `Content/Marburgum/Street/lent_walk_graph.json` and any other non-`.uasset` staged game data in the source/cook hash manifest. `-Verify -Every=1` is the full paving check; record result counts and source SHA.

**Evidence interpretation:**

- ADR-040 first Lent-only pavement verification: **476,517** samples, before the expansion.
- ADR-045 nine-window saved-level verification: **4,089,551** paved samples, 0 landscape-first and 0 sunk capsules; street, combat, swimming and vehicle **editor-mode** smokes passed. This is not a packaged/client-performance pass.
- ADR-041 combat: a **packaged dedicated-server/two-client** smoke passed on an earlier revision. ADR-043's fixed rendered feet have separate **editor-mode** evidence; repackage for the current world.
- ADR-044 ambient people: **one-client editor-mode** street smoke passed; `./scripts/street-smoke-linux.sh staged` and a separate two/three-client scenario are **future acceptance tests**, not recorded passes.
- Some older Lent/condition fixtures still use `/Game/Maps/Lent`, a distinct test world, but **the new `mission-smoke-linux.sh editor` plays all eight original missions on `/Game/World/lent`** (ADR-047–052), including temporary replicated pads for Melje/Tabor locations outside the nine-window map. A fallback test does not qualify today's world; the editor full-mission test does not equal a packaged two-client regression.

**Expanded-world P0 performance and multiplayer gate:** fresh client/server cook at an exact clean SHA, map and root-manifest hashes; run camera/travel and player/angler/car/swim routes across eight window edges; sample cold load, memory/VRAM, CPU/GPU frame-time p95/p99, draw calls and server tick. Stress a controlled 1/2/4/8-client population and capture remote street reactions, NPC duplication/relevance, body retention, collision, combat down/recovery, car dodge/run-over and reconnect. The expanded world is **a World Partition map** (ADR-091): clients stream 128 m cells within 512 m and draw the rest as HLODs, while the dedicated server keeps all of it loaded; do not claim server streaming or MMO-scale performance until measured. Fourteen surveyed deep hollows require a recorded historical/gameplay decision, not an automatic fill.

See [the 12 November development review](DEVELOPMENT_REVIEW_2026-11-12.md), [the 11 November change audit](DEVELOPMENT_UPDATE_2026-11-11.md), [ground and map decisions](DECISIONS.md), [street evidence](STAGE1_STREET_EVIDENCE.md), [combat evidence](STAGE1_COMBAT_EVIDENCE.md), and [freshness acceptance procedure](PLAYTEST_FRESHNESS.md).

### Playing the Lent slice by hand

```bash
Saved/StagedBuilds/LinuxServer/MarburgumIIServer.sh /Game/World/lent -port=7777 -log
Saved/StagedBuilds/LinuxClient/MarburgumIIClient.sh -MB2Character=simon
```

You arrive on the Lent promenade, and the location banner names the district. Hold **Shift** to run: the condition card (lower left) shows stamina draining, and after ten seconds you are winded and walk until some breath is back. **C** opens the Character panel. The riverside angler stands 30 m west at the railing. Walk up and press **E** to talk: the server starts "Something in the Water", hands over a fishing rod and pins the objective (top left). Press **E** again and he asks for a fish. Walk to the Drava bank and press **E** to cast; when the line bites, press **E** again to strike, then show him the catch (ADR-048). **K** opens Skills. **J** opens the journal and **I** the inventory. Walk east onto Stari most and back to see the banner change between "Center", the quarter, with "Stari most" under it, and "Lent"; up into the old town it names the street or square you are on and the landmark you walk up to: the Rotovž on Glavni trg, the cathedral on Slomškov trg, the towers along Lent (ADR-063). The store is `.../WorldStore/Lent.json` next to the NetSmoke file named below; delete it to start the mission afresh. The game, editor and server now open the original Unreal Lent level, `/Game/World/lent` (ADR-027). Every Lent façade has been rebuilt with windows, a door and a cornice; the footprints and roofs are the original shells. `/Game/Maps/Lent` is only the older blockout, still used by the mission smokes. The front-end remains, and the UI capture opens it by name.

The world runs on Maribor time (ADR-064): one server clock in Europe/Ljubljana time at real speed, its date mirrored into the 1990s (the banner and the Character panel show it, "Wed 13 Nov 1996 · 20:15"), and the sun, the moon and the night over Lent follow it, so playing in the evening is playing at night. To look at another hour, start the server with `-MB2Clock=<ISO 8601 UTC>` (for instance `-MB2Clock=2026-06-21T10:57:00Z`, solstice noon) and optionally `-MB2ClockSpeed=<factor>` (1440 is a day a minute); ADR-061's `-MB2WeatherClock` and `-MB2WeatherSpeed` are the same options. A client started with `-MB2NoDaylight` keeps the level's own sun. At night the street lamps burn (ADR-065): each switches on by its own photocell about ten minutes after sunset, or earlier under thick cloud, and warms to sodium orange over four minutes. `-MB2NoStreetLights` on a client keeps them dark, and `-MB2NoStreetLamps` leaves them out altogether. The windows light up too (ADR-066): upstairs flats through the evening, by the 1990s weekday, and shops in shop hours, once it is about sunset; `-MB2NoLitWindows` on a client keeps every window dark.

The original's city hatchback is parked where the original game put it, about 160 m west of the arrival start along the promenade (ADR-039). To start beside its driver's door, connect straight to the server:

```bash
Saved/StagedBuilds/LinuxClient/MarburgumIIClient.sh '127.0.0.1:7777?MB2Start=lent_hatchback?MB2Character=simon'
```

Press **E** at a door to get in (the driver's seat whenever its door is in reach), **W** to drive, **S** to brake and, once stopped, reverse, **A**/**D** to steer, **Shift** for the handbrake and **E** again to get out. On an Xbox-style gamepad, **A** gets in or out, **RT** accelerates, **LT** brakes and reverses near a stop, the **left stick** steers, and **RB** applies the handbrake. RT still takes photographs when you are not the driver. The card in the lower right shows the speed. The mouse looks around; the camera swings back behind the car after a few seconds. A second client can ride along in a passenger seat. Cars are silent, and the car returns to its spot when the server restarts.

Three of the original's people stand where it put them (ADR-041). The Belligerent drinker is on the promenade beside the hatchback, with the Evening walker a few metres along; the Newspaper reader is up on the square. To start a few steps in front of the drinker:

```bash
Saved/StagedBuilds/LinuxClient/MarburgumIIClient.sh '127.0.0.1:7777?MB2Start=fight_lent_drunk?MB2Character=simon'
```

**F** throws a jab, **R** a committed swing and holding **G** raises the guard, the original's keys. A swing needs the body facing him within 2 m. Each one costs stamina and has a cooldown; one thrown too soon is simply refused. The feed (upper right) reports each blow, a miss, and a swing refused for want of breath. He leaves you alone until you hit him, then fights back until one of you is down. Your guard takes a quarter of his blow and costs stamina; with no stamina left it breaks. A body with no vitality left goes down, is taken to the recovery point and gets up after 60 s; nothing restores vitality otherwise, as in the original. The walker steps away from a fight. The drinker gets up at home a minute after he goes down. Players cannot hit players.

### Playing the Gate 1 slice by hand

```bash
Saved/StagedBuilds/LinuxServer/MarburgumIIServer.sh /Game/Maps/NetSmoke -port=7777 -log
Saved/StagedBuilds/LinuxClient/MarburgumIIClient.sh -MB2Character=simon
```

Connect from the front-end, walk with **W A S D** and the mouse, press **E** at the test supply crate, **I** for the inventory and **Enter** for chat. The packaged server keeps its world store in `Saved/StagedBuilds/LinuxServer/MarburgumII/Saved/MarburgumII/WorldStore/NetSmoke.json` (override with `-MB2WorldStore=<file>`); delete that file to refill the crates and empty every inventory. The net, chat and UI-capture smokes load this default file but never write it; the interaction smoke uses its own file in its evidence directory. Without `-MB2Character=` the client uses a key generated once into its own `Saved/MarburgumII/DevCharacter.txt`, so two clients on one machine need different `-MB2Character=` values: the server refuses a character that is already connected. The key is a test identity, not a login (ADR-014).

Client UI options for manual runs: `-MB2Server=host:port` (front-end default address), `-MB2UIGallery` (component gallery instead of the connection shell), `-MB2UIDiagnostics` (labeled live replicated-state overlay), `-MB2UIScale=<0.5-3.0>` (interface scale on top of DPI scaling).

## NVIDIA render features (ADR-029)

DLSS Super Resolution/DLAA, DLSS Frame Generation, Reflex and DLSS 5 Neural Rendering (unofficial DLSS5ForUE5, ADR-030) are optional, client-local settings. NVIDIA's DLSS package is installed locally in `Plugins/` and never committed. TSR with no generated frames is what runs whenever one is unavailable, which on Linux is always: NVIDIA's UE plugin has no Linux support. Every client logs one `MB2RENDER` line naming the RHI, GPU, the request, the active features and the reason for each fallback.

```bash
scripts/mb2.sh render-probe "$UE_ROOT"           # JSON: NVIDIA plugins, GPU/driver, NGX runtime, Smooth Motion layer
scripts/smooth-motion-linux.sh -- -MB2Start=arrival   # staged client under NVIDIA Smooth Motion (driver frame generation)
# client: -MB2SafeRender | -MB2Upscaler=auto|tsr|dlss -MB2DlssMode=dlaa|quality|balanced|performance|ultra_performance
#         -MB2FrameGeneration=off|dlss -MB2Reflex=auto|off|on|boost -MB2NeuralRendering=off|safe|guided; console mb2.Render.Status and mb2.Render.<setting> <value>
```

See [RENDERING_NVIDIA.md](RENDERING_NVIDIA.md) for the rules, the platform table and how to install and verify NVIDIA's package on Windows.

## Local asset production (conditional)

**Microsoft TRELLIS is now the selected image-to-3D workflow (ADR-071), superseding Hunyuan3D-2.1 for all new game assets.** Follow the [TRELLIS authoring specification](ASSET_GENERATION_TRELLIS.md): inventory actual locally installed code/checkpoint/export dependencies and their licenses, image rights, use an approved vertex-colour plus independent Blender/Cycles baking chain where relevant, then retopologize, optimize, import into UE 5.8.3 and seek owner approval. The original protagonist establishes one limited TRELLIS workflow, not a universally verified generator CLI or general production pipeline. TRELLIS is not an Unreal runtime or dedicated-server dependency.

## Fresh owner playtests

Use [PLAYTEST_FRESHNESS.md](PLAYTEST_FRESHNESS.md) and the guard `scripts/mb2.sh playtest`, with a privately configured `Saved/PlaytestProfile/profile.json`. It validates Git/source revision, hashes tracked and locally licensed asset inputs, rebuilds and recooks into a new client/server package and verifies exact archives before launch. The example profile has not been qualified with real UAT output paths and **does not** prove that a native Unreal playtest exists. Always validate that generator outputs, custom import intermediate steps and local purchased assets are included in the actual profile.

## Accounts and signed-in entry (ADR-055)

The account service is `services/accounts` (ADR-055). It supplies code-based email verification, Argon2id passwords, a durable first character and short-lived one-use admission tickets. **The current service is a development implementation**, not a production installation; messages are written into an outbox folder, not delivered externally. Run it over HTTPS with a certificate the clients trust:

```bash
cargo test --manifest-path services/accounts/Cargo.toml
cargo build --release --manifest-path services/accounts/Cargo.toml
services/accounts/target/release/mb2-accounts --bind 127.0.0.1:7790 --store Saved/Accounts/accounts.json \
    --outbox Saved/Accounts/outbox --models Data/Accounts/character_models.v0.1.json \
    --servers <servers.json> --tls-cert <cert.pem> --tls-key <key.pem>
```

The servers file lists every game server the service issues admission tickets for, with the addresses players type to reach it and its own key file (32+ random characters, beside the servers file). Ids, keys and addresses must each be unique:

```json
{ "servers": [ { "id": "lent-dev", "addresses": ["127.0.0.1:7777", "localhost:7777"], "key_file": "lent-dev.key" } ] }
```

A client asks for a ticket for the address it is about to join (`POST /v1/admission {"server": "host:port"}`). An address not in the file gets none (`server_unknown`), and a ticket is spendable only with the key of the server it names (ADR-080, QA AR1). Start the dedicated server with `-MB2Accounts=https://127.0.0.1:7790 -MB2AccountsKeyFile=<its key file>`, and the client with `-MB2Accounts=https://127.0.0.1:7790`. If the certificate is not signed by a public CA, add `-ini:Engine:[SSL]:OverrideCertificateBundlePath=<ca.pem>` to both. Emails, including confirmation codes, are files in the outbox folder until a mail sender is chosen. Without `-MB2Accounts`, a development server and client keep the ADR-014 key, and every other smoke runs as before. A shipping server always requires accounts.

`scripts/account-smoke-linux.sh editor` makes a throwaway CA and runs the service, a dedicated server and rendered clients through the first-time and returning flows (every body in the creator's 3D preview, turned and zoomed) and five refused admissions. Ports: `MB2_ACCOUNT_PORT` (game, default 27714) and `MB2_ACCOUNT_SERVICE_PORT` (service, default 27715). Evidence goes to `Saved/AccountSmoke/<UTC timestamp>/`, with screenshots of the screens. Evidence through ADR-059 is primarily **editor-mode**, including per-model rotate/zoom and close-up captures. The latest packaged FL-10 input/scale/Slovene and full owner FL-12 gates remain open. Keep outbox, CA secrets, passwords, tickets and keys out of source control/captures.

**Encrypted game traffic (ADR-083).** With every ticket the service issues a random 32-byte key, which it gives only to the client and to the server that redeems the ticket. The ticket is the engine's encryption token. It travels in the clear in the hello, and the server spends it there and answers with the key. Every packet after that is AES-256-GCM (`MarburgumNetCrypto`, `[PacketHandlerComponents] EncryptionComponent=MarburgumNetCrypto`, plugin `AESGCMHandlerComponent`). Once keyed, that component drops plaintext packets; the engine's own component would accept them. A server started with `-MB2Accounts` sets `net.AllowEncryption=2`, so a connection without a ticket is closed at the hello (`admission_refused stage=hello reason=no_ticket`). A stolen ticket without its key admits nobody; its server may redeem a ticket up to three times in its minute, so a thief's redeem does not lock the player out (ADR-088). Once keyed, the component also drops authentic packets it has already accepted (a 1,024-packet replay window on the nonce counter). Neither side logs the ticket or the key, and the login no longer carries the ticket. Servers without `-MB2Accounts` (every other smoke) stay unencrypted development servers. A smoke client joining from a raw URL passes `?EncryptionToken=<ticket>` and `-MB2AdmissionKey=<key>` (not in Shipping). To see what crosses the wire, `scripts/mb2.sh wire-relay <listen> <server> <file>` forwards one client and records every datagram, and `scripts/mb2.sh wire-scan <file> <text>...` searches them at every bit offset.

## Messaging validation (CHAT-001)

General and private text chat source resides in `AMarburgumPlayerController`; client UMG resides in `MarburgumIIClient`. See [CHAT.md](CHAT.md). Use a genuine UE **5.8.4** Editor/Client/Server compilation plus the native automation test `Marburgum.Chat.TextPolicy`, followed by **three** separate clients to prove that a bystander never receives private text. The source-only chat checker in CI is a dependency/regression check, **not** a live network or owner-acceptance test. Earlier **packaged** Linux dedicated-server/three-client delivery and recipient isolation are recorded in [CHAT-001 evidence](STAGE0C_CHAT_EVIDENCE.md). This documentation update did not rerun those tests; regression against the current assets and owner UI/focus acceptance remain outstanding.

## Independent source checks

```bash
dotnet run --project tools/MarburgumII.Tools -- verify   # .NET 11: modules, targets, side boundaries
scripts/mb2.sh validate all                            # Rust: UI ontology, chat, gameplay, accounts contract, no Python, scripts executable and stamping staged runs
cargo test --manifest-path tools/mb2/Cargo.toml
cargo test --manifest-path native/marburgum-sim-core/Cargo.toml
cargo build --release --manifest-path native/marburgum-sim-core/Cargo.toml
```

The C# program checks repository manifest contracts, but does not inspect the local Unreal installation. `scripts/mb2.sh` builds and runs the Rust repository tool (`tools/mb2`); it also provides the engine-version check, operation ids and world-store checks the smoke scripts use, and the playtest freshness guard. The Rust simulation library is an unlinked and independently testable experimental component.

### 19 November integration checkpoint (ADR-068–070)

[The current 24-hour review](DEVELOPMENT_REVIEW_2026-11-19.md) identifies six commits: zoned pedestrian populations, original-game destination visits (239 mapped attractors), a clean-checkout unity compilation repair and blocked path/chase hardening. ADR-068 and ADR-069 have **one-client editor-mode recorded evidence**; ADR-070's new `Marburgum.Gameplay.CombatRules` and `Marburgum.Gameplay.StreetRules` assertions were **not executed** in its change and must be run on the present SHA. No new test is claimed by this documentation update. Prior packaged evidence does not cover the latest map/AI code.

Recommended order: verify a clean checkout and engine pin; run `./scripts/mb2.sh validate all` and the native Unreal `Marburgum.*` automation suite with the new rule cases; run street district, places, street, combat, hours and weather editor smokes; inspect blocked chase/pavement visually; fresh-build/cook both Linux targets including the latest zoned/attractor walk graph; repeat packaged two-client, then three-client crowd/incident/mission and admission regressions; record frame time, spawn/cull counts, replication, logs, cooked hashes and explicit owner results. Do not treat editor tests as packaged acceptance.

### Current packaged-multiplayer and QA checkpoint — 20 November 2026

**Historical early-20-November checkpoint (pre-ADR-079):** The [overnight review](DEVELOPMENT_REVIEW_2026-11-20.md) covers the merged [QA corrections](QA_AUDIT_2026-11-19.md), ADR-072 world audit, ADR-073–075 bridge/shared crowds and strict real-client population tests. A **clean Linux Development package of `c967c46`** (2026-11-20 01:31 UTC, exact server/client hashes in [AI evidence](AI_GAMEPLAY.md)) settled its night pair, local districts, shared street and 48-person cap. **The staged daytime matrix exited 1** because opposite-bank population timed out at **11/28** after 90 seconds.

```bash
./scripts/bridge-cross-linux.sh editor             # Stari most 283 m each direction; editor evidence
./scripts/street-multiplayer-smoke-linux.sh editor night
./scripts/street-multiplayer-smoke-linux.sh editor  # ADR-079 corrected fixture; latest editor matrix PASSED
./scripts/street-multiplayer-smoke-linux.sh staged night
./scripts/street-multiplayer-smoke-linux.sh staged  # post-ADR-079 staged qualification still required
```

The driver waits for **settled, constrained or timeout**, rather than a fixed-window budget check. Log source/build stamps, cooked data, viewer-to-node distance, target and spawned count, candidate rejection reasons, per-client visibility and `-MB2NetRate` samples. At the failing staged banks **3,364/4,242** spawn attempts found no qualifying pavement node. Do not weaken settlement conditions to obtain a PASS. The complete latest cross-system packaged matrix and personal owner playtest remain open.

### Reproducing the newest editor-level checks

```bash
./scripts/mission-smoke-linux.sh editor    # all eight original missions, decisions, store/restart; pads beyond map
./scripts/shop-smoke-linux.sh editor       # Kiosk 67: buy, replay, refusals, sell-back, reach, Sunday restart (ADR-060)
./scripts/sheet-smoke-linux.sh             # Character sheet: legacy wind migrated once, equip from sheet and Inventory, replay, refusals, owner-only privacy, restart (ADR-085)
./scripts/weather-smoke-linux.sh editor    # weather: dry vs soaked braking, wet footsteps, live climate turning to rain (ADR-061); the drawn look and captures of clear, overcast, rain, snow, fog and a storm (ADR-062); the six day/night phases below (ADR-064)
./scripts/daylight-smoke-linux.sh editor   # day and night: solstice noon, a June sunset, November dusk, a full-moon and a moonless night, a day a minute; the 1990s date on the banner, the sun and night light drawn, the street lamps off by day and burning by night, the windows dark by day and lit by the hour at night, with captures (ADR-064, ADR-065, ADR-066)
./scripts/place-smoke-linux.sh editor      # place names: the server sets one client down at ten stops through Lent and the old town; the banner's place, street or square and landmark at each, with captures (ADR-063); MB2_PLACE_CLOCK=2026-11-13T21:00:00Z walks it at night under the street lamps
./scripts/account-smoke-linux.sh editor    # HTTPS registration, first/returning login, 3D preview, ticket denials
./scripts/vehicle-smoke-linux.sh editor    # own-car relevancy; ADR-056 records a reduced-cull comparison separately
./scripts/street-smoke-linux.sh editor     # server-led pedestrians and incident reactions
./scripts/street-hours-smoke-linux.sh editor # who is out by the hour, the weekday and the rain; captures of each (ADR-067)
./scripts/street-district-smoke-linux.sh editor # who is out in each district, a capture per stop (ADR-068)
./scripts/street-places-smoke-linux.sh editor # people at bus stops and sights, going in and out of doors, shut shops; a capture per stop (ADR-069)
```

These are **commands for reproducing earlier recorded results**, not tests executed as part of the documentation review. Before owner acceptance, rebuild/cook all current level/model/data assets for staged clients, repeat a >150 m vehicle drive with passenger after ADR-056, execute two/three-client street/account/mission integration, measure performance and record source SHA, cooked asset digest, screenshots, logs and the owner's explicit decision. See [20 November review](DEVELOPMENT_REVIEW_2026-11-20.md), [19 November baseline](DEVELOPMENT_REVIEW_2026-11-19.md) and [12 November historical review](DEVELOPMENT_REVIEW_2026-11-12.md).

## Required acceptance evidence

For an Unreal build claim, record the exact Git SHA, engine metadata, OS/compiler versions, command line, UBT/UHT completion, editor launch and in-editor smoke-test result. Save failures and remediation in a reviewable issue or document before extending gameplay.

Git LFS rules cover Unreal binary assets; generated `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/` and local credentials must not be committed. Third-party assets require rights and provenance review.
