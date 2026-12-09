//! The car lane network the traffic pilot drives (ADR-101, traffic audit 2026-12-07 A-06, A-11, A-15).
//!
//! Built from the same OpenStreetMap extract as the paving, with the paving's own carriageway widths
//! (`classify_way`), so a lane lies on the asphalt this tool lays. The original game's road graph came
//! from a different extract and missed the asphalt on 29 % of its lanes.
//!
//! - **Roads.** Ways a car drives (motorway to living street, and their links), not service roads, not
//!   tunnels, not ways closed to motor vehicles. Bridges are kept and flagged: the deck is a building of
//!   the level, so the game finds its height there.
//! - **Segments.** Ways are split where car ways meet, at their ends and at signals, and runs that only
//!   continue one another (same class, width, lanes, limit, bridge) are merged back into one segment.
//! - **Lanes.** Right-hand traffic. `lanes`, `lanes:forward` and `lanes:backward` split the mapped
//!   carriageway evenly; one lane each way by default, one for a one-way street. Each lane is the
//!   centre line offset to its own lane centre, trimmed back from a junction so a connector has room.
//! - **Connectors.** At a junction every incoming lane joins the lanes of the other roads it may turn
//!   into: a cubic from lane end to lane start, its tightest radius recorded. No U-turns. OSM turn
//!   restrictions (`no_*`, `only_*`, via a node) are honoured.
//! - **Signals.** `highway=traffic_signals` on a junction node, or within `APPROACH_M` of one, stops the
//!   incoming lanes of that junction; elsewhere it is a signalled crossing on its own (A-11). A
//!   junction's approaches are split into two phases by heading, not by compass (A-04).
//!
//! The output is `lent_car_lanes.json` in plan metres (x east, y south of Stari most), with the source
//! digest and a summary: dead ends, the largest strongly connected share, tight connectors.

use crate::osm::{Osm, Pt, Tags};
use serde_json::{json, Value};
use std::collections::{HashMap, HashSet};

/// A lane end within this of the square's edge leaves the map: traffic enters and leaves there.
pub const BOUNDARY_M: f64 = 25.0;
/// A signal this close to a junction node belongs to that junction (an approach stop line).
pub const APPROACH_M: f64 = 30.0;
/// Lanes stop this far short of a signalled crossing node, for the crosswalk.
pub const CROSSING_SETBACK_M: f64 = 2.5;
/// Beyond the widest road meeting at a junction, lanes stop this much further back.
pub const JUNCTION_MARGIN_M: f64 = 1.5;
/// A trimmed end never eats more than this share of its segment.
pub const MAX_TRIM_SHARE: f64 = 0.45;
/// Connectors tighter than this are flagged (audit rule: radius at least 5 m).
pub const MIN_RADIUS_M: f64 = 5.0;
/// Turns sharper than this are U-turns and are not connected.
pub const MAX_TURN_DEG: f64 = 150.0;
/// Turns within this of straight ahead are "straight".
pub const STRAIGHT_DEG: f64 = 30.0;
/// Where two roads meet end to end without continuing one another (a width or limit change, a kink).
pub const DEGREE_TWO_SETBACK_M: f64 = 3.0;
/// Lane points are at most this far apart, so the ground file follows a road's rise and fall (a bridge's crest).
pub const MAX_POINT_SPACING_M: f64 = 8.0;
/// Points along a connector.
const CONNECTOR_POINTS: usize = 9;

fn tag<'a>(t: &'a Tags, k: &str) -> Option<&'a str> {
    t.get(k).map(String::as_str)
}

fn dist(a: Pt, b: Pt) -> f64 {
    ((a[0] - b[0]).powi(2) + (a[1] - b[1]).powi(2)).sqrt()
}

fn sub(a: Pt, b: Pt) -> Pt {
    [a[0] - b[0], a[1] - b[1]]
}

fn unit(v: Pt) -> Pt {
    let l = (v[0] * v[0] + v[1] * v[1]).sqrt();
    if l < 1e-9 { [0.0, 0.0] } else { [v[0] / l, v[1] / l] }
}

/// The driver's right of a heading. Plan y runs south, so right of east (1, 0) is south (0, 1).
fn right_of(d: Pt) -> Pt {
    [-d[1], d[0]]
}

/// Signed turn from heading `a` to heading `b`, degrees, positive to the right.
fn turn_deg(a: Pt, b: Pt) -> f64 {
    let cross = a[0] * b[1] - a[1] * b[0];
    let dot = a[0] * b[0] + a[1] * b[1];
    cross.atan2(dot).to_degrees()
}

fn length(line: &[Pt]) -> f64 {
    line.windows(2).map(|w| dist(w[0], w[1])).sum()
}

/// The polyline between `from` and `length - to` metres along it.
fn trim(line: &[Pt], from: f64, to: f64) -> Vec<Pt> {
    let total = length(line);
    let (a, b) = (from.max(0.0), (total - to.max(0.0)).max(from.max(0.0) + 1e-3));
    let at = |s: f64| {
        let mut run = 0.0;
        for w in line.windows(2) {
            let l = dist(w[0], w[1]);
            if run + l >= s && l > 1e-9 {
                let t = (s - run) / l;
                return [w[0][0] + (w[1][0] - w[0][0]) * t, w[0][1] + (w[1][1] - w[0][1]) * t];
            }
            run += l;
        }
        *line.last().unwrap()
    };
    let mut out = vec![at(a)];
    let mut run = 0.0;
    for w in line.windows(2) {
        run += dist(w[0], w[1]);
        if run > a + 1e-6 && run < b - 1e-6 {
            out.push(w[1]);
        }
    }
    out.push(at(b));
    out
}

/// The polyline moved `d` to the right (negative: left), with mitred corners kept within 2 d.
fn offset(line: &[Pt], d: f64) -> Vec<Pt> {
    let n = line.len();
    (0..n)
        .map(|i| {
            let before = if i > 0 { Some(unit(sub(line[i], line[i - 1]))) } else { None };
            let after = if i + 1 < n { Some(unit(sub(line[i + 1], line[i]))) } else { None };
            let (normal, scale) = match (before, after) {
                (Some(a), Some(b)) => {
                    let m = unit([right_of(a)[0] + right_of(b)[0], right_of(a)[1] + right_of(b)[1]]);
                    let c = (m[0] * right_of(a)[0] + m[1] * right_of(a)[1]).max(0.5);
                    (m, 1.0 / c)
                }
                (Some(a), None) | (None, Some(a)) => (right_of(a), 1.0),
                (None, None) => ([0.0, 0.0], 0.0),
            };
            [line[i][0] + normal[0] * d * scale, line[i][1] + normal[1] * d * scale]
        })
        .collect()
}

fn round_pt(p: Pt) -> Value {
    json!([(p[0] * 100.0).round() / 100.0, (p[1] * 100.0).round() / 100.0])
}

/// The polyline with points added so none are more than `max` apart.
fn densify(line: &[Pt], max: f64) -> Vec<Pt> {
    let mut out = vec![line[0]];
    for w in line.windows(2) {
        let pieces = (dist(w[0], w[1]) / max).ceil().max(1.0) as usize;
        for k in 1..=pieces {
            let t = k as f64 / pieces as f64;
            out.push([w[0][0] + (w[1][0] - w[0][0]) * t, w[0][1] + (w[1][1] - w[0][1]) * t]);
        }
    }
    out
}

/// Distance along a polyline to the point on it nearest p.
fn along(line: &[Pt], p: Pt) -> f64 {
    let (mut best, mut best_d, mut run) = (0.0, f64::INFINITY, 0.0);
    for w in line.windows(2) {
        let l = dist(w[0], w[1]);
        if l > 1e-9 {
            let t = (((p[0] - w[0][0]) * (w[1][0] - w[0][0]) + (p[1] - w[0][1]) * (w[1][1] - w[0][1])) / (l * l)).clamp(0.0, 1.0);
            let d = dist(p, [w[0][0] + (w[1][0] - w[0][0]) * t, w[0][1] + (w[1][1] - w[0][1]) * t]);
            if d < best_d {
                best_d = d;
                best = run + t * l;
            }
        }
        run += l;
    }
    best
}

/// What a car way is, or None if cars do not use it.
#[derive(Clone, Debug, PartialEq)]
pub struct RoadKind {
    pub highway: String,
    pub width: f64,
    /// +1 one-way along the way, -1 against it, 0 both ways.
    pub oneway: i8,
    pub forward: u32,
    pub backward: u32,
    pub speed_kmh: f64,
    pub bridge: bool,
}

