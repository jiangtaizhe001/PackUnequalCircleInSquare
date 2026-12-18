#!/usr/bin/env python3
"""Analyze lab1-AC (Full - P0-2) against the archived V0..V3 main experiment.

Requires numpy and pandas.  From the repository root:
    python tools/analyze_ac.py

Raw logs are read from docs/alg1-p0-data; outputs go to the ignored
Results/lab1/analysis_ac without changing the original V0..V3 analysis files.
Uses the same paired bootstrap definitions as analyze_lab1.py.
"""

from __future__ import annotations

import importlib.util
import json
from pathlib import Path

import numpy as np
import pandas as pd


HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
spec = importlib.util.spec_from_file_location("lab1_analysis", HERE / "analyze_lab1.py")
base = importlib.util.module_from_spec(spec)
spec.loader.exec_module(base)
OUT = ROOT / "Results" / "lab1" / "analysis_ac"
VERSIONS = ["V0", "V1", "V2", "V3", "AC"]


def load_all() -> tuple[pd.DataFrame, pd.DataFrame, dict]:
    old, baseline, old_audit = base.load_data()
    rows = []
    path = base.ARCHIVE / "lab1-AC" / "run.log"
    for line_no, line in enumerate(path.read_text().splitlines(), 1):
        fields = line.split("\t")
        if len(fields) != 5:
            raise ValueError(f"{path}:{line_no}: expected 5 columns")
        rows.append(("AC", fields[0], int(fields[1]), float(fields[2]), float(fields[3]), float(fields[4])))
    raw = pd.DataFrame(rows, columns=["version", "instance", "seed", "found", "ms", "violation"])
    assert len(raw) == 274 and raw.instance.nunique() == 40
    assert not raw.duplicated(["instance", "seed"]).any()
    assert set(raw.instance) == set(baseline.instance)
    counts = raw.groupby("instance").size()
    expected_k = baseline.set_index("instance")["layer"].map({"L0": 5, "L1": 10, "B": 5, "T": 3}).astype(int).reindex(counts.index)
    assert (counts == expected_k).all()
    old_seed = old[old.version == "V0"].groupby("instance").seed.apply(lambda s: tuple(sorted(s)))
    new_seed = raw.groupby("instance").seed.apply(lambda s: tuple(sorted(s)))
    assert old_seed.equals(new_seed)
    assert (raw.violation == 0).all()

    ac = raw.merge(baseline.drop(columns=["timeout"]), on="instance", how="left", validate="many_to_one")
    ac["feasible"] = ac.violation.eq(0)
    ac["relative_gap"] = np.maximum(0.0, ac.found - ac.known) / ac.known
    ac["relative_gap_pp"] = ac.relative_gap * 100.0
    ac["hit"] = (ac.feasible & (ac.found <= ac.known + 1e-10)).astype(int)
    assert ac.known.notna().all()
    allv = pd.concat([old, ac], ignore_index=True)
    audit = dict(old_audit)
    audit.update({
        "versions": VERSIONS, "rows_per_version": {"V0": 274, "V1": 274, "V2": 274, "V3": 274, "AC": 274},
        "instances": 40, "total_rows": 1370, "AC_rows": 274,
        "AC_branch": "lab1-AC", "AC_commit": "4d7128f",
        "AC_seed_lists_identical_to_V0": True, "AC_all_recorded_violations_zero": True,
        "AC_note": "AC keeps P0-1 and P0-3 and disables both P0-2 adaptive budget and per-trial cap",
    })
    return allv, baseline, audit


