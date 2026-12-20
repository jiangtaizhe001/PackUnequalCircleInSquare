#!/usr/bin/env python3
"""Analyze calibration stage: same-seed repeatability, variance decomposition, five-best repeatability."""
import argparse
import csv
import json
import math
import pathlib
import re
import statistics
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
WORK = ROOT / "Results" / "p1-contact-tol-repeat"


def load_baseline():
    out = {}
    for line in (PROB / "Data" / "0.Baseline.txt").read_text().splitlines():
        p = line.split("\t")
        if len(p) < 6:
            continue
        name = p[1].strip()
        m = re.match(r"n(\d+)([si])\.txt$", name)
        if m:
            out[name] = {"n": int(m.group(1)), "type": m.group(2), "best": float(p[5].strip())}
    return out


def load_runs(path):
    rows = []
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row.get("status") not in ("ok", "ok_after_retry"):
                continue
            try:
                found = float(row["found"])
            except (ValueError, KeyError):
                continue
            row = dict(row)
            row["found_f"] = found
            row["n"] = int(row["n"])
            row["seed"] = int(row["seed"])
            row["round"] = int(row["round"])
            row["feasible"] = int(row["feasible"])
            rows.append(row)
    return rows


def rel_delta(found, best):
    return 100.0 * (found - best) / best