pub fn road_kind(t: &Tags) -> Option<RoadKind> {
    let hw = tag(t, "highway")?;
    let carries_cars = matches!(
        hw,
        "motorway" | "trunk" | "primary" | "secondary" | "tertiary" | "unclassified" | "residential" | "living_street"
    ) || (hw.ends_with("_link") && hw != "busway");
    if !carries_cars || tag(t, "area") == Some("yes") || tag(t, "tunnel").is_some_and(|v| v != "no") {
        return None;
    }
    let closed = |k: &str| tag(t, k).is_some_and(|v| matches!(v, "no" | "private" | "agricultural" | "forestry" | "delivery"));
    if closed("access") || closed("motor_vehicle") || closed("motorcar") || closed("vehicle") {
        return None;
    }
    let bridge = tag(t, "bridge").is_some_and(|b| b != "no");
    // The paving's own width: classify_way skips bridges, so ask it about the road without the bridge.
    let mut plain = t.clone();
    plain.remove("bridge");
    plain.remove("layer");
    let crate::WayKind::Carriageway { width, .. } = crate::classify_way(&plain) else { return None };
    let oneway = match tag(t, "oneway") {
        Some("yes" | "1" | "true") => 1,
        Some("-1" | "reverse") => -1,
        Some("no") => 0,
        _ if matches!(tag(t, "junction"), Some("roundabout" | "circular")) => 1,
        _ => 0,
    };
    let count = |k: &str| tag(t, k).and_then(|v| v.parse::<u32>().ok()).filter(|n| (1..=6).contains(n));
    let total = count("lanes");
    let (forward, backward) = match oneway {
        0 => match (count("lanes:forward"), count("lanes:backward")) {
            (Some(f), Some(b)) => (f, b),
            (Some(f), None) => (f, total.map_or(1, |n| n.saturating_sub(f).max(1))),
            (None, Some(b)) => (total.map_or(1, |n| n.saturating_sub(b).max(1)), b),
            (None, None) => {
                let half = total.map_or(1, |n| (n / 2).max(1));
                (half, half)
            }
        },
        // Against the way: the lanes run backward along it, and the segment is reversed below.
        -1 => (0, total.unwrap_or(1)),
        _ => (total.unwrap_or(1), 0),
    };
    let speed_kmh = tag(t, "maxspeed")
        .and_then(|v| v.trim().trim_end_matches("km/h").trim().parse::<f64>().ok())
        .filter(|s| *s >= 5.0 && *s <= 130.0)
        .unwrap_or(match hw {
            "living_street" => 10.0,
            "motorway" => 130.0,
            _ => 50.0, // Slovenian built-up area
        });
    Some(RoadKind { highway: hw.to_string(), width, oneway, forward, backward, speed_kmh, bridge })
}

/// A road between two nodes that are junctions, ends, boundaries or signals.
#[derive(Clone, Debug)]
struct Segment {
    ways: Vec<i64>,
    nodes: Vec<i64>,
    pts: Vec<Pt>,
    kind: RoadKind,
}

impl Segment {
    fn reversed(&self) -> Segment {
        let mut s = self.clone();
        s.nodes.reverse();
        s.pts.reverse();
        s.kind.oneway = -s.kind.oneway;
        std::mem::swap(&mut s.kind.forward, &mut s.kind.backward);
        s
    }

    /// Whether two segments carry the same road on (oriented consistently).
    fn continues(&self, other: &Segment) -> bool {
        self.kind == other.kind
    }
}

/// One turn restriction: from a way, via a node, to a way.
#[derive(Clone, Debug)]
pub struct Restriction {
    pub from: i64,
    pub via: i64,
    pub to: i64,
    pub only: bool,
}

/// Turn restrictions from the extract's relations (`type=restriction`, via a node).
pub fn restrictions(text: &str) -> Vec<Restriction> {
    let Ok(root) = serde_json::from_str::<Value>(text) else { return Vec::new() };
    let mut out = Vec::new();
    for e in root["elements"].as_array().into_iter().flatten() {
        if e["type"] != "relation" || e["tags"]["type"] != "restriction" {
            continue;
        }
        let Some(kind) = e["tags"]["restriction"].as_str().or(e["tags"]["restriction:motorcar"].as_str()) else { continue };
        let (mut from, mut via, mut to) = (None, None, None);
        for m in e["members"].as_array().into_iter().flatten() {
            match (m["role"].as_str(), m["type"].as_str()) {
                (Some("from"), Some("way")) => from = m["ref"].as_i64(),
                (Some("via"), Some("node")) => via = m["ref"].as_i64(),
                (Some("to"), Some("way")) => to = m["ref"].as_i64(),
                _ => {}
            }
        }
        if let (Some(from), Some(via), Some(to)) = (from, via, to) {
            if kind.starts_with("no_") || kind.starts_with("only_") {
                out.push(Restriction { from, via, to, only: kind.starts_with("only_") });
            }
        }
    }
    out
}

#[derive(Clone, Debug)]
pub struct Lane {
    pub id: usize,
    pub segment: usize,
    /// True when the lane runs along its segment's node order.
    pub along: bool,
    /// 0 is the leftmost lane of its direction.
    pub index: u32,
    pub of: u32,
    pub from_node: i64,
    pub to_node: i64,
    pub ways: Vec<i64>,
    pub pts: Vec<Pt>,
    pub width: f64,
    pub speed_kmh: f64,
    pub highway: String,
    pub bridge: bool,
    pub enters: bool,
    pub leaves: bool,
    /// Shorter than MIN_LANE_M and folded into the connectors through it (ADR-107): nothing drives it as a lane.
    pub folded: bool,
}

#[derive(Clone, Debug)]
pub struct Connector {
    pub id: usize,
    pub node: i64,
    pub from: usize,
    pub to: usize,
    pub turn: &'static str,
    pub pts: Vec<Pt>,
    pub min_radius: f64,
    /// The junction nodes it passes: one, or more where it was folded through a short lane.
    pub nodes: Vec<i64>,
    /// Connectors through the same junction whose path crosses this one's or joins the same lane.
    pub conflicts: Vec<usize>,
    /// Those of them this one gives way to (ADR-106).
    pub yields_to: Vec<usize>,
}

#[derive(Clone, Debug)]
pub struct Signal {
    pub node: i64,
    pub at: Pt,
    pub kind: &'static str,
    pub junction: i64,
    /// Incoming lane and its phase (0 or 1).
    /// Incoming lane, its phase (0 or 1) and where along it the stop line is (metres from its start).
    pub stops: Vec<(usize, u8, f64)>,
}

#[derive(Default, Debug)]
pub struct Network {
    pub lanes: Vec<Lane>,
    pub connectors: Vec<Connector>,
    pub signals: Vec<Signal>,
    pub restrictions_applied: usize,
    pub restrictions_unmatched: usize,
}

fn bezier(p0: Pt, d0: Pt, p3: Pt, d3: Pt) -> (Vec<Pt>, f64) {
    let h = dist(p0, p3) * 0.4;
    let p1 = [p0[0] + d0[0] * h, p0[1] + d0[1] * h];
    let p2 = [p3[0] - d3[0] * h, p3[1] - d3[1] * h];
    let mut pts = Vec::with_capacity(CONNECTOR_POINTS);
    let mut min_radius = f64::INFINITY;
    for i in 0..CONNECTOR_POINTS {
        let t = i as f64 / (CONNECTOR_POINTS - 1) as f64;
        let u = 1.0 - t;
        let point = |k: usize| [p0, p1, p2, p3][k];
        let p = [
            u * u * u * p0[0] + 3.0 * u * u * t * p1[0] + 3.0 * u * t * t * p2[0] + t * t * t * p3[0],
            u * u * u * p0[1] + 3.0 * u * u * t * p1[1] + 3.0 * u * t * t * p2[1] + t * t * t * p3[1],
        ];
        let d1: Pt = std::array::from_fn(|c| {
            3.0 * u * u * (point(1)[c] - point(0)[c]) + 6.0 * u * t * (point(2)[c] - point(1)[c]) + 3.0 * t * t * (point(3)[c] - point(2)[c])
        });
        let d2: Pt = std::array::from_fn(|c| {
            6.0 * u * (point(2)[c] - 2.0 * point(1)[c] + point(0)[c]) + 6.0 * t * (point(3)[c] - 2.0 * point(2)[c] + point(1)[c])
        });
        let speed = (d1[0] * d1[0] + d1[1] * d1[1]).sqrt();
        let cross = (d1[0] * d2[1] - d1[1] * d2[0]).abs();
        if speed > 1e-6 && cross > 1e-9 {
            min_radius = min_radius.min(speed.powi(3) / cross);
        }
        pts.push(p);
    }
    (pts, min_radius)
}

