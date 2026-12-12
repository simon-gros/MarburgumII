# Traffic driving pilot

Marburgum’s traffic AI uses independent driver presets (Everyday, Agile, Cautious, and Heavy), angle-to-speed curves and reaction-aware braking. These are native calibrations inspired by the separation observed in GTA V Enhanced, not a port of its data or code.

## Original Marburgum traffic adaptation

The reference is original Marburgum commit `f8ae0827bb64dd3944375ea2dae3862567e5668f`, specifically `UnrealMarburgum/Source/MarburgumServer/Private/MarburgumAmbientPopulation.cpp` (`SignalPeriodMs`, `SignalAspect` and the vehicle stop-line rule). The original advances kinematic cars on a directed road graph; Marburgum II keeps server-owned physics, collision sensing, weather-dependent braking and human-driver priority.

- Use one shared `AMarburgumTrafficSignal` per junction. Assign its stable `JunctionId`, reference it from each participating `AMarburgumTrafficRoute`, then set the approach axis and stop-line station in spline centimetres. Unbound routes are unchanged. Author a station strictly inside the spline.
- Marburgum II's own cycle (ADR-098, `MarburgumTrafficSignalContract.h`, `Data/Gameplay/traffic.v0.1.json`) replaced the original's 16.384 s clock, which was GTA III's (ADR-044). Each axis gets 12 s green and 4 s amber, then 2 s all-red before the other axis: a 36 s cycle. The original author's junction offset hash still keeps neighbouring lights from changing together. Amber covers reaction plus comfortable braking time for every driver profile at cruise in the worst modelled weather (3.9 s for the heavy profile in snow). At amber onset a car takes a stop/go decision and keeps it until the next green: a car that cannot stop comfortably goes and is not stopped by the red that follows; a car that stops holds even if its bumper slid up to 1.5 m over the line, and past that clears the junction. Red stops a car that arrives without a decision. The controller measures the front bumper and uses available deceleration plus driver reaction time. The traffic brake tracks the planned approach closely (twice the earlier gain), so a stop ends without an emergency stop at the line.
- `Marburgum.Vehicles.TrafficSignalCycle` checks the cycle for junction IDs 0-1000 (no overlapping greens or ambers, full green and amber per axis, all-red between), amber against every profile and weather, and the latch rules. `Marburgum.Vehicles.TrafficSignalRoad` has a physics-controlled Golf stop at red and proceed on green (dry/wet minimum red gap 0.85/0.86 m). `Marburgum.Vehicles.TrafficSignalDilemma` drives twelve Golfs at 5, 8 and 12 m/s caught by amber 5-49 m from the line, dry and wet: no front bumper entered after red, every car either stopped 0.85 m before the line or cleared the crossing, stopping cars peaked at 2.74-2.82 m/s2 dry and 2.63-2.70 m/s2 wet (at most 1.5x comfortable is allowed), zero impacts. These are editor automations, not a mapped junction or rendered multiplayer validation.

### Directed lane choice and handoff

The original `FPopulation::ChooseNextCarEdge` prefers ambient edges, then any non-reversing exit, using seeded selection within each group. Marburgum II adapts that rule to an ordered array of authored `Exits` and the outgoing lane's `bAmbientPreferred` flag. Each car chooses once per lane visit from valid distinct exits, seeded by vehicle ID and handoff count. A disconnected or reverse-facing lane is not an exit: unlike the original kinematic fallback, this driver stops at a dead end rather than attempting an unverified U-turn.

An exit must start within 25 cm of the incoming end and align within about 20°. Author the actual turn or merge shape into the outgoing spline; this does not generate connectors. The planner looks through one successor for steering, curve speed, the speed limit, collision sweeps and the successor's stop line. It transfers at the seam only when the car is aligned and close. A short successor may still cause conservative braking near the end of the look-ahead. Connections alone do not spawn cars.

`Marburgum.Vehicles.TrafficLinkedRoad` verified fallback selection, rejection of reversed and disconnected links, and a physics-controlled Golf taking the preferred exit in dry and fully wet conditions. It crossed the seam at 8.86/7.34 m/s and stopped behind the obstacle on the outgoing lane with 2.74/2.76 m clearance and zero impacts.

### Read-only original graph survey in Lent

