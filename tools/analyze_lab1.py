#!/usr/bin/env python3
"""Analyze the archived lab1-V0..V3 main experiment logs.

Requires numpy and pandas.  From the repository root:
    python tools/analyze_lab1.py

The tracked raw logs are read from docs/alg1-p0-data; derived CSV/JSON files
are written to the ignored Results/lab1/analysis directory.
"""

from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pandas as pd


ROOT = Path(__file__).resolve().parents[1]
PROBLEM = ROOT / "PackUnequalCircleInSquare"
ARCHIVE = ROOT / "docs" / "alg1-p0-data"
OUT = ROOT / "Results" / "lab1" / "analysis"
VERSIONS = ["V0", "V1", "V2", "V3"]
SEED = 20261217
BOOT_REPS = 200_000
BOOT_SEED = 20261218
# Treat differences below the baseline's rounding / hit gate as ties when
# counting wins and losses.  r is dimensionless (percentage points = r * 100).
TIE_TOL = 1e-10
SELECTED_N = set(range(5, 16)) | {16, 31, 32, 40, 41, 50, 60, 80, 100}


def layer_of(n: int) -> str:
    if n <= 6:
        return "L0"
    if n <= 15:
        return "L1"
    if n in (16, 31, 32, 40, 41):
        return "B"
    return "T"


def band_of(n: int) -> str:
    if n <= 6:
        return "L0:5-6"
    if n in (7, 8):
        return "7-8"
    if n == 9:
        return "9"
    if 10 <= n <= 15:
        return "10-15"
    if n == 16:
        return "16"
    if n in (31, 32):
        return "31-32"
    if n in (40, 41):
        return "40-41"
    return "50-100"


def load_data() -> tuple[pd.DataFrame, pd.DataFrame, dict]:
    base = []
    for line in (PROBLEM / "Data" / "0.Baseline.txt").read_text().splitlines():
        fields = line.split()
        if len(fields) >= 6:
            base.append((int(fields[0]), fields[1], int(fields[2]), int(fields[4]), float(fields[5])))
    baseline = pd.DataFrame(base, columns=["level", "instance", "baseline_repeat", "timeout", "known"])
    baseline["n"] = baseline["instance"].str.extract(r"n(\d+)").astype(int)
    baseline["type"] = baseline["instance"].str.extract(r"([is])\.txt$")
    baseline["layer"] = baseline["n"].map(layer_of)
    baseline = baseline[baseline["n"].isin(SELECTED_N)].copy()
    assert len(baseline) == 40

    rows = []
    for version in VERSIONS:
        path = ARCHIVE / f"lab1-{version}" / "run.log"
        for line_no, line in enumerate(path.read_text().splitlines(), 1):
            fields = line.split("\t")
            if len(fields) != 5:
                raise ValueError(f"{path}:{line_no}: expected 5 columns, got {len(fields)}")
            rows.append((version, fields[0], int(fields[1]), float(fields[2]), float(fields[3]), float(fields[4])))
    raw = pd.DataFrame(rows, columns=["version", "instance", "seed", "found", "ms", "violation"])
    assert not raw.duplicated(["version", "instance", "seed"]).any()
    assert set(raw["instance"].unique()) == set(baseline["instance"])
    assert set(raw["version"].unique()) == set(VERSIONS)

    counts = raw.groupby(["version", "instance"]).size().unstack(0)
    assert (counts.nunique(axis=1) == 1).all(), "different versions must use the same K per instance"
    expected_k = (baseline.set_index("instance")["layer"]
                  .map({"L0": 5, "L1": 10, "B": 5, "T": 3}).astype(int).reindex(counts.index))
    assert (counts["V0"] == expected_k).all(), "repeat counts differ from the plan"
    assert (counts == counts[["V0"]].to_numpy()).all().all()

    seed_sets = raw.groupby(["version", "instance"])["seed"].apply(lambda s: tuple(sorted(s))).unstack(0)
    assert (seed_sets.nunique(axis=1) == 1).all(), "the same (instance, k) must have the same seed in all versions"
    expected_seeds = lambda k: tuple(sorted((SEED * 1000003 + j) % (1 << 31) or 1 for j in range(k)))
    assert all(seed_sets.loc[name, "V0"] == expected_seeds(int(counts.loc[name, "V0"])) for name in counts.index)
    assert (raw["violation"] == 0).all(), "unexpected recorded violation"

    df = raw.merge(baseline.drop(columns=["timeout"]), on="instance", how="left", validate="many_to_one")
    assert df["known"].notna().all()
    # The plan defines r=max(0, found-known_best)/known_best and a single-run
    # hit as feasible with found <= known_best + 1e-10.
    df["feasible"] = df["violation"].eq(0)
    df["relative_gap"] = np.maximum(0.0, df["found"] - df["known"]) / df["known"]
    df["relative_gap_pp"] = df["relative_gap"] * 100.0
    df["hit"] = (df["feasible"] & (df["found"] <= df["known"] + 1e-10)).astype(int)
    audit = {
        "versions": VERSIONS, "seed": SEED, "rows_per_version": raw.groupby("version").size().to_dict(),
        "instances": len(baseline), "all_recorded_violations_zero": True,
        "raw_log_columns": ["instance", "seed", "found", "ms", "circleNumDiff"],
        "seed_lists_identical_across_versions": True, "expected_counts_match": True,
        "bootstrap_replicates": BOOT_REPS, "bootstrap_seed": BOOT_SEED,
        "bootstrap_unit": "instance cluster, pooled over all sampled runs",
        "ci": "95% percentile cluster bootstrap", "tie_tolerance_relative_gap": TIE_TOL,
    }
    return df, baseline, audit