def bootstrap_difference(d: np.ndarray, instances: np.ndarray) -> tuple[float, float, float]:
    """Instance-cluster percentile bootstrap of a mean; same settings as base.compare."""
    groups = sorted(set(instances))
    sums = np.array([d[instances == g].sum() for g in groups])
    counts = np.array([np.count_nonzero(instances == g) for g in groups])
    rng = np.random.default_rng(base.BOOT_SEED)
    idx = rng.integers(0, len(groups), size=(base.BOOT_REPS, len(groups)))
    values = sums[idx].sum(axis=1) / counts[idx].sum(axis=1)
    ci = np.quantile(values, [0.025, 0.975])
    return float(d.mean()), float(ci[0]), float(ci[1])


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    df, baseline, audit = load_all()
    (OUT / "audit.json").write_text(json.dumps(audit, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    df.to_csv(OUT / "all_runs_with_AC.csv", index=False)

    layer_rows = []
    for (version, layer), group in df.groupby(["version", "layer"]):
        layer_rows.append({"version": version, "layer": layer, **base.stats_of(group).to_dict()})
    for version in VERSIONS:
        layer_rows.append({"version": version, "layer": "ALL", **base.stats_of(df[df.version == version]).to_dict()})
    layer_summary = pd.DataFrame(layer_rows)
    layer_summary["version"] = pd.Categorical(layer_summary.version, VERSIONS, ordered=True)
    layer_summary["layer"] = pd.Categorical(layer_summary.layer, ["L0", "L1", "B", "T", "ALL"], ordered=True)
    layer_summary.sort_values(["layer", "version"]).to_csv(OUT / "layer_summary_all.csv", index=False)

    inst_rows = []
    for (version, instance), group in df.groupby(["version", "instance"]):
        inst_rows.append({
            "version": version, "instance": instance, "n": int(group.n.iloc[0]),
            "type": group.type.iloc[0], "layer": group.layer.iloc[0], "K": len(group),
            **base.stats_of(group).to_dict(),
            "best_of_K_gap_pp": group.relative_gap_pp.min(),
            "best_of_K_is_hit": int(group.hit.max()),
            "practical_score_of_best": float(np.exp(-group.relative_gap.min())),
        })
    instance_summary = pd.DataFrame(inst_rows)
    instance_summary.to_csv(OUT / "instance_summary_all.csv", index=False)

    best_rows = []
    for layer in ["L0", "L1", "B", "T"]:
        for version in VERSIONS:
            z = instance_summary[(instance_summary.layer == layer) & (instance_summary.version == version)]
            best_rows.append({
                "layer": layer, "version": version, "instances": len(z),
                "instances_with_at_least_one_hit": int(z.best_of_K_is_hit.sum()),
                "instances_with_any_single_run_hit": int((z.hits > 0).sum()),
                "mean_best_of_K_gap_pp": z.best_of_K_gap_pp.mean(),
                "median_best_of_K_gap_pp": z.best_of_K_gap_pp.median(),
                "worst_best_of_K_gap_pp": z.best_of_K_gap_pp.max(),
                "practical_total_score": z.practical_score_of_best.sum(),
            })
    pd.DataFrame(best_rows).to_csv(OUT / "best_of_K_summary_all.csv", index=False)

    # new-old orientation, as in analyze_lab1.py. Negative = new has lower gap (better).
    pairs = [
        ("AC-V3", "V3", "AC"),   # remove P0-2 from Full: positive means removal worsens
        ("V3-AC", "AC", "V3"),   # restore P0-2 on AC: negative means P0-2 helps
        ("AC-V1", "V1", "AC"),   # P0-3 without P0-2
        ("V2-V1", "V1", "V2"),   # P0-2 without P0-3 (already in main analysis)
        ("V3-V2", "V2", "V3"),   # P0-3 with P0-2 (already in main analysis)
        ("AC-V2", "V2", "AC"),   # C-only configuration vs B-only configuration
        ("AC-V0", "V0", "AC"),   # cumulative P0-1+P0-3
        ("V3-V1", "V1", "V3"),   # added P0-2+P0-3 bundle beyond V1
    ]
    pool = []
    for layer in ["ALL", "L0", "L1", "B", "T"]:
        sub = df if layer == "ALL" else df[df.layer == layer]
        for name, old, new in pairs:
            pool.append({"layer": layer, "label": name, **base.compare(sub, old, new)})
    pd.DataFrame(pool).to_csv(OUT / "ac_pairwise_comparisons_all_layers.csv", index=False)

    # Secondary radius-type and size-band breakdowns within L1.
    strata = []
    for kind, val, sub in [
        ("type", "i", df[(df.layer == "L1") & (df.type == "i")]),
        ("type", "s", df[(df.layer == "L1") & (df.type == "s")]),
        ("band", "7-8", df[(df.layer == "L1") & df.n.isin([7, 8])]),
        ("band", "9", df[(df.layer == "L1") & (df.n == 9)]),
        ("band", "10-15", df[(df.layer == "L1") & df.n.between(10, 15)]),
    ]:
        for name, old, new in [("AC-V3", "V3", "AC"), ("V3-AC", "AC", "V3"), ("AC-V1", "V1", "AC"),
                               ("AC-V2", "V2", "AC"), ("V3-V2", "V2", "V3"), ("V2-V1", "V1", "V2")]:
            strata.append({"kind": kind, "value": val, "label": name, **base.compare(sub, old, new)})
    pd.DataFrame(strata).to_csv(OUT / "ac_secondary_L1.csv", index=False)

    # Exploratory 2x2 interaction, with P0-1 always enabled:
    #   (P0-2 effect when P0-3 present) - (P0-2 effect when P0-3 absent)
    # = (V3 - AC) - (V2 - V1). Negative means the gap reduction from P0-2 is larger with P0-3.
    interactions = []
    for layer in ["ALL", "L0", "L1", "B", "T"]:
        sub = df if layer == "ALL" else df[df.layer == layer]
        for col, mult, outcome in [("relative_gap", 100.0, "gap_pp"), ("hit", 100.0, "hit_pp")]:
            p = sub.pivot_table(index=["instance", "seed"], columns="version", values=col, aggfunc="first")
            assert p.notna().all().all()
            d = ((p.V3 - p.AC) - (p.V2 - p.V1)) * mult
            instances = p.index.get_level_values("instance").to_numpy()
            mean, lo, hi = bootstrap_difference(d.to_numpy(), instances)
            interactions.append({
                "layer": layer, "outcome": outcome, "term": "(V3-AC)-(V2-V1)",
                "estimate": mean, "ci_low": lo, "ci_high": hi,
                "interpretation": "negative gap estimate = larger gap reduction from P0-2 with P0-3 present",
            })
    pd.DataFrame(interactions).to_csv(OUT / "interaction_P0-2_x_P0-3.csv", index=False)

    # Per-instance paired deltas for AC and the restored full version.
    inst_comp = []
    l1 = df[df.layer == "L1"]
    for old, new in [("AC", "V3"), ("V1", "AC"), ("V2", "AC")]:
        x = l1[l1.version == old].set_index(["instance", "seed"]).sort_index()
        y = l1[l1.version == new].set_index(["instance", "seed"]).sort_index()
        d = (y.relative_gap - x.relative_gap) * 100.0
        for instance in sorted(x.index.get_level_values("instance").unique()):
            inst_comp.append({
                "contrast": f"{new}-{old}", "instance": instance,
                "mean_old_pp": x.loc[instance].relative_gap.mean() * 100.0,
                "mean_new_pp": y.loc[instance].relative_gap.mean() * 100.0,
                "mean_diff_pp": d.loc[instance].mean(),
                "median_diff_pp": d.loc[instance].median(),
                "hits_old": int(x.loc[instance].hit.sum()),
                "hits_new": int(y.loc[instance].hit.sum()),
            })
    pd.DataFrame(inst_comp).to_csv(OUT / "paired_instances_with_AC.csv", index=False)

    # Add AC final layer reports to the V0..V3 timing table.
    old_reports_path = base.OUT / "final_layer_reports.csv"
    old_reports = pd.read_csv(old_reports_path) if old_reports_path.is_file() else None
    ac_reports = []
    for path in sorted((ROOT / "Results" / "PackUnequalCircleInSquare").glob("pucs_lab1_AC-*.json")):
        report = json.loads(path.read_text(encoding="utf-8"))
        meta, summary = report["meta"], report["summary"]
        assert meta["seed"] == base.SEED and meta["jobs"] == 3
        ac_reports.append({
            "version": "AC", "report": path.name, "timestamp": meta["timestamp"],
            "repeat_override": meta["repeat"], "instances": summary["instances"],
            "tested": summary["tested"], "feasible_instances": summary["solved_feasible"],
            "infeasible_instances": len(summary["infeasible"]), "wall_time_s": summary["wall_time_s"],
        })
    parts = [part for part in (old_reports, pd.DataFrame(ac_reports)) if part is not None and len(part) > 0]
    if parts:
        reports = pd.concat(parts, ignore_index=True)
        reports.to_csv(OUT / "final_layer_reports_all.csv", index=False)
        totals = reports.groupby("version", sort=False).wall_time_s.sum()
        (OUT / "wall_time_totals_all.json").write_text(json.dumps(totals.to_dict(), indent=2) + "\n", encoding="utf-8")
    else:
        totals = None
        print("[skip] no npbench layer JSON reports under Results; wall-time summaries not regenerated")
    print(f"Wrote AC analysis to {OUT}")
    if totals is not None:
        print("wall totals:", totals.to_dict())


if __name__ == "__main__":
    main()