/// Builds the network from an extract; `half` is the square's half side (plan metres).
pub fn build(osm: &Osm, restrictions_in: &[Restriction], half: f64) -> Network {
    // ---- Car ways and where they meet ----
    // Each car way clipped to the square: the paving ends at its edge, and a lane that reaches the edge is where
    // traffic enters or leaves the map. A cut gets a new (negative) node on the edge.
    let inside = |p: Pt| p[0].abs() <= half && p[1].abs() <= half;
    let edge = |a: Pt, b: Pt| {
        // a inside, b outside: bisect to the edge.
        let (mut lo, mut hi) = (0.0, 1.0);
        for _ in 0..40 {
            let mid = 0.5 * (lo + hi);
            if inside([a[0] + (b[0] - a[0]) * mid, a[1] + (b[1] - a[1]) * mid]) { lo = mid } else { hi = mid }
        }
        [a[0] + (b[0] - a[0]) * lo, a[1] + (b[1] - a[1]) * lo]
    };
    struct Run<'a> {
        way: &'a crate::osm::Way,
        kind: RoadKind,
        nodes: Vec<i64>,
        pts: Vec<Pt>,
    }
    let mut runs: Vec<Run> = Vec::new();
    let mut cut_id = -1i64;
    for w in &osm.ways {
        let Some(kind) = road_kind(&w.tags) else { continue };
        let (mut nodes, mut pts): (Vec<i64>, Vec<Pt>) = (Vec::new(), Vec::new());
        for i in 0..w.pts.len() {
            let p = w.pts[i];
            if inside(p) {
                if nodes.is_empty() && i > 0 {
                    nodes.push(cut_id);
                    pts.push(edge(p, w.pts[i - 1]));
                    cut_id -= 1;
                }
                nodes.push(w.node_ids[i]);
                pts.push(p);
            } else if !nodes.is_empty() {
                nodes.push(cut_id);
                pts.push(edge(w.pts[i - 1], p));
                cut_id -= 1;
                runs.push(Run { way: w, kind: kind.clone(), nodes: std::mem::take(&mut nodes), pts: std::mem::take(&mut pts) });
            }
        }
        if nodes.len() >= 2 {
            runs.push(Run { way: w, kind, nodes, pts });
        }
    }
    runs.retain(|r| r.nodes.len() >= 2 && length(&r.pts) > 0.5);
    let mut uses: HashMap<i64, usize> = HashMap::new();
    let mut at: HashMap<i64, Pt> = HashMap::new();
    for r in &runs {
        for (i, (&n, &p)) in r.nodes.iter().zip(&r.pts).enumerate() {
            *uses.entry(n).or_default() += if i == 0 || i + 1 == r.nodes.len() { 2 } else { 1 };
            at.insert(n, p);
        }
    }
    let signal_nodes: HashMap<i64, bool> = osm
        .nodes
        .iter()
        .filter(|n| at.contains_key(&n.id))
        .filter_map(|n| {
            let junction_signal = tag(&n.tags, "highway") == Some("traffic_signals");
            let crossing_signal = tag(&n.tags, "crossing") == Some("traffic_signals")
                || tag(&n.tags, "crossing:signals") == Some("yes");
            (junction_signal || crossing_signal).then_some((n.id, junction_signal))
        })
        .collect();
    // Road pieces meeting at each node (an end counts one, a pass two): three or more is a junction. A junction
    // signal on a node that is not a junction but within APPROACH_M of one is that junction's approach light: it does
    // not split the road (that left lanes under a metre long between it and the junction, which nothing can drive);
    // it puts a stop line on the lane running into the junction instead.
    let mut pieces: HashMap<i64, usize> = HashMap::new();
    for r in &runs {
        for (i, &n) in r.nodes.iter().enumerate() {
            *pieces.entry(n).or_default() += if i == 0 || i + 1 == r.nodes.len() { 1 } else { 2 };
        }
    }
    let approach: HashMap<i64, i64> = signal_nodes
        .iter()
        .filter(|(n, &junction_signal)| junction_signal && pieces.get(n).copied().unwrap_or(0) < 3)
        .filter_map(|(&n, _)| {
            pieces
                .iter()
                .filter(|(_, &d)| d >= 3)
                .map(|(&j, _)| (j, dist(at[&j], at[&n])))
                .filter(|(_, d)| *d <= APPROACH_M)
                .min_by(|a, b| a.1.total_cmp(&b.1).then(a.0.cmp(&b.0)))
                .map(|(j, _)| (n, j))
        })
        .collect();
    let split = |n: i64| uses.get(&n).copied().unwrap_or(0) >= 2 || (signal_nodes.contains_key(&n) && !approach.contains_key(&n));

    // ---- Segments: split at every meeting, then merge plain continuations ----
    let mut segments: Vec<Segment> = Vec::new();
    for r in &runs {
        let kind = &r.kind;
        let mut start = 0;
        for i in 1..r.nodes.len() {
            if split(r.nodes[i]) || i + 1 == r.nodes.len() {
                let seg = Segment {
                    ways: vec![r.way.id],
                    nodes: r.nodes[start..=i].to_vec(),
                    pts: r.pts[start..=i].to_vec(),
                    kind: kind.clone(),
                };
                segments.push(if kind.oneway < 0 { seg.reversed() } else { seg });
                start = i;
            }
        }
    }
    let boundary = |p: Pt| p[0].abs() > half - BOUNDARY_M || p[1].abs() > half - BOUNDARY_M;
    loop {
        let mut ends: HashMap<i64, Vec<usize>> = HashMap::new();
        for (i, s) in segments.iter().enumerate() {
            ends.entry(s.nodes[0]).or_default().push(i);
            ends.entry(*s.nodes.last().unwrap()).or_default().push(i);
        }
        let mut order: Vec<i64> = ends.keys().copied().collect();
        order.sort_unstable();
        let candidate = order.into_iter().find_map(|node| {
            let list = &ends[&node];
            if list.len() != 2 || list[0] == list[1] || (signal_nodes.contains_key(&node) && !approach.contains_key(&node)) || boundary(at[&node]) {
                return None;
            }
            let (a, b) = (&segments[list[0]], &segments[list[1]]);
            // Orient a to end at the node and b to start there.
            let a = if *a.nodes.last().unwrap() == node { a.clone() } else { a.reversed() };
            let b = if b.nodes[0] == node { b.clone() } else { b.reversed() };
            // A one-way pair only merges head to tail; reversing a one-way flips its direction.
            if a.kind.oneway < 0 || b.kind.oneway < 0 || !a.continues(&b) {
                return None;
            }
            Some((list[0], list[1], a, b))
        });
        let Some((ia, ib, a, b)) = candidate else { break };
        let mut merged = a.clone();
        merged.nodes.extend(b.nodes.iter().skip(1));
        merged.pts.extend(b.pts.iter().skip(1));
        for w in &b.ways {
            if !merged.ways.contains(w) {
                merged.ways.push(*w);
            }
        }
        let (lo, hi) = (ia.min(ib), ia.max(ib));
        segments.swap_remove(hi);
        segments.swap_remove(lo);
        segments.push(merged);
    }

    // ---- Degrees and setbacks ----
    let mut degree: HashMap<i64, usize> = HashMap::new();
    let mut widest: HashMap<i64, f64> = HashMap::new();
    for s in &segments {
        for n in [s.nodes[0], *s.nodes.last().unwrap()] {
            *degree.entry(n).or_default() += 1;
            let w = widest.entry(n).or_default();
            *w = w.max(s.kind.width / 2.0);
        }
    }
    let setback = |n: i64| -> f64 {
        match degree.get(&n).copied().unwrap_or(0) {
            // A right turn's radius is about the setback less the lane's offset, so this keeps it near MIN_RADIUS_M.
            d if d >= 3 => widest[&n] + JUNCTION_MARGIN_M.max(MIN_RADIUS_M),
            _ if signal_nodes.contains_key(&n) && !approach.contains_key(&n) => CROSSING_SETBACK_M,
            2 => DEGREE_TWO_SETBACK_M, // two roads that do not quite continue each other
            _ => 0.0,
        }
    };

    // ---- Lanes ----
    let mut net = Network::default();
    for (si, s) in segments.iter().enumerate() {
        let len = length(&s.pts);
        if len < 1.0 {
            continue;
        }
        let (n0, n1) = (s.nodes[0], *s.nodes.last().unwrap());
        let cut0 = setback(n0).min(len * MAX_TRIM_SHARE);
        let cut1 = setback(n1).min(len * MAX_TRIM_SHARE);
        let centre = trim(&s.pts, cut0, cut1);
        let total = s.kind.forward + s.kind.backward;
        let w = s.kind.width / total as f64;
        for (along, count, other) in [(true, s.kind.forward, s.kind.backward), (false, s.kind.backward, s.kind.forward)] {
            let line: Vec<Pt> = if along { centre.clone() } else { centre.iter().rev().copied().collect() };
            for i in 0..count {
                let d = -s.kind.width / 2.0 + (other + i) as f64 * w + w / 2.0;
                let pts = densify(&offset(&line, d), MAX_POINT_SPACING_M);
                let (from_node, to_node) = if along { (n0, n1) } else { (n1, n0) };
                let id = net.lanes.len();
                net.lanes.push(Lane {
                    id,
                    segment: si,
                    along,
                    index: i,
                    of: count,
                    from_node,
                    to_node,
                    ways: s.ways.clone(),
                    folded: false,
                    enters: boundary(at[&from_node]),
                    leaves: boundary(at[&to_node]),
                    pts,
                    width: w,
                    speed_kmh: s.kind.speed_kmh,
                    highway: s.kind.highway.clone(),
                    bridge: s.kind.bridge,
                });
            }
        }
    }

    // ---- Connectors ----
    let mut incoming: HashMap<i64, Vec<usize>> = HashMap::new();
    let mut outgoing: HashMap<i64, Vec<usize>> = HashMap::new();
    for l in &net.lanes {
        incoming.entry(l.to_node).or_default().push(l.id);
        outgoing.entry(l.from_node).or_default().push(l.id);
    }
    let heading_end = |l: &Lane| unit(sub(l.pts[l.pts.len() - 1], l.pts[l.pts.len() - 2]));
    let heading_start = |l: &Lane| unit(sub(l.pts[1], l.pts[0]));
    let mut nodes: Vec<i64> = incoming.keys().copied().collect();
    nodes.sort_unstable();
    for node in nodes {
        let ins = &incoming[&node];
        let Some(outs) = outgoing.get(&node) else { continue };
        // Per incoming road (segment + direction) and outgoing road, the lane pairs.
        let mut roads_in: Vec<(usize, bool)> = ins.iter().map(|&l| (net.lanes[l].segment, net.lanes[l].along)).collect();
        roads_in.sort_unstable();
        roads_in.dedup();
        let mut roads_out: Vec<(usize, bool)> = outs.iter().map(|&l| (net.lanes[l].segment, net.lanes[l].along)).collect();
        roads_out.sort_unstable();
        roads_out.dedup();
        for &(sin, ain) in &roads_in {
            let in_lanes: Vec<usize> = ins.iter().copied().filter(|&l| net.lanes[l].segment == sin && net.lanes[l].along == ain).collect();
            let in_ways = &segments[sin].ways;
            let only: Vec<i64> = restrictions_in
                .iter()
                .filter(|r| r.only && r.via == node && in_ways.contains(&r.from))
                .map(|r| r.to)
                .collect();
            for &(sout, aout) in &roads_out {
                // No U-turn back down the same road; a ring that comes round to itself continues.
                if sout == sin && aout != ain {
                    continue;
                }
                let out_ways = &segments[sout].ways;
                let banned = restrictions_in.iter().any(|r| !r.only && r.via == node && in_ways.contains(&r.from) && out_ways.contains(&r.to));
                let not_only = !only.is_empty() && !only.iter().any(|t| out_ways.contains(t));
                if banned || not_only {
                    net.restrictions_applied += 1;
                    continue;
                }
                let out_lanes: Vec<usize> = outs.iter().copied().filter(|&l| net.lanes[l].segment == sout && net.lanes[l].along == aout).collect();
                let angle = turn_deg(heading_end(&net.lanes[in_lanes[0]]), heading_start(&net.lanes[out_lanes[0]]));
                if angle.abs() > MAX_TURN_DEG {
                    continue;
                }
                let (n, m) = (in_lanes.len(), out_lanes.len());
                let mut pairs: Vec<(usize, usize)> = Vec::new();
                let turn = if angle.abs() <= STRAIGHT_DEG {
                    for i in 0..n {
                        pairs.push((i, i * m / n));
                    }
                    for j in 0..m {
                        pairs.push((j * n / m, j));
                    }
                    "straight"
                } else if angle < 0.0 {
                    pairs.push((0, 0));
                    "left"
                } else {
                    pairs.push((n - 1, m - 1));
                    "right"
                };
                pairs.sort_unstable();
                pairs.dedup();
                for (i, j) in pairs {
                    let (a, b) = (&net.lanes[in_lanes[i]], &net.lanes[out_lanes[j]]);
                    let (pts, min_radius) = bezier(*a.pts.last().unwrap(), heading_end(a), b.pts[0], heading_start(b));
                    let id = net.connectors.len();
                    net.connectors.push(Connector { id, node, from: a.id, to: b.id, turn, pts, min_radius, nodes: vec![node], conflicts: Vec::new(), yields_to: Vec::new() });
                }
            }
        }
    }
    let lane_ways: HashSet<i64> = net.lanes.iter().flat_map(|l| l.ways.iter().copied()).collect();
    net.restrictions_unmatched = restrictions_in
        .iter()
        .filter(|r| !(lane_ways.contains(&r.from) && lane_ways.contains(&r.to) && incoming.contains_key(&r.via)))
        .count();

    // ---- Signals ----
    let junctions: Vec<i64> = degree.iter().filter(|(_, &d)| d >= 3).map(|(&n, _)| n).collect();
    let mut signals: Vec<(i64, bool)> = signal_nodes.iter().map(|(&n, &j)| (n, j)).collect();
    signals.sort_unstable();
    for (node, is_junction_signal) in signals {
        let p = at[&node];
        let nearest = junctions
            .iter()
            .map(|&j| (j, dist(at[&j], p)))
            .filter(|(_, d)| *d <= APPROACH_M)
            .min_by(|a, b| a.1.total_cmp(&b.1));
        if let Some(&j) = approach.get(&node) {
            // The lanes through the light towards its junction stop just before it.
            let stops: Vec<(usize, u8, f64)> = net
                .lanes
                .iter()
                .filter(|l| l.to_node == j && segments[l.segment].nodes.contains(&node))
                .map(|l| (l.id, 0, (along(&l.pts, p) - CROSSING_SETBACK_M).max(0.5)))
                .collect();
            net.signals.push(Signal { node, at: p, kind: "junction_approach", junction: j, stops });
            continue;
        }
        let (kind, junction) = match (degree.get(&node).copied().unwrap_or(0) >= 3, is_junction_signal, nearest) {
            (true, _, _) => ("junction", node),
            (false, true, Some((j, _))) => ("junction_approach", j),
            _ => ("crossing", node),
        };
        let stops: Vec<usize> = incoming.get(&node).cloned().unwrap_or_default();
        net.signals.push(Signal { node, at: p, kind, junction, stops: stops.into_iter().map(|l| (l, 0, length(&net.lanes[l].pts))).collect() });
    }
    // Two phases per junction, by approach heading: approaches within 45 degrees of the first approach's
    // axis (either way along it) share its phase, the rest take the other (audit A-04: not by compass).
    let mut by_junction: HashMap<i64, Vec<usize>> = HashMap::new();
    for (i, s) in net.signals.iter().enumerate() {
        if s.kind != "crossing" {
            by_junction.entry(s.junction).or_default().push(i);
        }
    }
    for list in by_junction.values() {
        let mut axis: Option<Pt> = None;
        for &si in list {
            for k in 0..net.signals[si].stops.len() {
                let lane = &net.lanes[net.signals[si].stops[k].0];
                let h = heading_end(lane);
                let reference = *axis.get_or_insert(h);
                let along = (h[0] * reference[0] + h[1] * reference[1]).abs();
                net.signals[si].stops[k].1 = if along >= std::f64::consts::FRAC_1_SQRT_2 { 0 } else { 1 };
            }
        }
    }
    // ---- Short lanes (ADR-107) ----
    // The pilot joins only routes MIN_LANE_M or longer. A shorter lane (between two junction nodes a few metres apart:
    // a dual carriageway's gap, an offset junction) would end every way through it, so it is folded: each connector
    // into it and each out of it become one connector past it, and a light that stopped it stops the lanes before it.
    fold_short_lanes(&mut net);

    // ---- Right of way (ADR-106, audit A-02) ----    // Two connectors through one junction conflict when their paths cross or they join the same lane. Who gives way:
    // at a light the phases keep them apart, and within one phase a left turn yields; elsewhere a give-way or stop
    // sign on the approach yields, then the lesser road, then between equal roads the one with the other on its right
    // (the right-hand rule), and a left turn yields to oncoming traffic.
    let mut phase_of: HashMap<(i64, usize), u8> = HashMap::new();
    for s in &net.signals {
        if s.kind == "crossing" {
            continue;
        }
        for &(lane, phase, _) in &s.stops {
            phase_of.insert((s.junction, lane), phase);
        }
    }
    let signs: HashMap<i64, Pt> = osm
        .nodes
        .iter()
        .filter(|n| matches!(tag(&n.tags, "highway"), Some("give_way" | "stop")))
        .map(|n| (n.id, n.at))
        .collect();
    let signed = |lane: &Lane| -> bool {
        segments[lane.segment].nodes.iter().any(|n| signs.get(n).is_some_and(|p| dist(*p, at[&lane.to_node]) <= APPROACH_M))
    };
    let rank = |lane: &Lane| -> i32 {
        let class = match lane.highway.trim_end_matches("_link") {
            "motorway" => 7,
            "trunk" => 6,
            "primary" => 5,
            "secondary" => 4,
            "tertiary" => 3,
            "unclassified" => 2,
            "residential" => 1,
            _ => 0,
        };
        if signed(lane) { class - 100 } else { class }
    };
    let crosses = |a: &[Pt], b: &[Pt]| {
        a.windows(2).any(|s| {
            b.windows(2).any(|t| {
                let (r, q) = (sub(s[1], s[0]), sub(t[1], t[0]));
                let den = r[0] * q[1] - r[1] * q[0];
                if den.abs() < 1e-12 {
                    return false;
                }
                let w = sub(t[0], s[0]);
                let u = (w[0] * q[1] - w[1] * q[0]) / den;
                let v = (w[0] * r[1] - w[1] * r[0]) / den;
                u > 1e-6 && u < 1.0 - 1e-6 && v > 1e-6 && v < 1.0 - 1e-6
            })
        })
    };
    let mut at_node: HashMap<i64, Vec<usize>> = HashMap::new();
    for c in &net.connectors {
        for &node in &c.nodes {
            at_node.entry(node).or_default().push(c.id);
        }
    }
    let mut pairs: Vec<(usize, usize, bool)> = Vec::new();
    // Each pair once, at the first junction (in node order) both pass: a connector folded through a short lane passes
    // two or more, and judging the pair at each could make each give way to the other.
    let mut judged: HashSet<(usize, usize)> = HashSet::new();
    let mut junction_nodes: Vec<i64> = at_node.keys().copied().collect();
    junction_nodes.sort_unstable();
    for node in junction_nodes {
        let list = &at_node[&node];
        for (i, &a) in list.iter().enumerate() {
            for &b in &list[i + 1..] {
                if a == b || !judged.insert((a.min(b), a.max(b))) {
                    continue;
                }
                let (ca, cb) = (&net.connectors[a], &net.connectors[b]);
                if ca.from == cb.from || !(ca.to == cb.to || crosses(&ca.pts, &cb.pts)) {
                    continue;
                }
                let (la, lb) = (&net.lanes[ca.from], &net.lanes[cb.from]);
                // Which of the two gives way: Some(true) a, Some(false) b, None neither (kept apart, or no rule).
                let left_yields = |x: &Connector, y: &Connector| -> Option<bool> {
                    match (x.turn == "left", y.turn == "left") {
                        (true, false) => Some(true),
                        (false, true) => Some(false),
                        _ => None,
                    }
                };
                let a_yields = match (phase_of.get(&(node, ca.from)), phase_of.get(&(node, cb.from))) {
                    (Some(pa), Some(pb)) if pa != pb => None,
                    (Some(_), Some(_)) => left_yields(ca, cb),
                    _ => {
                        let (ra, rb) = (rank(la), rank(lb));
                        if ra != rb {
                            Some(ra < rb)
                        } else {
                            // b's approach relative to a's heading: from the right is a left-hand turn of the heading.
                            let angle = turn_deg(heading_end(la), heading_end(lb));
                            if angle.abs() > 135.0 {
                                left_yields(ca, cb)
                            } else if angle < -45.0 {
                                Some(true)
                            } else if angle > 45.0 {
                                Some(false)
                            } else {
                                None
                            }
                        }
                    }
                };
                pairs.push((a, b, true));
                if let Some(ay) = a_yields {
                    pairs.push(if ay { (a, b, false) } else { (b, a, false) });
                }
            }
        }
    }
    for (a, b, conflict) in pairs {
        if conflict {
            net.connectors[a].conflicts.push(b);
            net.connectors[b].conflicts.push(a);
        } else {
            net.connectors[a].yields_to.push(b);
        }
    }
    for c in &mut net.connectors {
        c.conflicts.sort_unstable();
        c.yields_to.sort_unstable();
    }
    net
}