Use the original commit's `project/data/road_graph.json` as a local input to `UnrealEditor-Cmd.exe MarburgumII.uproject -run=MarburgumVehicleContent -Steps=auditlegacyroads -LegacyRoadGraph=<absolute path> -LegacyRoadHalfExtentM=300 -unattended -nop4 -nullrhi`. This reads the loaded `/Game/World/lent` only. The saved terrain and walk graph use Unreal `(X,Y) = (-south,east) × 100`. The audit derives right-hand lane offsets from the original 3.2 m width and reciprocal-edge rule. It excludes elevated roads, roundabouts, non-ambient edges, edges under 4 m, and edges not fully inside the survey box.

The central 600 × 600 m run screened 430 directed lane segments on loaded collision: **300 clear**, 126 failed asphalt, 3 failed static body clearance and 1 failed cross-slope. There were 163 potential joins between clear segments with close, aligned ends. Each segment checks both tyre tracks every 0.5 m, asphalt, longitudinal steps, cross-slope, and a Golf-sized static body envelope. The join count is geometric only: it is not a continuous sweep across the joins, a junction configuration, or a runnable traffic network. No actors were staged and the map SHA-256 was unchanged. Evidence: `Saved/LegacyRoadAudit/20261207T183051Z/audit.log`.

Correctly projected Taborska ulica (OSM 399257975) has nine consecutive clear segments with eight potential joins, roughly 97 m. The development-only `-MappedTaborskaTraffic` fixture fits one continuous 10 km/h spline through those nodes and rechecks asphalt, tyre tracks, cross-slope and static body clearance at 0.5 m intervals before staging the Golf. Both clients must record a grounded baseline and observe it drive over 90 m and stop short of the end. Use `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_golf_pilot -DefinitionId city_hatchback_a -LentTraffic -MappedTaborskaTraffic -ClientMaxFps 30`; append `-WetTraffic` for the wet control. Windows build and script parsing passed. After earlier engine startup timeouts, both noon runs passed the 195-sample screen and both multiplayer observers. The 96.79 m spline finished with 94.01 m dry / 94.09 m wet of server-measured progress, leaving 2.78 m / 2.71 m to the endpoint, with zero impacts. Evidence: `Saved/VehicleSmoke/20261207T210649Z/summary.txt` (dry) and `Saved/VehicleSmoke/20261207T211046Z/summary.txt` (fully wet). This qualifies the single transient spline only, not runtime graph handoffs or crossing traffic. The map hash was unchanged. Both raw Pobreška cesta lanes (OSM 244708054) fail asphalt over the full source edge. The earlier multiplayer fixtures with these street labels were on positive Unreal X; the actual source ways project to negative Unreal X. Their behavior results still stand for the tested geometry, not for those named streets.

### Mapped Taborska: linked-lane multiplayer control

Append `-MappedTaborskaLinked` to the mapped fixture command. It splits the already screened spline into three directed transient lane actors, copying positions and tangents and checking the resulting curve against the full spline to within 1 cm. The server requires two ordered native handoffs with four grounded wheels and forward speed above 1.4 m/s. Both clients must independently witness the moving car just past each seam, then an endpoint stop.

| Noon run | Server handoff speeds | Remaining at stop | Impacts |
| --- | ---: | ---: | ---: |
| Dry (`20261207T213223Z`) | 3.19 / 3.12 m/s | 2.75 m | 0 |
| Fully wet (`20261207T213528Z`) | 2.74 / 2.65 m/s | 2.74 m | 0 |

This qualifies two continuous handoffs on one mapped route. It does not qualify traffic conflicts at an intersection or branch selection between multiple mapped exits. The saved map SHA-256 did not change, and the test ports closed.

### Read-only branch connector survey

Append `-LegacyRoadBranches` to the editor road audit. For an incoming lane with at least two distinct eligible destinations, the audit tries cubic connectors starting at the same cutback on that lane and ending tangent to each outgoing lane. It preserves at least 4 m of each screened source segment, refuses reversals and radii below 5 m, and checks asphalt, tyre clearance, slope and the body envelope every 25 cm or less. Two lanes headed to the same node are not counted as two branches. No actors or routes are placed.

The central Lent survey ran 36 connector trials: 24 cleared and 12 failed minimum radius. Four incoming lanes at two junctions had at least two clear destinations from a common cutback. The straight-lane audit still reported 300 of 430 clear and 163 potential direct joins. Evidence: `Saved/LegacyRoadAudit/20261207T214138Z/audit.log`. The map SHA-256 did not change.