def stats_of(group: pd.DataFrame) -> pd.Series:
    r = group["relative_gap_pp"]
    return pd.Series({
        "runs": len(group),
        "feasible_runs": int(group["feasible"].sum()),
        "hits": int(group["hit"].sum()),
        "hit_rate_pct": group["hit"].mean() * 100.0,
        "mean_gap_pp": r.mean(),
        "median_gap_pp": r.median(),
        "p90_gap_pp": r.quantile(0.90),
        "worst_gap_pp": r.max(),
        "std_gap_pp": r.std(ddof=1),
        "mean_ms": group["ms"].mean(),
        "median_ms": group["ms"].median(),
    })


def compare(sub: pd.DataFrame, old: str, new: str) -> dict:
    x = sub[sub["version"] == old].set_index(["instance", "seed"]).sort_index()
    y = sub[sub["version"] == new].set_index(["instance", "seed"]).sort_index()
    assert x.index.equals(y.index) and len(x) > 0
    instances = x.index.get_level_values("instance").to_numpy()
    groups = sorted(set(instances))
    d = (y["relative_gap"] - x["relative_gap"]).to_numpy()
    dh = (y["hit"] - x["hit"]).to_numpy()
    sums = np.array([d[instances == g].sum() for g in groups])
    counts = np.array([np.count_nonzero(instances == g) for g in groups])
    h_sums = np.array([dh[instances == g].sum() for g in groups])
    rng = np.random.default_rng(BOOT_SEED)
    idx = rng.integers(0, len(groups), size=(BOOT_REPS, len(groups)))
    boot_r = sums[idx].sum(axis=1) / counts[idx].sum(axis=1) * 100.0
    boot_h = h_sums[idx].sum(axis=1) / counts[idx].sum(axis=1) * 100.0
    ci_r = np.quantile(boot_r, [0.025, 0.975])
    ci_h = np.quantile(boot_h, [0.025, 0.975])
    inst_diff = pd.Series(d).groupby(instances).mean()
    return {
        "contrast": f"{new}-{old}", "old": old, "new": new,
        "runs_per_version": len(x), "instances": len(groups),
        "mean_gap_old_pp": x["relative_gap"].mean() * 100.0,
        "mean_gap_new_pp": y["relative_gap"].mean() * 100.0,
        "mean_diff_pp": d.mean() * 100.0,
        "mean_change_pct_of_old": d.mean() * 100.0 / (x["relative_gap"].mean() * 100.0) * 100.0,
        "ci_low_pp": ci_r[0], "ci_high_pp": ci_r[1],
        "median_paired_diff_pp": np.median(d) * 100.0,
        "hits_old": int(x["hit"].sum()), "hits_new": int(y["hit"].sum()),
        "hit_rate_old_pct": x["hit"].mean() * 100.0, "hit_rate_new_pct": y["hit"].mean() * 100.0,
        "hit_diff_pp": dh.mean() * 100.0,
        "hit_ci_low_pp": ci_h[0], "hit_ci_high_pp": ci_h[1],
        "better_runs": int((d < -TIE_TOL).sum()),
        "tied_runs": int((np.abs(d) <= TIE_TOL).sum()),
        "worse_runs": int((d > TIE_TOL).sum()),
        "better_instances": int((inst_diff < -TIE_TOL).sum()),
        "tied_instances": int((np.abs(inst_diff) <= TIE_TOL).sum()),
        "worse_instances": int((inst_diff > TIE_TOL).sum()),
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    df, baseline, audit = load_data()
    df.to_csv(OUT / "per_run.csv", index=False)
    (OUT / "audit.json").write_text(json.dumps(audit, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    layer_rows = []
    for (version, layer), group in df.groupby(["version", "layer"]):
        layer_rows.append({"version": version, "layer": layer, **stats_of(group).to_dict()})
    layer_summary = pd.DataFrame(layer_rows)
    layer_summary["version"] = pd.Categorical(layer_summary["version"], VERSIONS, ordered=True)
    layer_summary["layer"] = pd.Categorical(layer_summary["layer"], ["L0", "L1", "B", "T"], ordered=True)
    layer_summary.sort_values(["version", "layer"]).to_csv(OUT / "layer_summary.csv", index=False)

    inst_rows = []
    for (version, instance), group in df.groupby(["version", "instance"]):
        s = stats_of(group).to_dict()
        inst_rows.append({
            "version": version, "instance": instance, "n": int(group["n"].iloc[0]),
            "type": group["type"].iloc[0], "layer": group["layer"].iloc[0], "K": len(group),
            **s,
            "best_of_K_gap_pp": group["relative_gap_pp"].min(),
            "best_of_K_is_hit": int(group["hit"].max()),
            "practical_score_of_best": float(np.exp(-group["relative_gap"].min())),
        })
    instance_summary = pd.DataFrame(inst_rows)
    instance_summary.to_csv(OUT / "instance_summary.csv", index=False)

    best_rows = []
    for (version, layer), group in instance_summary.groupby(["version", "layer"]):
        best_rows.append({
            "version": version, "layer": layer, "instances": len(group),
            "instances_with_at_least_one_hit": int(group["best_of_K_is_hit"].sum()),
            "instances_with_any_single_run_hit": int((group["hits"] > 0).sum()),
            "mean_best_of_K_gap_pp": group["best_of_K_gap_pp"].mean(),
            "median_best_of_K_gap_pp": group["best_of_K_gap_pp"].median(),
            "worst_best_of_K_gap_pp": group["best_of_K_gap_pp"].max(),
            "practical_total_score": group["practical_score_of_best"].sum(),
        })
    bestof = pd.DataFrame(best_rows)
    bestof["version"] = pd.Categorical(bestof["version"], VERSIONS, ordered=True)
    bestof["layer"] = pd.Categorical(bestof["layer"], ["L0", "L1", "B", "T"], ordered=True)
    bestof.sort_values(["layer", "version"]).to_csv(OUT / "best_of_K_summary.csv", index=False)

    band_rows = []
    for band in ["L0:5-6", "7-8", "9", "10-15", "16", "31-32", "40-41", "50-100"]:
        sub = df[df["n"].map(band_of) == band]
        for version in VERSIONS:
            band_rows.append({"band": band, "version": version, **stats_of(sub[sub["version"] == version]).to_dict()})
    pd.DataFrame(band_rows).to_csv(OUT / "size_band_summary.csv", index=False)

    comparisons = []
    for layer in ["ALL", "L0", "L1", "B", "T"]:
        sub = df if layer == "ALL" else df[df["layer"] == layer]
        for old, new in [("V0", "V1"), ("V1", "V2"), ("V2", "V3"), ("V0", "V3")]:
            comparisons.append({"layer": layer, **compare(sub, old, new)})
    comp = pd.DataFrame(comparisons)
    comp.to_csv(OUT / "paired_comparisons.csv", index=False)
    comp[comp["layer"] == "L1"].to_csv(OUT / "paired_comparisons_L1.csv", index=False)

    # Secondary: radius type and pre-registered size bands within L1 only.
    secondary = []
    for kind, value in [("type", "i"), ("type", "s"), ("band", "7-8"), ("band", "9"), ("band", "10-15")]:
        if kind == "type":
            sub = df[(df["layer"] == "L1") & (df["type"] == value)]
        elif value == "7-8":
            sub = df[(df["layer"] == "L1") & df["n"].isin([7, 8])]
        elif value == "9":
            sub = df[(df["layer"] == "L1") & (df["n"] == 9)]
        else:
            sub = df[(df["layer"] == "L1") & df["n"].between(10, 15)]
        for old, new in [("V0", "V1"), ("V1", "V2"), ("V2", "V3"), ("V0", "V3")]:
            secondary.append({"stratum_kind": kind, "stratum": value, **compare(sub, old, new)})
    pd.DataFrame(secondary).to_csv(OUT / "secondary_comparisons_L1.csv", index=False)

    # Per-instance paired summaries for the three primary contrasts and endpoints.
    per_inst_pairs = []
    l1 = df[df["layer"] == "L1"]
    for old, new in [("V0", "V1"), ("V1", "V2"), ("V2", "V3"), ("V0", "V3")]:
        x = l1[l1["version"] == old].set_index(["instance", "seed"]).sort_index()
        y = l1[l1["version"] == new].set_index(["instance", "seed"]).sort_index()
        d = (y["relative_gap"] - x["relative_gap"]) * 100.0
        for instance in sorted(x.index.get_level_values("instance").unique()):
            per_inst_pairs.append({
                "contrast": f"{new}-{old}", "instance": instance,
                "mean_gap_old_pp": x.loc[instance, "relative_gap"].mean() * 100.0,
                "mean_gap_new_pp": y.loc[instance, "relative_gap"].mean() * 100.0,
                "mean_diff_pp": d.loc[instance].mean(),
                "median_diff_pp": d.loc[instance].median(),
                "hits_old": int(x.loc[instance, "hit"].sum()),
                "hits_new": int(y.loc[instance, "hit"].sum()),
            })
    pd.DataFrame(per_inst_pairs).to_csv(OUT / "paired_instance_L1.csv", index=False)

    # Final main-layer run metadata saved by npbench (exclude the early smoke reports).
    report_rows = []
    for version in VERSIONS:
        for path in sorted((ROOT / "Results" / "PackUnequalCircleInSquare").glob(f"pucs_lab1_{version}-*.json")):
            report = json.loads(path.read_text(encoding="utf-8"))
            meta, summary = report["meta"], report["summary"]
            if meta.get("seed") != SEED or meta.get("jobs") != 3:
                continue
            report_rows.append({
                "version": version, "report": path.name, "timestamp": meta["timestamp"],
                "repeat_override": meta["repeat"], "instances": summary["instances"],
                "tested": summary["tested"], "feasible_instances": summary["solved_feasible"],
                "infeasible_instances": len(summary["infeasible"]), "wall_time_s": summary["wall_time_s"],
            })
    if report_rows:
        reports = pd.DataFrame(report_rows).sort_values(["version", "timestamp"])
        reports.to_csv(OUT / "final_layer_reports.csv", index=False)
        totals = reports.groupby("version", sort=False)["wall_time_s"].sum()
        (OUT / "wall_time_totals.json").write_text(json.dumps(totals.to_dict(), indent=2) + "\n", encoding="utf-8")
    else:
        totals = None
        print("[skip] no final npbench layer JSON reports under Results; wall-time summaries not regenerated")
    print(f"Wrote analysis outputs to {OUT}")
    print("layer summary:\n", layer_summary.to_string(index=False))
    print("\nL1 comparisons:\n", comp[comp["layer"] == "L1"].to_string(index=False))
    if totals is not None:
        print("\nwall-time totals (s):", totals.to_dict())


if __name__ == "__main__":
    main()