/// The pilot joins only routes this long (AMarburgumTrafficRoute::CanJoin).
pub const MIN_LANE_M: f64 = 4.0;

/// Smallest radius through a polyline's corners, by the circle through each point and its neighbours 1 m or more away.
fn polyline_min_radius(pts: &[Pt]) -> f64 {
    let mut best = f64::INFINITY;
    for i in 0..pts.len() {
        let Some(a) = (0..i).rev().find(|&k| dist(pts[k], pts[i]) >= 1.0) else { continue };
        let Some(c) = (i + 1..pts.len()).find(|&k| dist(pts[k], pts[i]) >= 1.0) else { continue };
        let (pa, pb, pc) = (pts[a], pts[i], pts[c]);
        let cross = (pb[0] - pa[0]) * (pc[1] - pa[1]) - (pb[1] - pa[1]) * (pc[0] - pa[0]);
        if cross.abs() > 1e-9 {
            best = best.min(dist(pa, pb) * dist(pb, pc) * dist(pc, pa) / (2.0 * cross.abs()));
        }
    }
    best
}

/// A lane's tightest radius for the file, metres to the centimetre; -1 for a straight lane.
fn lane_radius_m(pts: &[Pt]) -> f64 {
    let r = polyline_min_radius(pts);
    if r.is_finite() { (r * 100.0).round() / 100.0 } else { -1.0 }
}