| Original node | Incoming edge | Two clear outgoing edges | Common cutback | Suggested test |
| --- | ---: | --- | ---: | --- |
| 8187 | 15297 | 15299, 15300 | 5 m | First choice: 23.56 m approach, roughly 8.3–8.8 m minimum radii from lane 0. |
| 12327 | 22870 | 22866, 22867 | 5 m | Shorter approach; fallback candidate. |

The audit alone provides static candidates, not player-ready routes. Node 12327 has not been driven.

### Mapped two-exit branch control: node 8187

Run `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_golf_pilot -DefinitionId city_hatchback_a -LentTraffic -MappedBranchTraffic -ClientMaxFps 30`; append `-ReverseBranchOrder` for the companion run, and `-WetTraffic` for fully wet pavement. The server screens the approach and both curved exits before staging, then uses the normal seeded chooser with both exits marked ambient. Reversing the authored list with the same seed exercises the other physical turn; this is not a statistical test of branch distribution. Both clients identify the driven exit independently from the car's replicated position, then verify its endpoint stop.

| Noon run | Chosen edge | Handoff speed | Remaining at stop | Impacts |
| --- | ---: | ---: | ---: | ---: |
| Dry, normal (`20261207T215030Z`) | 15300 | 2.44 m/s | 2.81 m | 0 |
| Dry, reversed (`20261207T215318Z`) | 15299 | 2.44 m/s | 2.82 m | 0 |
| Fully wet, normal (`20261207T215728Z`) | 15300 | 1.92 m/s | 2.78 m | 0 |
| Fully wet, reversed (`20261207T220038Z`) | 15299 | 1.92 m/s | 2.78 m | 0 |

The first dry attempt (`20261207T214707Z`) is not a pass: both clients saw edge 15300, but the inherited server deadline expired while the car was still braking. The successful runs used the mapped fixture's 60 s completion window without relaxing geometry, motion, stop, or impact checks. This covers one car choosing between two legal exits, not priority or interactions with other traffic. Map SHA-256 unchanged; all test ports closed.

### Shared-signal crossing: two-car physics control

 `Marburgum.Vehicles.TrafficSignalCrossing` runs two native Golf controllers on perpendicular straight lanes in an unsaved Chaos world. The approaches share the original signal cycle. Both cars must enter on green, the north–south car must first stop for at least one second with its bumper behind the line, and both must fully clear in order with no overlapping conflict-zone occupancy or impacts.

| Pavement | East–west entry / clear | North–south entry / clear | Minimum red gap | Red hold |
| --- | ---: | ---: | ---: | ---: |
| Dry | 3.33 / 4.62 s | 6.77 / 8.70 s | 0.80 m | 1.68 s |
| Fully wet | 3.55 / 5.10 s | 6.77 / 8.82 s | 0.83 m | 1.25 s |

Evidence: `Saved/Logs/legacy-traffic-crossing-automation.log`. This qualifies the controlled signal sequence, not a loaded Lent junction, multiplayer observation, unsignalized priority, or a junction blocked by a stopped vehicle.

### Read-only mapped signal survey

Append `-LegacyRoadSignals` to the editor road audit. The survey reads the original graph's signal bit and pairs only opposite-axis through paths through the same tagged node. It first requires two screened directed lanes with a nearly straight seam, then re-screens the full chord on loaded Lent every 25 cm or less with the existing asphalt, tyre, slope and body gates. Pairing additionally requires an actual geometric crossing near the original node and 14 m before / 7.5 m after the crossing on both axes. It does not merge separately tagged nodes or infer a signal from a nearby street.

The ±1.28 km survey (`Saved/LegacyRoadAudit/20261207T222421Z/audit.log`) found 195 tagged nodes, 11 through paths worth screening, and nine clear paths. No tagged node had a clear path on both axes, so there were no crossing pairs to stage. This rules out the tested straight, same-node candidates under these gates, not curved paths or split-junction layouts. A two-client run at an original signal location remains blocked on finding and screening both approaches. No actors were placed, the map hash was unchanged, and live traffic remained off.

The separate `-LegacyRoadCurvedSignals` audit tests straight–cubic–straight approaches with 3, 5 and 7 m seam cutbacks, a minimum 5 m radius, and continuous clearance sampling no more than 25 cm apart. It checks same-node pairs and pairs at two directly connected tagged nodes within 20 m. Both axes must cross at an angle with adequate drive-up and exit room; the conflict point must be within 6.5 m of both signal nodes. A split pair would be a geometry candidate, not evidence that the original used one clock for both nodes.

