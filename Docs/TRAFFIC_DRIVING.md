# Traffic driving pilot

Marburgum’s traffic AI uses independent driver presets (Everyday, Agile, Cautious, and Heavy), angle-to-speed curves and reaction-aware braking. These are native calibrations inspired by the separation observed in GTA V Enhanced, not a port of its data or code.

In the editor, place a `MarburgumTrafficRoute` and draw its spline at the road surface in the direction of travel. Set a route speed limit in m/s. Place a vehicle facing the direction of the spline and assign its `TrafficRoute` and `TrafficProfile`. Open routes brake to a stop; closed routes loop. A player in the driver’s seat overrides AI. Leave `TrafficRoute` unset for mission and parked cars.

This is a route-following pilot, not city-wide traffic. No Lent routes are enabled by default. It does not choose lanes, negotiate intersections, obey signals, overtake, or spawn vehicles. Validate corner speed, street clearance, yielding and multiplayer visibility on an authored test route before enabling traffic in Lent.