/// Folds every lane shorter than MIN_LANE_M into the connectors through it. Returns how many were folded.
pub fn fold_short_lanes(net: &mut Network) -> usize {
    let mut folded = 0;
    loop {
        let alive: Vec<bool> = net.connectors.iter().map(|c| c.from != usize::MAX).collect();
        let short = net.lanes.iter().position(|l| {
            !l.folded && !l.enters && !l.leaves && length(&l.pts) < MIN_LANE_M
                && net.connectors.iter().zip(&alive).any(|(c, a)| *a && c.to == l.id)
                && net.connectors.iter().zip(&alive).any(|(c, a)| *a && c.from == l.id)
        });
        let Some(s) = short else { break };
        let ins: Vec<usize> = (0..net.connectors.len()).filter(|&i| alive[i] && net.connectors[i].to == s).collect();
        let outs: Vec<usize> = (0..net.connectors.len()).filter(|&i| alive[i] && net.connectors[i].from == s).collect();
        let lane_pts = net.lanes[s].pts.clone();
        for &a in &ins {
            for &b in &outs {
                let (ca, cb) = (&net.connectors[a], &net.connectors[b]);
                let (from, to) = (&net.lanes[ca.from], &net.lanes[cb.to]);
                let heading_in = unit(sub(from.pts[from.pts.len() - 1], from.pts[from.pts.len() - 2]));
                let heading_out = unit(sub(to.pts[1], to.pts[0]));
                let angle = turn_deg(heading_in, heading_out);
                if angle.abs() > MAX_TURN_DEG || ca.from == cb.to {
                    continue;
                }
                let mut pts = ca.pts.clone();
                pts.extend(lane_pts.iter().skip(1));
                pts.extend(cb.pts.iter().skip(1));
                let min_radius = ca.min_radius.min(cb.min_radius).min(polyline_min_radius(&pts));
                // In order, revisits kept (a chain of short lanes can come back round to a node), repeats dropped.
                let mut nodes = ca.nodes.clone();
                for n in &cb.nodes {
                    if nodes.last() != Some(n) {
                        nodes.push(*n);
                    }
                }
                let turn = if angle.abs() <= STRAIGHT_DEG { "straight" } else if angle < 0.0 { "left" } else { "right" };
                let id = net.connectors.len();
                net.connectors.push(Connector {
                    id, node: ca.node, from: ca.from, to: cb.to, turn, pts, min_radius, nodes, conflicts: Vec::new(), yields_to: Vec::new(),
                });
            }
        }
        // A light that stopped the short lane stops the lanes before it, at their ends.
        let before: Vec<usize> = ins.iter().map(|&a| net.connectors[a].from).collect();
        for sig in &mut net.signals {
            if let Some(k) = sig.stops.iter().position(|st| st.0 == s) {
                let phase = sig.stops[k].1;
                sig.stops.remove(k);
                for &l in &before {
                    if !sig.stops.iter().any(|st| st.0 == l) {
                        sig.stops.push((l, phase, length(&net.lanes[l].pts)));
                    }
                }
            }
        }
        for &c in ins.iter().chain(&outs) {
            net.connectors[c].from = usize::MAX; // dead
        }
        net.lanes[s].folded = true;
        folded += 1;
    }
    // Drop the dead connectors and number the rest again.
    net.connectors.retain(|c| c.from != usize::MAX);
    for (i, c) in net.connectors.iter_mut().enumerate() {
        c.id = i;
    }
    folded
}
/// Lanes with no way on (not leaving the map) and the share of lane length in the largest strongly connected part.
pub struct Checks {
    /// Lanes in the largest strongly connected part: where traffic can drive on and on.
    pub main: Vec<bool>,
    pub dead_ends: Vec<usize>,
    pub unreachable: Vec<usize>,
    pub largest_scc_share: f64,
    /// Lanes traffic can reach (from an entry or the main part) and leave (to an exit or the main part).
    pub drivable: Vec<bool>,
    pub largest_scc_lanes: usize,
    pub tight: usize,
}