The curved audit (`Saved/LegacyRoadAudit/20261207T223228Z/audit.log`) screened 348 shapes. Twenty-two cleared, covering ten distinct directed paths; 231 missed asphalt, 92 failed radius or forward progress, and three failed cross-slope. No same-node or directly linked split-node site had both axes clear. This does not cover longer chains of junction nodes or other route shapes. No two-car playtest was staged and the map hash was unchanged.

### Mapped multiplayer signal control at junction 7737

`-LegacyRoadFixtureCrossings` surveys original graph junctions that are **not** tagged as signals. The ±1.28 km pass found one straight pair (node 7737, edges 14447→14443 and 40056→14445) and curved pairs at 12 nodes. The straight pair was selected and both fixture lanes were screened again in the dedicated server before the two cars moved. Evidence: `Saved/LegacyRoadAudit/20261207T224359Z/audit.log`.

Run `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_golf_pilot -DefinitionId city_hatchback_a -LentTraffic -TemporarySignalCrossing -ClientMaxFps 30`; append `-WetTraffic` for fully wet pavement. The server stages the Golf and W202 on intersecting approaches and attaches a transient shared signal. After both clients confirm the cars are grounded and stationary, the fixture waits for the start of east–west green before enabling both native controllers. The server requires green entries, a red-side stop, sequential clearance with no overlap, endpoint stops and zero impacts. Both clients independently observe the hold, crossing order and final stops.

| Noon run | W202 gap to red stop line | Recorded hold | Impacts |
| --- | ---: | ---: | ---: |
| Dry (`20261207T224659Z`) | 0.85 m | 1.03 s | 0 |
| Fully wet (`20261207T224832Z`) | 0.81 m | 1.00 s | 0 |

This qualifies a temporary signal on loaded Lent in multiplayer, not an original signal location, unsignalized right-of-way, blocked junctions or live traffic. The map hash was unchanged and both smoke ports closed.

### Live traffic (opt-in, ADR-107)

Start a server with `-MB2LiveTraffic` to keep cars driving the car lane network (ADR-101 to ADR-106) round its players, with the density budget below. It is off by default. `scripts\traffic-soak-windows.ps1` runs a server-only soak with stand-in players (`-Viewers 'x,y;...'`, Unreal cm) and judges the budget fill, moving share, stuck cars, spawn distance and impacts. `scripts\car-lane-drive-windows.ps1` drives five real junctions on the level (ADR-105). `scripts\traffic-clients-windows.ps1` runs a dedicated server with two real clients and judges what they see; traffic cars are sent to players up to 300 m away (ADR-108).

### Traffic density preview (no spawning)

`MarburgumTrafficDensity.h` ports the original car-only zone and time profiles from `population_groups.json` at `f8ae0827`. Verified all 80 weekday/weekend cells against the source. It sums 16 cars times each viewer's zone share, rounds once, and caps at 80. The original Friday 20:00–Sunday 20:00 window affects this car profile only; Marburgum II's pedestrian hours and weather logic are unchanged. Road acceptance follows the original road-density ratio with its 10% floor for eligible roads. The six-attempt ceiling and acceptance calculation are tested policy, not connected to a spawner.

Append `-TrafficBudgetTrace` to the Windows noon traffic smoke command. This reports preview demand from the dedicated server's connected street viewers and current local clock, without creating or removing cars. The dry (`20261207T233532Z`) and fully wet (`20261207T233738Z`) noon signal regression runs both logged 0/8/16 for 0/1/2 viewers, with the connected viewers in residential blocks; both clients also passed the signal observation. Test ports closed and the map stayed unchanged. Automation: `Marburgum.Vehicles.TrafficDensity`, evidence `Saved/Logs/legacy-traffic-density-verified.log`.

Full city import, lane choice across multi-lane roads, original signal placement, unsignalized junction priority, view-aware spawning/despawning and passing remain unqualified. No live traffic was enabled.

In the editor, place a `MarburgumTrafficRoute` and draw its spline at the road surface in the direction of travel. Set a route speed limit in m/s. Place a vehicle facing the direction of the spline and assign its `TrafficRoute` and `TrafficProfile`. Open routes brake to a stop; closed routes loop. A player in the driver’s seat overrides AI. Leave `TrafficRoute` unset for mission and parked cars.

This is a route-following pilot, not city-wide traffic. No Lent routes are enabled by default. It does not choose lanes, negotiate intersections, obey signals, overtake, or spawn vehicles. Validate street clearance and multiplayer visibility on an authored local route before enabling traffic in Lent.

