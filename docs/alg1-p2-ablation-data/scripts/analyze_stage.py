#!/usr/bin/env python3
"""Analyze one P2 ablation stage directory (Results/p2-ablation/<stage>/<seed>/).

Inputs: variant subdirectories containing run.log (copied by run_stage.py) and the
baseline table Data/0.Baseline.txt.  Outputs under <stage_root>/analysis/:
  * summary.csv            per-variant feasible / hit / gap / best-of-K metrics
  * per_instance.csv       per-variant, per-instance metrics
  * paired_<label>.csv     paired (instance, seed) differences vs reference (default V0)
  * paired_summary.json    paired metrics + instance-cluster bootstrap 95% CIs
  * summary.json           metadata and all computed numbers
"""
import argparse
import csv
import json
import math
import pathlib
import random
import statistics
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
BASELINE = PROB / "Data" / "0.Baseline.txt"
HIT_TOL = 1e-10
FEAS_EPS = 1e-9


def load_baseline():
    out = {}
    for line in BASELINE.read_text().splitlines():
        p = line.split("\t")
        if len(p) >= 6:
            out[p[1].strip()] = {
                "level": int(p[0]),
                "timeout": int(p[4]),
                "known": float(p[5]),
            }
    return out


def parse_log(path, base):
    rows = {}
    duplicates = []
    malformed = 0
    if not path.is_file():
        return rows, duplicates, malformed
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if not line.strip():
            continue
        p = line.split("\t")
        if len(p) < 6:
            malformed += 1
            continue
        name = p[0].strip()
        try:
            seed = int(p[1])
            found = float(p[2])
            ms = int(float(p[3]))
            viol = [float(x) for x in p[4:]]
        except ValueError:
            malformed += 1
            continue
        if name not in base:
            malformed += 1
            continue
        feasible = all(abs(v) <= FEAS_EPS for v in viol) and math.isfinite(found)
        key = (name, seed)
        if key in rows:
            duplicates.append(key)
        rows[key] = {"instance": name, "seed": seed, "found": found, "ms": ms,
                     "feasible": feasible, "viol": viol}
    return rows, duplicates, malformed


def pct_gap(found, known):
    return max(0.0, found - known) / known * 100.0


def is_hit(found, known):
    return found <= known + HIT_TOL


def percentile(xs, q):
    if not xs:
        return float("nan")
    ys = sorted(xs)
    pos = (len(ys) - 1) * q
    lo = int(math.floor(pos))
    hi = int(math.ceil(pos))
    if lo == hi:
        return ys[lo]
    return ys[lo] * (hi - pos) + ys[hi] * (pos - lo)


def bootstrap_mean_diff(cluster_diffs, rounds=50000, seed=20261220):
    """cluster_diffs: list (one per instance) of lists of paired deltas (cand - ref)."""
    rng = random.Random(seed)
    clusters = [c for c in cluster_diffs if c]
    if not clusters:
        return [None, None]
    n = len(clusters)
    vals = []
    for _ in range(rounds):
        total = 0.0
        count = 0
        for _ in range(n):
            c = clusters[rng.randrange(n)]
            total += sum(c)
            count += len(c)
        vals.append(total / count)
    vals.sort()
    return [vals[int(0.025 * rounds)], vals[int(0.975 * rounds)]]