pub fn check(net: &Network) -> Checks {
    let n = net.lanes.len();
    let mut next: Vec<Vec<usize>> = vec![Vec::new(); n];
    let mut has_in = vec![false; n];
    for c in &net.connectors {
        next[c.from].push(c.to);
        has_in[c.to] = true;
    }
    let dead_ends = (0..n).filter(|&i| next[i].is_empty() && !net.lanes[i].leaves && !net.lanes[i].folded).collect();
    let unreachable = (0..n).filter(|&i| !has_in[i] && !net.lanes[i].enters && !net.lanes[i].folded).collect();
    // Tarjan, iteratively.
    let mut index = vec![usize::MAX; n];
    let mut low = vec![0usize; n];
    let mut on_stack = vec![false; n];
    let mut stack = Vec::new();
    let mut counter = 0;
    let mut best: Vec<usize> = Vec::new();
    for root in 0..n {
        if index[root] != usize::MAX {
            continue;
        }
        let mut work: Vec<(usize, usize)> = vec![(root, 0)];
        while let Some(&mut (v, ref mut k)) = work.last_mut() {
            if *k == 0 {
                index[v] = counter;
                low[v] = counter;
                counter += 1;
                stack.push(v);
                on_stack[v] = true;
            }
            if *k < next[v].len() {
                let w = next[v][*k];
                *k += 1;
                if index[w] == usize::MAX {
                    work.push((w, 0));
                } else if on_stack[w] {
                    low[v] = low[v].min(index[w]);
                }
                continue;
            }
            work.pop();
            if let Some(&(parent, _)) = work.last() {
                low[parent] = low[parent].min(low[v]);
            }
            if low[v] == index[v] {
                let mut component = Vec::new();
                loop {
                    let w = stack.pop().unwrap();
                    on_stack[w] = false;
                    component.push(w);
                    if w == v {
                        break;
                    }
                }
                let size = |c: &[usize]| c.iter().map(|&i| length(&net.lanes[i].pts)).sum::<f64>();
                if size(&component) > size(&best) {
                    best = component;
                }
            }
        }
    }
    let total: f64 = net.lanes.iter().map(|l| length(&l.pts)).sum();
    let in_best: f64 = best.iter().map(|&i| length(&net.lanes[i].pts)).sum();
    let mut main = vec![false; n];
    for &i in &best {
        main[i] = true;
    }
    // Forward from entries and the main part; backward from exits and the main part.
    let mut prev: Vec<Vec<usize>> = vec![Vec::new(); n];
    for (i, list) in next.iter().enumerate() {
        for &j in list {
            prev[j].push(i);
        }
    }
    let flood = |seeds: Vec<usize>, edges: &Vec<Vec<usize>>| {
        let mut seen = vec![false; n];
        let mut queue = seeds;
        for &s in &queue {
            seen[s] = true;
        }
        while let Some(v) = queue.pop() {
            for &w in &edges[v] {
                if !seen[w] {
                    seen[w] = true;
                    queue.push(w);
                }
            }
        }
        seen
    };
    let reached = flood((0..n).filter(|&i| main[i] || net.lanes[i].enters).collect(), &next);
    let leaves = flood((0..n).filter(|&i| main[i] || net.lanes[i].leaves).collect(), &prev);
    let drivable: Vec<bool> = (0..n).map(|i| reached[i] && leaves[i]).collect();
    Checks {
        drivable,
        main,
        dead_ends,
        unreachable,
        largest_scc_share: if total > 0.0 { in_best / total } else { 0.0 },
        largest_scc_lanes: best.len(),
        tight: net.connectors.iter().filter(|c| c.min_radius < MIN_RADIUS_M).count(),
    }
}

/// A lane is on the paving when at least this share of its samples is (audit A-06's screen, done on the plan).
pub const ON_PAVING_SHARE: f64 = 0.95;

/// Share of each lane's 2 m samples on the paved carriageway, or on a bridge deck for a bridge lane.
pub fn paved_shares(net: &Network, carriageway: &crate::shapes::Index, bridges: &crate::shapes::Index) -> Vec<f64> {
    net.lanes
        .iter()
        .map(|l| {
            let total = length(&l.pts);
            let steps = (total / 2.0).ceil().max(1.0) as usize;
            let on = (0..=steps)
                .filter(|&k| {
                    let p = trim(&l.pts, total * k as f64 / steps as f64, 0.0)[0];
                    carriageway.contains(p) || (l.bridge && bridges.contains(p))
                })
                .count();
            on as f64 / (steps + 1) as f64
        })
        .collect()
}