## Dry and wet physics regression

Run `Marburgum.Vehicles.TrafficRoad` in Unreal Automation. It spawns the native Golf II tuning on the same unsaved spline and road geometry twice, drives through the bend, then verifies it yields to a fixed blocker without an impact. Chaos advances at a fixed 1/60 s per engine frame. No level asset is created or modified.

| Condition | Peak before bend | Peak in bend | Closest to blocker | Stop speed | Impacts |
| --- | ---: | ---: | ---: | ---: | ---: |
| Dry | 10.52 m/s | 9.09 m/s | 2.77 m | 0.00 m/s | 0 |
| Fully wet | 9.17 m/s | 7.64 m/s | 2.79 m | 0.00 m/s | 0 |

These are fixture observations, not calibration targets. The car starts exactly at the spline endpoint to guard against zero tangents.

## Lent multiplayer pilot

Run `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_m_177_-221 -DefinitionId city_hatchback_a -LentTraffic` with UE_ROOT set to UE 5.8.4. Append `-WetTraffic` to select `rain_wet`. The runner asserts the server's actual wetness and waits for both observers to record the parked baseline before releasing the development-only spline. No route is saved to Lent.

| Noon run | Server wetness | Travel seen by both clients | Turn | Peak speed | Spline remaining at stop (from vehicle origin) | Impacts |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Dry (`20261207T130418Z`) | 0.000 | 7.33 m | 16.1° | 3.42 m/s | 2.80 m | 0 |
| Fully wet (`20261207T130218Z`) | 1.000 | 7.38 m | 16.4° | 2.92 m/s | 2.76 m | 0 |

Evidence is in `Saved/VehicleSmoke/<run>/summary.txt`. This covers one short courtyard curve and stop, not public traffic placement, junction priorities, or recovery after a moving obstruction.

### Taborska ulica candidate — rejected

The Windows `-LentTraffic -TaborskaTraffic` fixture targets the existing `legacy_lent_golf_pilot` (source `m_34_-111`). It used a positive-X projection of OSM way 399257975, then screened both tyre tracks and swept a static body envelope before assigning the route. The source way actually projects to negative X; see the read-only graph survey above. Both observers recorded their parked baseline, but the centerline trace near (10804, 2434) cm failed the road-surface gate, so no route was assigned (`Saved/VehicleSmoke/20261207T131703Z/summary.txt`).

The read-only collision survey sampled 24 cross-sections over a 20 m-wide band at 0.5 m lateral spacing (`Saved/VehicleSmoke/taborska-survey-20261207T133012Z/server.log`). A pavement-width band meeting the survey's flatness filter did not continue from the parked start through the bend. Do not approve this candidate from its OSM line alone or loosen the clearance gate to make it pass.

### Pobreška cesta — dry and wet multiplayer pass

`scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_golf_pilot -DefinitionId city_hatchback_a -LentTraffic -PobreskaTraffic`; append `-WetTraffic` for fully wet pavement. The fixture fits a lane to loaded collision on positive X. Its original attribution to OSM way 244708054 was incorrect; the verified source way is on negative X. The initial centerline-offset candidate crossed a kerb, so the 61-station lateral survey was used to fit a continuous strip between kerbs. The revised 44.02 m spline passed the server-only screen with 90 samples (`Saved/VehicleSmoke/pobreska-screen-20261207T135146Z/server.log`); the full runner repeats it before temporarily staging the Golf. Motion still waits for both client baselines. No placement or route is saved to Lent.

| Noon run | Both clients observed | Peak speed | Server spline remaining at stop | Impacts |
| --- | ---: | ---: | ---: | ---: |
| Dry (`20261207T135244Z`) | 41.20 m | 5.69 m/s | 2.81 m | 0 |
| Fully wet (`20261207T135447Z`) | 41.23 m | 4.62 m/s | 2.78 m | 0 |

This qualifies a single public-street segment in the development harness, not a live spawn or network of routes.

### Obstruction clearance and restart

Append `-TrafficRecovery` to the Pobreška command above, with or without `-WetTraffic`. This adds a transient server-side collision box at the 24.50 m station. The server requires an unoccupied car to stop and hold for at least 3 s before disabling the blocker's collision, then requires it to drive past the blocker and stop short of the end. Both clients independently verify the intermediate stop, restart past the blocker, and final stop in that order.

