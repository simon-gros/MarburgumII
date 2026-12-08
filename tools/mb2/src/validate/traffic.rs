//! Traffic signals (ADR-098): the traffic data and the shared C++ contract carry the same cycle and stop/go
//! tolerance; the cycle is Marburgum II's own (no trace of GTA III's 16.384 s clock in the signal code, which
//! ADR-044 keeps out); every phase is positive and amber is not shorter than all-red.

use regex::Regex;
use std::path::Path;

use crate::repo::{read, read_json, Problems};

const DATA: &str = "Data/Gameplay/traffic.v0.1.json";
const CONTRACT: &str = "Source/MarburgumIIShared/Public/MarburgumTrafficSignalContract.h";
const SIGNAL_SOURCES: [&str; 2] = [
    "Source/MarburgumII/Public/MarburgumTrafficSignal.h",
    "Source/MarburgumII/Private/MarburgumTrafficSignal.cpp",
];

/// Data key in `signal` → contract constant.
const SIGNAL: [(&str, &str); 4] = [
    ("green_seconds", "GreenSeconds"),
    ("amber_seconds", "AmberSeconds"),
    ("all_red_seconds", "AllRedSeconds"),
    ("overrun_tolerance_m", "OverrunToleranceM"),
];

fn constant(contract: &str, name: &str) -> Option<f64> {
    let pattern = Regex::new(&format!(r"inline constexpr double {name} = ([0-9.]+);")).unwrap();
    pattern.captures(contract).and_then(|c| c[1].parse().ok())
}

pub fn check(root: &Path, problems: &mut Problems) -> Vec<String> {
    let data = read_json(root, DATA, problems);
    let contract = read(root, CONTRACT, problems);
    if data.is_null() || contract.is_empty() {
        return Vec::new();
    }

    let mut values = Vec::new();
    for (key, name) in SIGNAL {
        let want = data["signal"][key].as_f64();
        let have = constant(&contract, name);
        problems.expect(
            matches!((want, have), (Some(w), Some(h)) if (w - h).abs() < 1e-9),
            format!("signal {key}: data {want:?} vs contract {name} {have:?}"),
        );
        values.push(want.unwrap_or(f64::NAN));
    }
    let [green, amber, all_red, overrun] = [values[0], values[1], values[2], values[3]];
    problems.expect(
        green > 0.0 && amber > 0.0 && all_red > 0.0 && overrun >= 0.0,
        "a signal phase is not positive",
    );
    problems.expect(amber >= all_red, "amber is shorter than all-red");
    problems.expect(
        data["provenance"]["source"]
            .as_str()
            .is_some_and(|s| s.contains("Marburgum II")),
        "traffic data provenance does not name Marburgum II as the source",
    );

    for path in SIGNAL_SOURCES {
        let source = read(root, path, problems);
        problems.expect(
            !source.contains("16.384"),
            format!("{path} still carries GTA III's 16.384 s signal clock (ADR-044, ADR-098)"),
        );
    }

    vec![format!(
        "Traffic contract OK: cycle {:.1} s (green {green:.1}, amber {amber:.1}, all-red {all_red:.1} per group), stop overrun {overrun:.1} m, matches {DATA}.",
        2.0 * (green + amber + all_red)
    )]
}