pub fn to_json(net: &Network, checks: &Checks, paved: Option<&[f64]>, top: Option<&crate::grid::Grid>, sources: Value, half: f64) -> Value {
    // With the walkable top surface, each point is [x, y, z]: z its height above the Drava, which the game grounds near.
    let point = |p: Pt| match top {
        Some(g) => json!([(p[0] * 100.0).round() / 100.0, (p[1] * 100.0).round() / 100.0, (g.sample(p) as f64 * 100.0).round() / 100.0]),
        None => round_pt(p),
    };
    let mut next: Vec<Vec<usize>> = vec![Vec::new(); net.lanes.len()];
    for c in &net.connectors {
        next[c.from].push(c.id);
    }
    let lanes: Vec<Value> = net
        .lanes
        .iter()
        .map(|l| {
            json!({
                "id": l.id, "from_node": l.from_node, "to_node": l.to_node, "ways": l.ways,
                "index": l.index, "of": l.of, "width_m": (l.width * 100.0).round() / 100.0,
                "speed_kmh": l.speed_kmh, "highway": l.highway, "bridge": l.bridge,
                "enters": l.enters, "leaves": l.leaves, "folded": l.folded, "main_network": checks.main[l.id], "drivable": checks.drivable[l.id],
                "paved_share": paved.map(|p| (p[l.id] * 1000.0).round() / 1000.0),
                "length_m": (length(&l.pts) * 100.0).round() / 100.0,
                "min_radius_m": lane_radius_m(&l.pts),
                "points": l.pts.iter().map(|p| point(*p)).collect::<Vec<_>>(),
                "next": next[l.id],
            })
        })
        .collect();
    let connectors: Vec<Value> = net
        .connectors
        .iter()
        .map(|c| {
            json!({
                "id": c.id, "node": c.node, "from": c.from, "to": c.to, "turn": c.turn,
                "min_radius_m": if c.min_radius.is_finite() { (c.min_radius * 100.0).round() / 100.0 } else { -1.0 },
                "nodes": c.nodes, "conflicts": c.conflicts, "yields_to": c.yields_to,
                "points": c.pts.iter().map(|p| point(*p)).collect::<Vec<_>>(),
            })
        })
        .collect();
    let signals: Vec<Value> = net
        .signals
        .iter()
        .map(|s| {
            json!({
                "node": s.node, "at": round_pt(s.at), "kind": s.kind, "junction": s.junction,
                "stops": s.stops.iter().map(|(l, p, m)| json!({ "lane": l, "phase": p, "stop_m": (m * 100.0).round() / 100.0 })).collect::<Vec<_>>(),
            })
        })
        .collect();
    let km: f64 = net.lanes.iter().map(|l| length(&l.pts)).sum::<f64>() / 1000.0;
    let kinds = |k: &str| net.signals.iter().filter(|s| s.kind == k).count();
    let drivable_km: f64 = net.lanes.iter().filter(|l| checks.drivable[l.id]).map(|l| length(&l.pts)).sum::<f64>() / 1000.0;
    let drivable_share = if km > 0.0 { (drivable_km / km * 1000.0).round() / 1000.0 } else { 0.0 };
    let on_paving = paved.map(|p| p.iter().filter(|s| **s >= ON_PAVING_SHARE).count());
    let paved_km_share = paved.map(|p| {
        let on: f64 = net.lanes.iter().map(|l| length(&l.pts) * p[l.id]).sum::<f64>() / 1000.0;
        if km > 0.0 { (on / km * 1000.0).round() / 1000.0 } else { 0.0 }
    });
    json!({
        "format": "marburgumii.car_lanes", "version": 1,
        "description": "Car lanes the traffic pilot drives (ADR-101, ADR-102). Plan metres: x east, y south of Stari most. Right-hand traffic.",
        "half_m": half,
        "sources": sources,
        "summary": {
            "lanes": net.lanes.len(), "lane_km": (km * 100.0).round() / 100.0,
            "connectors": net.connectors.len(), "tight_connectors": checks.tight, "min_radius_rule_m": MIN_RADIUS_M,
            "bridge_lanes": net.lanes.iter().filter(|l| l.bridge).count(),
            "dead_ends": checks.dead_ends.len(), "unreachable": checks.unreachable.len(),
            "largest_strongly_connected_share": (checks.largest_scc_share * 1000.0).round() / 1000.0,
            "largest_strongly_connected_lanes": checks.largest_scc_lanes,
            "drivable_lanes": checks.drivable.iter().filter(|d| **d).count(),
            "drivable_share": drivable_share,
            "lanes_on_paving": on_paving, "on_paving_rule": ON_PAVING_SHARE, "lane_length_on_paving_share": paved_km_share,
            "signals_junction": kinds("junction"), "signals_junction_approach": kinds("junction_approach"), "signals_crossing": kinds("crossing"),
            "restrictions_applied": net.restrictions_applied, "restrictions_unmatched": net.restrictions_unmatched,
        },
        "lanes": lanes,
        "connectors": connectors,
        "signals": signals,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::osm::{Node, Osm, Way};

    fn tags(pairs: &[(&str, &str)]) -> Tags {
        pairs.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect()
    }

    fn way(id: i64, nodes: &[(i64, Pt)], t: &[(&str, &str)]) -> Way {
        Way { id, tags: tags(t), pts: nodes.iter().map(|n| n.1).collect(), node_ids: nodes.iter().map(|n| n.0).collect(), closed: false }
    }

    fn osm(ways: Vec<Way>, nodes: Vec<Node>) -> Osm {
        Osm { ways, areas: Vec::new(), nodes, timestamp: String::new() }
    }

    /// A plus-shaped junction at the origin, 100 m arms, two-way residential roads.
    fn plus(extra: &[(&str, &str)]) -> Osm {
        let mut t = vec![("highway", "residential")];
        t.extend_from_slice(extra);
        osm(
            vec![
                way(1, &[(10, [-100.0, 0.0]), (0, [0.0, 0.0]), (11, [100.0, 0.0])], &t),
                way(2, &[(20, [0.0, -100.0]), (0, [0.0, 0.0]), (21, [0.0, 100.0])], &t),
            ],
            Vec::new(),
        )
    }

    #[test]
    fn residential_two_way_gets_a_lane_each_way_on_the_right() {
        let net = build(&plus(&[]), &[], 1000.0);
        assert_eq!(net.lanes.len(), 8, "four arms, two lanes each");
        // The eastbound lane of the west arm (from -100 to the junction) lies south (y > 0) of the centre line.
        let east = net.lanes.iter().find(|l| l.from_node == 10 && l.to_node == 0).unwrap();
        assert!(east.pts.iter().all(|p| p[1] > 1.0 && p[1] < 2.0), "{:?}", east.pts);
        // Trimmed back from the junction by the widest half carriageway plus the margin.
        assert!((east.pts.last().unwrap()[0] + (3.0 + JUNCTION_MARGIN_M.max(MIN_RADIUS_M))).abs() < 1e-6, "{:?}", east.pts.last());
        // ...which keeps a right turn round the corner at the radius rule.
        let right = net.connectors.iter().find(|c| c.from == east.id && c.turn == "right").unwrap();
        assert!(right.min_radius >= MIN_RADIUS_M - 0.5, "right turn radius {}", right.min_radius);
    }

    #[test]
    fn junction_connects_left_right_straight_but_never_u_turns() {
        let net = build(&plus(&[]), &[], 1000.0);
        let from_west: Vec<&Connector> = net.connectors.iter().filter(|c| net.lanes[c.from].from_node == 10).collect();
        let mut turns: Vec<&str> = from_west.iter().map(|c| c.turn).collect();
        turns.sort_unstable();
        assert_eq!(turns, vec!["left", "right", "straight"]);
        // Eastbound turning right goes south: plan y grows.
        let right = from_west.iter().find(|c| c.turn == "right").unwrap();
        assert_eq!(net.lanes[right.to].to_node, 21);
        assert!(from_west.iter().all(|c| net.lanes[c.to].to_node != 10), "no U-turn");
        assert!(from_west.iter().all(|c| c.min_radius > 0.0));
    }

    #[test]
    fn one_way_has_one_lane_and_reverse_runs_backwards() {
        let n = osm(vec![way(1, &[(1, [0.0, 0.0]), (2, [50.0, 0.0])], &[("highway", "residential"), ("oneway", "-1")])], Vec::new());
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 1);
        assert_eq!((net.lanes[0].from_node, net.lanes[0].to_node), (2, 1));
        // A one-way lane sits on the carriageway's middle.
        assert!(net.lanes[0].pts.iter().all(|p| p[1].abs() < 1e-6));
    }

    #[test]
    fn lanes_tag_splits_the_carriageway() {
        let n = osm(
            vec![way(1, &[(1, [0.0, 0.0]), (2, [80.0, 0.0])], &[("highway", "primary"), ("lanes", "4"), ("width", "14")])],
            Vec::new(),
        );
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 4);
        let mut ys: Vec<f64> = net.lanes.iter().map(|l| l.pts[0][1]).collect();
        ys.sort_by(f64::total_cmp);
        assert!((ys[0] + 5.25).abs() < 1e-6 && (ys[3] - 5.25).abs() < 1e-6, "{ys:?}");
        assert!(net.lanes.iter().all(|l| (l.width - 3.5).abs() < 1e-9));
    }

    #[test]
    fn continuations_merge_and_service_roads_are_not_lanes() {
        let n = osm(
            vec![
                way(1, &[(1, [0.0, 0.0]), (2, [50.0, 0.0])], &[("highway", "residential")]),
                way(2, &[(2, [50.0, 0.0]), (3, [100.0, 10.0])], &[("highway", "residential")]),
                way(3, &[(3, [100.0, 10.0]), (4, [120.0, 40.0])], &[("highway", "service")]),
                way(4, &[(4, [120.0, 40.0]), (5, [140.0, 40.0])], &[("highway", "residential"), ("access", "private")]),
            ],
            Vec::new(),
        );
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 2, "one merged two-way segment");
        assert_eq!(net.lanes[0].ways.len(), 2);
    }

    #[test]
    fn turn_restrictions_remove_connectors() {
        let r = [Restriction { from: 1, via: 0, to: 2, only: false }];
        let net = build(&plus(&[]), &r, 1000.0);
        // Way 1 to way 2 at node 0: both the left and the right turn from each side of way 1 are gone.
        let from_1_to_2 = net
            .connectors
            .iter()
            .filter(|c| net.lanes[c.from].ways.contains(&1) && net.lanes[c.to].ways.contains(&2))
            .count();
        assert_eq!(from_1_to_2, 0);
        assert!(net.restrictions_applied > 0);
        let only = [Restriction { from: 1, via: 0, to: 1, only: true }];
        let net = build(&plus(&[]), &only, 1000.0);
        assert!(net.connectors.iter().filter(|c| net.lanes[c.from].ways.contains(&1)).all(|c| net.lanes[c.to].ways.contains(&1)));
    }

    #[test]
    fn signals_stop_incoming_lanes_in_two_phases_by_heading() {
        let mut n = plus(&[]);
        n.nodes.push(Node { id: 0, tags: tags(&[("highway", "traffic_signals")]), at: [0.0, 0.0] });
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.signals.len(), 1);
        let s = &net.signals[0];
        assert_eq!(s.kind, "junction");
        assert_eq!(s.stops.len(), 4);
        for &(lane, phase, _) in &s.stops {
            let l = &net.lanes[lane];
            let east_west = l.from_node == 10 || l.from_node == 11;
            let first_is_east_west = {
                let first = &net.lanes[s.stops[0].0];
                first.from_node == 10 || first.from_node == 11
            };
            assert_eq!(phase == 0, east_west == first_is_east_west, "lane {lane} phase {phase}");
        }
    }

    #[test]
    fn a_crossing_signal_is_its_own_stop_line() {
        let mut n = osm(vec![way(1, &[(1, [0.0, 0.0]), (2, [60.0, 0.0]), (3, [120.0, 0.0])], &[("highway", "tertiary")])], Vec::new());
        n.nodes.push(Node { id: 2, tags: tags(&[("highway", "crossing"), ("crossing", "traffic_signals")]), at: [60.0, 0.0] });
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 4, "split at the crossing");
        let s = &net.signals[0];
        assert_eq!(s.kind, "crossing");
        assert_eq!(s.stops.len(), 2, "one stop line per approaching lane");
        for &(lane, _, _) in &s.stops {
            assert!((dist(*net.lanes[lane].pts.last().unwrap(), [60.0, 0.0]) - (CROSSING_SETBACK_M.powi(2) + 3.75f64.powi(2) / 4.0).sqrt()).abs() < 0.5);
        }
    }

    #[test]
    fn an_approach_light_stops_the_lane_into_its_junction_without_splitting_it() {
        // The plus junction with a light 10 m west of it on the west arm.
        let mut n = osm(
            vec![
                way(1, &[(10, [-100.0, 0.0]), (5, [-10.0, 0.0]), (0, [0.0, 0.0]), (11, [100.0, 0.0])], &[("highway", "residential")]),
                way(2, &[(20, [0.0, -100.0]), (0, [0.0, 0.0]), (21, [0.0, 100.0])], &[("highway", "residential")]),
            ],
            Vec::new(),
        );
        n.nodes.push(Node { id: 5, tags: tags(&[("highway", "traffic_signals")]), at: [-10.0, 0.0] });
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 8, "no stub lanes between the light and the junction");
        assert!(net.lanes.iter().all(|l| length(&l.pts) > 4.0));
        let s = &net.signals[0];
        assert_eq!((s.kind, s.junction), ("junction_approach", 0));
        assert_eq!(s.stops.len(), 1, "only traffic heading into the junction");
        let (lane, _, stop) = s.stops[0];
        assert_eq!((net.lanes[lane].from_node, net.lanes[lane].to_node), (10, 0));
        assert!((stop - (90.0 - CROSSING_SETBACK_M)).abs() < 0.05, "stop line at {stop} m");
    }

    /// The connector from the lane arriving from `from` that leaves towards `to`.
    fn through(net: &Network, from: i64, to: i64) -> usize {
        net.connectors.iter().find(|c| net.lanes[c.from].from_node == from && net.lanes[c.to].to_node == to).map(|c| c.id).unwrap()
    }

    #[test]
    fn equal_roads_give_way_to_the_right() {
        // Plan y runs south: node 10 west, 11 east, 20 north, 21 south.
        let net = build(&plus(&[]), &[], 1000.0);
        let east = through(&net, 10, 11);
        let south = through(&net, 20, 21);
        let north = through(&net, 21, 20);
        assert!(net.connectors[east].conflicts.contains(&south) && net.connectors[east].conflicts.contains(&north));
        // Driving east, a car coming up from the south is on the right: give way to it, not to one from the north.
        assert!(net.connectors[east].yields_to.contains(&north), "{:?}", net.connectors[east].yields_to);
        assert!(!net.connectors[east].yields_to.contains(&south));
        assert!(net.connectors[south].yields_to.contains(&east));
        // Never both ways round.
        for c in &net.connectors {
            for &o in &c.yields_to {
                assert!(!net.connectors[o].yields_to.contains(&c.id), "{} and {} yield to each other", c.id, o);
            }
        }
    }

    #[test]
    fn the_lesser_road_and_a_give_way_sign_yield() {
        let mut n = osm(
            vec![
                way(1, &[(10, [-100.0, 0.0]), (0, [0.0, 0.0]), (11, [100.0, 0.0])], &[("highway", "tertiary")]),
                way(2, &[(20, [0.0, -100.0]), (0, [0.0, 0.0]), (21, [0.0, 100.0])], &[("highway", "residential")]),
            ],
            Vec::new(),
        );
        let net = build(&n, &[], 1000.0);
        let (east, north) = (through(&net, 10, 11), through(&net, 21, 20));
        assert!(net.connectors[north].yields_to.contains(&east), "the residential road yields to the tertiary from its left");
        assert!(!net.connectors[east].yields_to.contains(&north), "the tertiary does not yield to the residential from its right");
        // Equal roads again, with a give-way sign on the west arm, 10 m out: it yields even to a car on its left.
        n.ways[1].tags.insert("highway".into(), "tertiary".into());
        n.ways[0].pts.insert(1, [-10.0, 0.0]);
        n.ways[0].node_ids.insert(1, 5);
        n.nodes.push(Node { id: 5, tags: tags(&[("highway", "give_way")]), at: [-10.0, 0.0] });
        let net = build(&n, &[], 1000.0);
        let (east, south) = (through(&net, 10, 11), through(&net, 20, 21));
        assert!(net.connectors[east].yields_to.contains(&south));
        assert!(!net.connectors[south].yields_to.contains(&east));
    }

    #[test]
    fn at_a_light_the_phases_keep_roads_apart_and_a_left_turn_yields() {
        let mut n = plus(&[]);
        n.nodes.push(Node { id: 0, tags: tags(&[("highway", "traffic_signals")]), at: [0.0, 0.0] });
        let net = build(&n, &[], 1000.0);
        let (east, south) = (through(&net, 10, 11), through(&net, 20, 21));
        assert!(net.connectors[east].conflicts.contains(&south), "they still cross");
        assert!(!net.connectors[east].yields_to.contains(&south) && !net.connectors[south].yields_to.contains(&east), "the light separates them");
        // Turning left from the west (north, towards node 20) across the oncoming westbound traffic.
        let left = through(&net, 10, 20);
        let oncoming = through(&net, 11, 10);
        assert!(net.connectors[left].yields_to.contains(&oncoming));
        assert!(!net.connectors[oncoming].yields_to.contains(&left));
    }

    #[test]
    fn a_lane_too_short_to_join_is_folded_into_the_connectors_through_it() {
        // Two cross streets 6 m apart on one main road: the piece between them is shorter than MIN_LANE_M once trimmed.
        let r = [("highway", "residential")];
        let n = osm(
            vec![
                way(1, &[(10, [-100.0, 0.0]), (0, [0.0, 0.0]), (1, [6.0, 0.0]), (11, [100.0, 0.0])], &r),
                way(2, &[(20, [0.0, -100.0]), (0, [0.0, 0.0]), (21, [0.0, 100.0])], &r),
                way(3, &[(30, [6.0, -100.0]), (1, [6.0, 0.0]), (31, [6.0, 100.0])], &r),
            ],
            Vec::new(),
        );
        // The arms reach the square's edge, so they lead in and out rather than being cul-de-sacs.
        let net = build(&n, &[], 110.0);
        let folded: Vec<&Lane> = net.lanes.iter().filter(|l| l.folded).collect();
        assert_eq!(folded.len(), 2, "the short piece, both ways");
        assert!(net.connectors.iter().all(|c| !net.lanes[c.from].folded && !net.lanes[c.to].folded));
        // Eastbound from the west straight through both junctions to the east arm, as one connector.
        let through = net.connectors.iter().find(|c| net.lanes[c.from].from_node == 10 && net.lanes[c.to].to_node == 11).unwrap();
        assert_eq!(through.nodes, vec![0, 1]);
        assert_eq!(through.turn, "straight");
        let c = check(&net);
        assert!(c.dead_ends.is_empty() && c.unreachable.is_empty(), "{:?} {:?}", c.dead_ends, c.unreachable);
        assert!(net.connectors.iter().enumerate().all(|(i, c)| c.id == i));
        // Every connector starts where its lane ends and ends where the next begins, and no two give way to each other.
        for c in &net.connectors {
            assert_eq!(net.lanes[c.from].to_node, c.node);
            assert_eq!(Some(&net.lanes[c.to].from_node), c.nodes.last());
            for &o in &c.yields_to {
                assert!(!net.connectors[o].yields_to.contains(&c.id), "{} and {} yield to each other", c.id, o);
            }
        }
    }
    #[test]
    fn checks_find_dead_ends_and_the_connected_part() {
        // A cul-de-sac off a through road that leaves the map both ways.
        let n = osm(
            vec![
                way(1, &[(1, [-990.0, 0.0]), (0, [0.0, 0.0]), (2, [990.0, 0.0])], &[("highway", "residential")]),
                way(2, &[(0, [0.0, 0.0]), (3, [0.0, 80.0])], &[("highway", "residential")]),
            ],
            Vec::new(),
        );
        let net = build(&n, &[], 1000.0);
        let c = check(&net);
        assert_eq!(c.dead_ends.len(), 1, "the lane into the cul-de-sac");
        assert_eq!(c.unreachable.len(), 1, "the lane out of it");
        assert!(c.largest_scc_share < 1.0);
        // Through lanes come in at one edge and leave at the other; only the cul-de-sac traps.
        for l in &net.lanes {
            assert_eq!(c.drivable[l.id], l.ways.contains(&1), "lane {} {:?}", l.id, l.ways);
        }
    }

    #[test]
    fn ways_are_clipped_to_the_square_and_enter_and_leave_there() {
        let n = osm(vec![way(1, &[(1, [-1100.0, 0.0]), (2, [0.0, 0.0]), (3, [1100.0, 0.0])], &[("highway", "tertiary")])], Vec::new());
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 2);
        for l in &net.lanes {
            assert!(l.enters && l.leaves);
            assert!(l.pts.iter().all(|p| p[0].abs() <= 1000.0 + 1e-6), "{:?}", l.pts);
            assert!((length(&l.pts) - 2000.0).abs() < 0.01);
        }
        let c = check(&net);
        assert!(c.dead_ends.is_empty() && c.unreachable.is_empty());
    }

    #[test]
    fn lane_points_are_close_enough_to_follow_the_ground() {
        let net = build(&plus(&[]), &[], 1000.0);
        for l in &net.lanes {
            assert!(l.pts.windows(2).all(|w| dist(w[0], w[1]) <= MAX_POINT_SPACING_M + 1e-9), "lane {}", l.id);
        }
    }

    #[test]
    fn bridges_are_kept_and_flagged() {
        let n = osm(vec![way(1, &[(1, [0.0, 0.0]), (2, [100.0, 0.0])], &[("highway", "primary"), ("bridge", "yes"), ("layer", "1")])], Vec::new());
        let net = build(&n, &[], 1000.0);
        assert_eq!(net.lanes.len(), 2);
        assert!(net.lanes.iter().all(|l| l.bridge));
    }
}