def var_stats(values_by_seed, rounds):
    """values_by_seed: {seed: [values per round]} with r=rounds."""
    within_vars = []
    seed_means = []
    ranges = []
    for seed, vals in values_by_seed.items():
        if len(vals) != rounds:
            continue
        seed_means.append(statistics.mean(vals))
        within_vars.append(statistics.variance(vals) if len(vals) > 1 else 0.0)
        ranges.append(max(vals) - min(vals))
    s_w2 = statistics.mean(within_vars) if within_vars else 0.0
    s_m2 = statistics.variance(seed_means) if len(seed_means) > 1 else 0.0
    sigma2_between = max(0.0, s_m2 - s_w2 / rounds) if rounds > 0 else 0.0
    return {
        "n_seeds": len(seed_means), "rounds": rounds,
        "within_seed_std_pp": math.sqrt(s_w2),
        "within_seed_range_mean_pp": statistics.mean(ranges) if ranges else 0.0,
        "within_seed_range_max_pp": max(ranges) if ranges else 0.0,
        "s_w2": s_w2, "s_m2": s_m2,
        "sigma2_between_seed": sigma2_between,
        "between_seed_sd_pp": math.sqrt(sigma2_between),
        "seed_mean_var_pp2": s_m2,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--stage-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    spec = json.loads(pathlib.Path(args.spec).read_text())
    stage_dir = pathlib.Path(args.stage_dir)
    out_dir = pathlib.Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    base = load_baseline()
    rows = load_runs(stage_dir / "runs.csv")
    variants = [v["label"] for v in spec["variants"]]
    rounds = int(spec["rounds"])
    seeds = [int(s) for s in spec["derived_seeds"]]
    instances = spec["instances"]

    # group rows by instance/variant/seed/round
    cell = defaultdict(dict)  # (inst, variant) -> {(seed, round): found}
    for r in rows:
        cell[(r["instance"], r["variant"])][(r["seed"], r["round"])] = r["found_f"]

    # per-instance/variant metrics
    noise_rows = []
    detail_rows = []
    for inst in instances:
        best = base[inst]["best"]
        for v in variants:
            vals_by_seed = {}
            for seed in seeds:
                rs = []
                for rd in range(1, rounds + 1):
                    key = (seed, rd)
                    if key in cell[(inst, v)]:
                        rs.append(rel_delta(cell[(inst, v)][key], best))
                vals_by_seed[seed] = rs
                if rs:
                    detail_rows.append({
                        "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"],
                        "variant": v, "seed": seed, "rounds": len(rs),
                        "mean_delta_vs_best_pp": statistics.mean(rs),
                        "std_delta_vs_best_pp": statistics.stdev(rs) if len(rs) > 1 else 0.0,
                        "range_delta_vs_best_pp": max(rs) - min(rs),
                        "min_delta_vs_best_pp": min(rs), "max_delta_vs_best_pp": max(rs),
                    })
            st = var_stats(vals_by_seed, rounds)
            noise_rows.append({
                "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"],
                "variant": v, "scale": "delta_vs_best_pp", **st,
            })

    # paired A-F difference per seed/round
    paired_rows = []
    if "F" in variants and "A" in variants:
        for inst in instances:
            vals_by_seed = {}
            for seed in seeds:
                ds = []
                for rd in range(1, rounds + 1):
                    k = (seed, rd)
                    if k in cell[(inst, "F")] and k in cell[(inst, "A")]:
                        fv = cell[(inst, "F")][k]
                        av = cell[(inst, "A")][k]
                        ds.append(100.0 * (fv - av) / fv)  # positive: A better (shorter side)
                vals_by_seed[seed] = ds
            st = var_stats(vals_by_seed, rounds)
            noise_rows.append({
                "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"],
                "variant": "A-F_diff", "scale": "100*(L_F-L_A)/L_F_pp", **st,
            })
            for seed, ds in vals_by_seed.items():
                if ds:
                    paired_rows.append({
                        "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"],
                        "seed": seed, "rounds": len(ds), "mean_A_minus_F_pp": statistics.mean(ds),
                        "std_A_minus_F_pp": statistics.stdev(ds) if len(ds) > 1 else 0.0,
                        "min_A_minus_F_pp": min(ds), "max_A_minus_F_pp": max(ds),
                    })

    # five-best per instance/group(=seed group)/round
    b5_rows = []
    panel_by_round = {}
    if "F" in variants and "A" in variants:
        for rd in range(1, rounds + 1):
            imps = []
            for inst in instances:
                bF = min(cell[(inst, "F")][(s, rd)] for s in seeds if (s, rd) in cell[(inst, "F")])
                bA = min(cell[(inst, "A")][(s, rd)] for s in seeds if (s, rd) in cell[(inst, "A")])
                imp = 100.0 * (bF - bA) / bF  # positive: A better
                imps.append(imp)
                b5_rows.append({
                    "stage": spec["stage"], "seed_group": spec["seed_group"], "round": rd,
                    "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"],
                    "B_F": f"{bF:.15g}", "B_A": f"{bA:.15g}",
                    "improvement_pp": f"{imp:.6f}",
                })
            panel_by_round[rd] = statistics.mean(imps)
    panel_vals = [panel_by_round[r] for r in sorted(panel_by_round)]
    panel_mean = statistics.mean(panel_vals) if panel_vals else float("nan")
    panel_sd = statistics.stdev(panel_vals) if len(panel_vals) > 1 else 0.0
    panel_range = max(panel_vals) - min(panel_vals) if panel_vals else 0.0
    screen_rounds = 2 if panel_sd >= 0.03 else 1

    # comparison.csv summary rows
    comp_rows = []
    for metric, vals in [
        ("calib_panel_best5_A_vs_F_pp", panel_vals),
        ("calib_panel_best5_mean_pp", [panel_mean]),
        ("calib_panel_best5_sd_pp", [panel_sd]),
        ("calib_panel_best5_range_pp", [panel_range]),
    ]:
        comp_rows.append({"stage": spec["stage"], "metric": metric, "seed_group": spec["seed_group"],
                          "scope": "all", "value": f"{statistics.mean(vals):.6f}",
                          "n_instances": len(instances), "screen_rounds": screen_rounds})

    # write outputs
    noise_fields = ["instance", "n", "type", "variant", "scale", "n_seeds", "rounds",
                    "within_seed_std_pp", "within_seed_range_mean_pp", "within_seed_range_max_pp",
                    "s_w2", "s_m2", "sigma2_between_seed", "between_seed_sd_pp", "seed_mean_var_pp2"]
    with open(out_dir / "noise-summary.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=noise_fields, extrasaction="ignore")
        w.writeheader()
        for row in noise_rows:
            w.writerow({k: (f"{row[k]:.8g}" if isinstance(row[k], float) else row[k]) for k in noise_fields})
    with open(out_dir / "same-seed-detail.csv", "w", newline="", encoding="utf-8") as f:
        if detail_rows:
            w = csv.DictWriter(f, fieldnames=list(detail_rows[0].keys()))
            w.writeheader()
            for row in detail_rows:
                w.writerow(row)
    with open(out_dir / "paired-AF-by-seed.csv", "w", newline="", encoding="utf-8") as f:
        if paired_rows:
            w = csv.DictWriter(f, fieldnames=list(paired_rows[0].keys()))
            w.writeheader()
            for row in paired_rows:
                w.writerow(row)
    with open(out_dir / "best5-by-group-and-round.csv", "w", newline="", encoding="utf-8") as f:
        if b5_rows:
            w = csv.DictWriter(f, fieldnames=list(b5_rows[0].keys()))
            w.writeheader()
            for row in b5_rows:
                w.writerow(row)
    with open(out_dir / "comparison.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["stage", "metric", "seed_group", "scope", "value",
                                          "n_instances", "screen_rounds"])
        w.writeheader()
        for row in comp_rows:
            w.writerow(row)

    summary = {
        "stage": spec["stage"], "seed_group": spec["seed_group"],
        "instances": instances, "variants": variants, "rounds": rounds, "seeds": seeds,
        "panel_best5_A_vs_F_by_round_pp": panel_by_round,
        "panel_best5_A_vs_F_mean_pp": panel_mean,
        "panel_best5_A_vs_F_sd_pp": panel_sd,
        "panel_best5_A_vs_F_range_pp": panel_range,
        "screen_rounds_decision": screen_rounds,
        "decision_rule": "2 rounds if panel best5 SD >= 0.03 pp, else 1 round",
        "noise_summary_note": "within/between variance decomposition descriptive; 5 seeds x 5 rounds per instance/variant",
        "rows_used": len(rows),
        "total_runs_expected": len(instances) * len(variants) * len(seeds) * rounds,
    }
    (out_dir / "calibration.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"calibration panel best5 A vs F per round: " +
          ", ".join(f"r{r}={v:+.4f}" for r, v in sorted(panel_by_round.items())))
    print(f"panel mean={panel_mean:+.4f}pp sd={panel_sd:.4f}pp range={panel_range:.4f}pp "
          f"-> screening rounds = {screen_rounds}")
    # print repeatability summary averages
    for v in variants + (["A-F_diff"] if "F" in variants and "A" in variants else []):
        sub = [r for r in noise_rows if r["variant"] == v]
        if sub:
            print(f" {v:8s} within_seed_std_mean={statistics.mean(r['within_seed_std_pp'] for r in sub):.4f}pp "
                  f"between_seed_sd_mean={statistics.mean(r['between_seed_sd_pp'] for r in sub):.4f}pp "
                  f"range_mean={statistics.mean(r['within_seed_range_mean_pp'] for r in sub):.4f}pp")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
