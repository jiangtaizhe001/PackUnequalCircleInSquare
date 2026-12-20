#!/usr/bin/env python3
"""Analyze same-panel screening stage with multiple seed groups and repeat rounds."""
import argparse
import csv
import json
import math
import pathlib
import random
import re
import statistics
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
BOOT_SEED = 37192819
BOOT_ITERS = 50000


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


def load_runs_all(path):
    rows = []
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            row["round"] = int(row["round"])
            row["seed"] = int(row["seed"])
            row["n"] = int(row["n"])
            try:
                row["found_f"] = float(row["found"])
            except (TypeError, ValueError):
                row["found_f"] = None
            row["feasible"] = int(row["feasible"]) if str(row.get("feasible", "")).strip() not in ("", "None") else 0
            row["ok"] = row.get("status") in ("ok", "ok_after_retry") and row["found_f"] is not None and row["feasible"] == 1
            rows.append(row)
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--specs", nargs="+", required=True)
    ap.add_argument("--stage-root", required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    base = load_baseline()
    out_dir = pathlib.Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    specs = [json.loads(pathlib.Path(p).read_text()) for p in args.specs]
    spec0 = specs[0]
    variants = [v["label"] for v in spec0["variants"]]
    instances = spec0["instances"]
    stage_root = pathlib.Path(args.stage_root)

    groups = []
    invalid = []
    samples = defaultdict(dict)  # (gidx, inst, variant, round, seed) -> found / ok
    for gidx, spec in enumerate(specs):
        g = int(spec["seed_group"])
        groups.append(g)
        gd = stage_root / str(g)
        rows = load_runs_all(gd / "runs.csv")
        seeds = [int(s) for s in spec["derived_seeds"]]
        rounds = int(spec["rounds"])
        for row in rows:
            key = (gidx, row["instance"], row["variant"], row["round"], row["seed"])
            samples[key] = {"found": row["found_f"], "ok": row["ok"], "row": row}
        # completeness / validity check: each (inst,variant,round) must have all seeds ok
        for inst in instances:
            for v in variants:
                for rd in range(1, rounds + 1):
                    got = sum(1 for s in seeds if (gidx, inst, v, rd, s) in samples and samples[(gidx, inst, v, rd, s)]["ok"])
                    if got != len(seeds):
                        invalid.append({"group": g, "instance": inst, "variant": v, "round": rd,
                                        "valid_seeds": got, "expected": len(seeds)})

    rounds_by_g = {gidx: int(spec["rounds"]) for gidx, spec in enumerate(specs)}
    seeds_by_g = {gidx: [int(s) for s in spec["derived_seeds"]] for gidx, spec in enumerate(specs)}

    # B[g][inst][variant][round]
    B = {}
    for gidx, g in enumerate(groups):
        for inst in instances:
            for v in variants:
                for rd in range(1, rounds_by_g[gidx] + 1):
                    vals = []
                    for s in seeds_by_g[gidx]:
                        rec = samples.get((gidx, inst, v, rd, s))
                        if rec and rec["ok"]:
                            vals.append(rec["found"])
                    B[(gidx, inst, v, rd)] = min(vals) if len(vals) == len(seeds_by_g[gidx]) else None

    def inst_group_value(gidx, inst, cand, ctrl):
        vals = []
        for rd in range(1, rounds_by_g[gidx] + 1):
            bc = B[(gidx, inst, ctrl, rd)]
            bp = B[(gidx, inst, cand, rd)]
            if bc is None or bp is None:
                return None
            vals.append(100.0 * (bc - bp) / bc)
        return statistics.mean(vals)

    def g5(cand, ctrl, inst_subset=None):
        insts = instances if inst_subset is None else inst_subset
        vals = []
        per_ig = {}
        for gidx in range(len(groups)):
            for inst in insts:
                v = inst_group_value(gidx, inst, cand, ctrl)
                if v is not None:
                    vals.append(v)
                    per_ig[(gidx, inst)] = v
        return (statistics.mean(vals) if vals else float("nan")), per_ig

    def g1(cand, ctrl, inst_subset=None):
        insts = instances if inst_subset is None else inst_subset
        vals = []
        for gidx in range(len(groups)):
            for inst in insts:
                for rd in range(1, rounds_by_g[gidx] + 1):
                    for s in seeds_by_g[gidx]:
                        rc = samples.get((gidx, inst, ctrl, rd, s))
                        rp = samples.get((gidx, inst, cand, rd, s))
                        if rc and rp and rc["ok"] and rp["ok"]:
                            vals.append(100.0 * (rc["found"] - rp["found"]) / rc["found"])
        return statistics.mean(vals) if vals else float("nan")

    def cluster_boot(values_by_n, iters=BOOT_ITERS, seed=BOOT_SEED):
        keys = sorted(values_by_n)
        if not keys:
            return [float("nan"), float("nan")]
        rng = random.Random(seed)
        boots = []
        for _ in range(iters):
            ch = [rng.choice(keys) for _ in keys]
            boots.append(statistics.mean(values_by_n[n] for n in ch))
        boots.sort()
        return [boots[int(0.025 * (len(boots) - 1))], boots[int(0.975 * (len(boots) - 1))]]

    enabled = [i for i in instances if base[i]["n"] >= 24]
    disabled = [i for i in instances if base[i]["n"] < 24]
    compares = []
    for cand, ctrl in (("R", "F"), ("R", "A")):
        if cand not in variants or ctrl not in variants:
            continue
        g5_all, per_ig = g5(cand, ctrl)
        g1_all = g1(cand, ctrl)
        # cluster bootstrap by n (fixed group; and pooled over groups)
        per_n = defaultdict(list)
        for (gidx, inst), v in per_ig.items():
            per_n[base[inst]["n"]].append(v)
        per_n_mean = {n: statistics.mean(v) for n, v in per_n.items()}
        ci_pooled = cluster_boot(per_n_mean)
        per_group = {}
        ci_group = {}
        for gidx, g in enumerate(groups):
            vals = [per_ig[(gidx, inst)] for inst in instances if (gidx, inst) in per_ig]
            per_group[str(g)] = statistics.mean(vals) if vals else float("nan")
            gb_n = defaultdict(list)
            for inst in instances:
                if (gidx, inst) in per_ig:
                    gb_n[base[inst]["n"]].append(per_ig[(gidx, inst)])
            ci_group[str(g)] = cluster_boot({n: statistics.mean(v) for n, v in gb_n.items()})
        per_type = {}
        for tp in ("i", "s"):
            vals = [per_ig[(gidx, base[i]["type"] and i)] for gidx in range(len(groups))
                    for i in instances if base[i]["type"] == tp and (gidx, i) in per_ig]
            per_type[tp] = statistics.mean(vals) if vals else float("nan")
        g5_en, _ = g5(cand, ctrl, enabled)
        g5_dis, _ = g5(cand, ctrl, disabled)
        g1_en = g1(cand, ctrl, enabled)
        g1_dis = g1(cand, ctrl, disabled)
        pos_inst = sum(1 for v in per_ig.values() if v > 0)
        neg_inst = sum(1 for v in per_ig.values() if v < 0)
        compares.append({
            "candidate": cand, "control": ctrl,
            "G5_all": g5_all, "G1_all": g1_all,
            "G5_enabled": g5_en, "G1_enabled": g1_en,
            "G5_disabled": g5_dis, "G1_disabled": g1_dis,
            "CI95_pooled_n_cluster": ci_pooled,
            "per_group": per_group, "per_group_CI95_n_cluster": ci_group,
            "per_type": per_type,
            "per_n": {str(n): per_n_mean[n] for n in sorted(per_n_mean)},
            "positive_inst_group": pos_inst, "negative_inst_group": neg_inst,
            "per_instance_group": {f"{inst}|{groups[gidx]}": v for (gidx, inst), v in sorted(per_ig.items())},
        })

    # direction / sensitivity checks and promotion decision
    decision = {}
    if compares:
        # use both R-F and R-A
        base_ok = all(c["G5_all"] > 0 for c in compares)
        min_gain = min(c["G5_all"] for c in compares)
        threshold_ok = min_gain >= 0.03
        per_group_positive = {}
        per_type_positive = {}
        for c in compares:
            tag = f"{c['candidate']}_vs_{c['control']}"
            per_group_positive[tag] = all(v > 0 for v in c["per_group"].values())
            per_type_positive[tag] = all(v > 0 for v in c["per_type"].values())
        # concentration: single n accounts for >50% of positive sum and all other n <= 0? define share of positive sum
        n_concentration = {}
        for c in compares:
            tag = f"{c['candidate']}_vs_{c['control']}"
            pos_sum = sum(v for v in c["per_n"].values() if v > 0)
            max_share = max((v / pos_sum for v in c["per_n"].values() if v > 0), default=0.0) if pos_sum > 0 else 0.0
            n_concentration[tag] = {"max_positive_n_share": max_share, "concentrated": max_share > 0.5}
        single_group_concentration = not all(per_group_positive.values())
        any_concentrated = single_group_concentration or any(v["concentrated"] for v in n_concentration.values())
        decision = {
            "both_positive": base_ok,
            "min_gain_pp": min_gain,
            "min_gain_ge_0.03": threshold_ok,
            "per_group_all_positive": per_group_positive,
            "per_type_all_positive": per_type_positive,
            "n_concentration": n_concentration,
            "single_group_or_n_concentration": any_concentrated,
            "qualifies_for_validation": bool(base_ok and threshold_ok and not any_concentrated),
            "ruling": ("enter_formal_validation" if (base_ok and threshold_ok and not any_concentrated)
                       else ("sensitivity_pause" if (base_ok and threshold_ok and any_concentrated)
                             else "not_promoted")),
        }

    # write best5 by group and round
    best5_rows = []
    for gidx, g in enumerate(groups):
        for rd in range(1, rounds_by_g[gidx] + 1):
            for inst in instances:
                row = {"stage": spec0["stage"], "seed_group": g, "round": rd,
                       "instance": inst, "n": base[inst]["n"], "type": base[inst]["type"]}
                for v in variants:
                    val = B.get((gidx, inst, v, rd))
                    row[f"B_{v}"] = "" if val is None else f"{val:.15g}"
                for cand, ctrl in (("R", "F"), ("R", "A")):
                    if cand in variants and ctrl in variants:
                        bc = B.get((gidx, inst, ctrl, rd)); bp = B.get((gidx, inst, cand, rd))
                        row[f"imp_{cand}_vs_{ctrl}_pp"] = "" if (bc is None or bp is None) else f"{100*(bc-bp)/bc:.6f}"
                best5_rows.append(row)
    if best5_rows:
        with open(out_dir / "best5-by-group-and-round.csv", "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=list(best5_rows[0].keys()))
            w.writeheader(); w.writerows(best5_rows)

    # comparison.csv rows
    comp_rows = []
    for c in compares:
        tag = f"{c['candidate']}_vs_{c['control']}"
        for scope, g5v, g1v in (("all", c["G5_all"], c["G1_all"]),
                                ("enabled", c["G5_enabled"], c["G1_enabled"]),
                                ("disabled", c["G5_disabled"], c["G1_disabled"])):
            comp_rows.append({"stage": spec0["stage"], "comparison": tag, "scope": scope, "group": "all",
                              "type": "all", "n": "all", "G5_pp": f"{g5v:.6f}", "G1_pp": f"{g1v:.6f}",
                              "CI95_lo": "", "CI95_hi": ""})
        comp_rows.append({"stage": spec0["stage"], "comparison": tag, "scope": "all", "group": "all",
                          "type": "all", "n": "all", "G5_pp": "", "G1_pp": "",
                          "CI95_lo": f"{c['CI95_pooled_n_cluster'][0]:.6f}",
                          "CI95_hi": f"{c['CI95_pooled_n_cluster'][1]:.6f}"})
        for g, v in c["per_group"].items():
            ci = c["per_group_CI95_n_cluster"][g]
            comp_rows.append({"stage": spec0["stage"], "comparison": tag, "scope": "all", "group": g,
                              "type": "all", "n": "all", "G5_pp": f"{v:.6f}", "G1_pp": "",
                              "CI95_lo": f"{ci[0]:.6f}", "CI95_hi": f"{ci[1]:.6f}"})
        for tp, v in c["per_type"].items():
            comp_rows.append({"stage": spec0["stage"], "comparison": tag, "scope": "all", "group": "all",
                              "type": tp, "n": "all", "G5_pp": f"{v:.6f}", "G1_pp": "",
                              "CI95_lo": "", "CI95_hi": ""})
        for n, v in c["per_n"].items():
            comp_rows.append({"stage": spec0["stage"], "comparison": tag, "scope": "all", "group": "all",
                              "type": "all", "n": n, "G5_pp": f"{v:.6f}", "G1_pp": "",
                              "CI95_lo": "", "CI95_hi": ""})
    with open(out_dir / "comparison.csv", "w", newline="", encoding="utf-8") as f:
        fields = ["stage", "comparison", "scope", "group", "type", "n", "G5_pp", "G1_pp", "CI95_lo", "CI95_hi"]
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader(); w.writerows(comp_rows)

    out = {
        "stage": spec0["stage"], "groups": groups, "variants": variants,
        "instances": instances, "rounds_by_group": {str(groups[k]): v for k, v in rounds_by_g.items()},
        "invalid_batches": invalid, "comparisons": compares, "decision": decision,
    }
    (out_dir / "screening.json").write_text(json.dumps(out, indent=2), encoding="utf-8")
    print(f"screening invalid_batches={len(invalid)}")
    for c in compares:
        print(f"{c['candidate']} vs {c['control']}: G5={c['G5_all']:+.4f}pp "
              f"CI_n_cluster=[{c['CI95_pooled_n_cluster'][0]:+.4f},{c['CI95_pooled_n_cluster'][1]:+.4f}] "
              f"G1={c['G1_all']:+.4f} enabled={c['G5_enabled']:+.4f} disabled={c['G5_disabled']:+.4f} "
              f"per_group={ {k: round(v,4) for k,v in c['per_group'].items()} } "
              f"per_type={ {k: round(v,4) for k,v in c['per_type'].items()} }")
    print("decision:", json.dumps(decision, indent=None))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