def write_csv(path, fieldnames, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames)
        w.writeheader()
        for r in rows:
            w.writerow(r)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stage-root", required=True)
    ap.add_argument("--reference", default="V0")
    ap.add_argument("--bootstrap", type=int, default=50000)
    ap.add_argument("--bootstrap-seed", type=int, default=20261220)
    args = ap.parse_args()
    stage_root = pathlib.Path(args.stage_root).resolve()
    base = load_baseline()
    variant_dirs = sorted(p for p in stage_root.iterdir()
                          if p.is_dir() and p.name not in ("analysis",))
    logs = {}
    meta = {}
    for d in variant_dirs:
        rows, dups, malformed = parse_log(d / "run.log", base)
        if not rows:
            continue
        logs[d.name] = rows
        meta[d.name] = {"duplicates": len(dups), "malformed": malformed}
    if not logs:
        raise SystemExit(f"no variant logs under {stage_root}")
    labels = sorted(logs)
    ref = args.reference if args.reference in logs else labels[0]

    # summary and per-instance metrics
    summary_rows = []
    per_instance_rows = []
    for label in labels:
        rows = logs[label]
        insts = sorted(set(k[0] for k in rows))
        gaps = [pct_gap(v["found"], base[v["instance"]]["known"]) for v in rows.values()]
        feas = sum(1 for v in rows.values() if v["feasible"])
        hits = sum(1 for v in rows.values() if v["feasible"] and is_hit(v["found"], base[v["instance"]]["known"]))
        best_hits = 0
        score = 0.0
        best_gaps = []
        for inst in insts:
            vals = [v["found"] for k, v in rows.items() if k[0] == inst and v["feasible"]]
            if not vals:
                per_instance_rows.append({"variant": label, "instance": inst,
                    "runs": 0, "feasible": 0, "hits": 0, "mean_gap_pp": "",
                    "best_found": "", "best_gap_pp": "", "hit_best": 0, "avg_ms": ""})
                continue
            known = base[inst]["known"]
            igaps = [pct_gap(x, known) for x in vals]
            ihits = sum(1 for x in vals if is_hit(x, known))
            best = min(vals)
            bgap = pct_gap(best, known)
            bhit = 1 if is_hit(best, known) else 0
            best_hits += bhit
            best_gaps.append(bgap)
            rel = max(0.0, best - known) / known
            score += math.exp(-rel)
            per_instance_rows.append({
                "variant": label, "instance": inst, "runs": len(vals),
                "feasible": sum(1 for k, v in rows.items() if k[0] == inst and v["feasible"]),
                "hits": ihits, "mean_gap_pp": round(sum(igaps) / len(igaps), 6),
                "best_found": f"{best:.15g}", "best_gap_pp": round(bgap, 6),
                "hit_best": bhit,
                "avg_ms": round(statistics.mean(v["ms"] for k, v in rows.items() if k[0] == inst), 1),
            })
        summary_rows.append({
            "variant": label, "runs": len(rows), "instances": len(insts),
            "feasible": feas, "hit_rate_pct": round(100.0 * hits / len(rows), 4),
            "hits": hits,
            "mean_gap_pp": round(statistics.mean(gaps), 6),
            "median_gap_pp": round(statistics.median(gaps), 6),
            "p90_gap_pp": round(percentile(gaps, 0.9), 6),
            "worst_gap_pp": round(max(gaps), 6),
            "best_of_k_hits": best_hits,
            "best_of_k_instances": len(insts),
            "total_score_best_of_k": round(score, 6),
            "mean_ms": round(statistics.mean(v["ms"] for v in rows.values()), 1),
        })

    # paired comparisons vs reference
    paired_summaries = {}
    ref_rows = logs[ref]
    for label in labels:
        if label == ref:
            continue
        rows = logs[label]
        keys = sorted(set(rows) & set(ref_rows))
        inst_clusters_gap = {}
        inst_clusters_hit = {}
        paired_rows = []
        better = worse = equal = 0
        for k in keys:
            inst = k[0]
            known = base[inst]["known"]
            a = rows[k]["found"]
            b = ref_rows[k]["found"]
            ka = rows[k]["feasible"] and is_hit(a, known)
            kb = ref_rows[k]["feasible"] and is_hit(b, known)
            dgap = pct_gap(a, known) - pct_gap(b, known)
            dhit = (1 if ka else 0) - (1 if kb else 0)
            if a < b - 1e-11 * max(1.0, known):
                better += 1
            elif a > b + 1e-11 * max(1.0, known):
                worse += 1
            else:
                equal += 1
            inst_clusters_gap.setdefault(inst, []).append(dgap)
            inst_clusters_hit.setdefault(inst, []).append(float(dhit))
            paired_rows.append({
                "instance": inst, "seed": k[1], "found_cand": f"{a:.15g}",
                "found_ref": f"{b:.15g}", "gap_cand_pp": round(pct_gap(a, known), 6),
                "gap_ref_pp": round(pct_gap(b, known), 6),
                "delta_gap_pp": round(dgap, 6), "hit_cand": int(ka), "hit_ref": int(kb),
            })
        write_csv(stage_root / "analysis" / f"paired_{label}_vs_{ref}.csv",
                  ["instance", "seed", "found_cand", "found_ref", "gap_cand_pp",
                   "gap_ref_pp", "delta_gap_pp", "hit_cand", "hit_ref"], paired_rows)
        deltas = [r["delta_gap_pp"] for r in paired_rows]
        ci_gap = bootstrap_mean_diff(list(inst_clusters_gap.values()),
                                     args.bootstrap, args.bootstrap_seed)
        ci_hit = bootstrap_mean_diff(list(inst_clusters_hit.values()),
                                     args.bootstrap, args.bootstrap_seed)
        paired_summaries[label] = {
            "reference": ref, "pairs": len(keys),
            "better": better, "worse": worse, "equal": equal,
            "mean_delta_gap_pp": round(statistics.mean(deltas), 6) if deltas else None,
            "ci95_delta_gap_pp": [round(x, 6) if x is not None else None for x in ci_gap],
            "mean_delta_hit": round(statistics.mean(r["hit_cand"] - r["hit_ref"] for r in paired_rows), 6) if paired_rows else None,
            "ci95_delta_hit": [round(x, 6) if x is not None else None for x in ci_hit],
            "cluster_gap_diffs": {k: len(v) for k, v in inst_clusters_gap.items()},
            "bootstrap_rounds": args.bootstrap,
            "bootstrap_seed": args.bootstrap_seed,
        }

    analysis_dir = stage_root / "analysis"
    analysis_dir.mkdir(parents=True, exist_ok=True)
    write_csv(analysis_dir / "summary.csv", list(summary_rows[0].keys()), summary_rows)
    write_csv(analysis_dir / "per_instance.csv", list(per_instance_rows[0].keys()), per_instance_rows)
    out = {
        "stage_root": str(stage_root),
        "reference": ref,
        "variants": labels,
        "log_meta": meta,
        "summary": summary_rows,
        "paired": paired_summaries,
    }
    (analysis_dir / "summary.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
    (analysis_dir / "paired_summary.json").write_text(
        json.dumps(paired_summaries, indent=2), encoding="utf-8")

    print(f"stage_root={stage_root} reference={ref}")
    print(f"{'variant':8s} {'runs':>5s} {'feas':>5s} {'hits':>5s} {'mean_pp':>9s} "
          f"{'median_pp':>9s} {'p90_pp':>8s} {'worst_pp':>9s} {'bestK_hits':>10s} {'score':>8s}")
    for r in summary_rows:
        print(f"{r['variant']:8s} {r['runs']:5d} {r['feasible']:5d} {r['hits']:5d} "
              f"{r['mean_gap_pp']:9.4f} {r['median_gap_pp']:9.4f} {r['p90_gap_pp']:8.4f} "
              f"{r['worst_gap_pp']:9.4f} {r['best_of_k_hits']:10d} {r['total_score_best_of_k']:8.5f}")
    for label, s in paired_summaries.items():
        print(f"paired {label} - {ref}: mean_dgap={s['mean_delta_gap_pp']:+.4f}pp "
              f"CI95={s['ci95_delta_gap_pp']} worse/better={s['worse']}/{s['better']} "
              f"mean_dhit={s['mean_delta_hit']:+.4f} CI95={s['ci95_delta_hit']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