| Noon run | Estimated gap at blocker | Server hold | Remaining spline at final stop | Impacts |
| --- | ---: | ---: | ---: | ---: |
| Dry (`20261207T151616Z`) | 2.81 m | 3.04 s | 2.80 m | 0 |
| Fully wet (`20261207T151818Z`) | 2.75 m | 3.03 s | 2.76 m | 0 |

Gap is calculated along the spline using the vehicle collision definition. The blocker was stationary until its collision was switched off. After the crossing fixture was added, the stationary dry control's rendered observer missed the intermediate stop in `20261207T162122Z`, though the server and headless client passed. Both clients passed on the `-ClientMaxFps 30` control in `20261207T162437Z`; this does not establish the cause of the missed observation.

### Moving crossing proxy

Append `-MovingTrafficCrossing` to `-TrafficRecovery`. The box enters the lane while the Golf is approaching, pauses mid-lane until the Golf has held for 3 seconds, then finishes crossing at 0.85 m/s. Collision stays enabled. The server requires the vehicle to remain stopped through partial overlap and continue past the station after the box clears. Both clients independently verify yield, restart, and final stop.

| Noon run | Golf speed when crossing began | Estimated gap at hold | Impacts |
| --- | ---: | ---: | ---: |
| Dry (`20261207T161625Z`) | 3.05 m/s | 2.76 m | 0 |
| Fully wet (`20261207T161848Z`) | 2.74 m/s | 2.74 m | 0 |

The box fixture is a scripted collision proxy, not an animated or replicated pedestrian.

### Native pedestrian crossing

Append `-PedestrianTrafficCrossing -ClientMaxFps 30` to the moving-crossing command. The hazard is a transient, replicated `AMarburgumPedestrian` using ordinary character movement and its pawn capsule. The development fixture supplies walk targets and a pause in the lane instead of using ambient graph routing and dodge decisions. Collision stays enabled. The server requires unchanged vitality and a standing pedestrian, a stable yield, and no restart before capsule clearance. Both clients must observe the pedestrian move laterally by over 2.5 m unharmed, plus the Golf's intermediate stop, restart, and final stop.

| Noon run | Estimated gap at hold | Server hold | Pedestrian vitality on both clients | Impacts |
| --- | ---: | ---: | ---: | ---: |
| Dry (`20261207T171346Z`) | 2.79 m | 3.03 s | 70, unchanged | 0 |
| Fully wet (`20261207T171553Z`) | 2.72 m | 3.01 s | 70, unchanged | 0 |

An earlier dry run (`20261207T170619Z`) passed on the server and headless client, but the rendered observer timed out after starting its phase clock before the second client finished loading. The runner now separates the parked-baseline wait from the active observation deadline without lowering the motion gates. Ambient pedestrian decisions, junction priority, and live traffic mixing remain unqualified.

### Two-car queue: Golf Mk2 behind W202

Run `scripts/vehicle-smoke-windows.ps1 editor -VehicleId legacy_lent_golf_pilot -DefinitionId city_hatchback_a -LentTraffic -PobreskaTraffic -TrafficLeadCar -ClientMaxFps 30`; append `-WetTraffic` for fully wet pavement. The fixture temporarily stages the existing W202 at the 24.50 m station. Once the Golf has stopped short for 3 seconds, the W202 receives the same open spline and pulls away under native AI. The server requires at least a 1.20 m estimated longitudinal gap throughout, no occupied seats, and no impacts on either car. Both clients observe the original stop, pull-away, and second stop in order.

| Noon run | Estimated first stop gap | Estimated final gap | Golf / W202 travel | Impacts |
| --- | ---: | ---: | ---: | ---: |
| Dry (`20261207T172359Z`) | 2.75 m | 2.74 m | 34.18 / 16.39 m | 0 |
| Fully wet (`20261207T172634Z`) | 2.83 m | 2.84 m | 34.13 / 16.43 m | 0 |

Regression after the mapped branch work: dry (`20261207T220724Z`) and fully wet (`20261207T221014Z`) both passed on the dedicated server and both clients. First/final estimated gaps were 2.83/2.76 m dry and 2.76/2.84 m wet; first holds were 3.00/3.01 s, with zero impacts. Both test ports closed and the Lent map hash was unchanged.

This covers single-lane following and queuing behind an AI lead, not merging, cut-ins, emergency braking by the lead, junction priority, or a live traffic rollout. Neither vehicle nor the spline is saved to Lent.
