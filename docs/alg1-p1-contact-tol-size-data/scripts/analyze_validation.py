#!/usr/bin/env python3
"""Independent validation (stage 3) and small-scale regression (stage 4) analysis."""
import argparse
import json
import math
import pathlib
import random
import re
import statistics
import sys
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
HIT_TOL = 1e-10
BOOT_SEED = 37192748
BOOT_ITERS = 50000


def load_baseline():
    out = {}
    for line in (PROB / "Data" / "0.Baseline.txt").read_text().splitlines():
        p = line.split("\t")
        if len(p) < 6:
            continue
        name = p[1].strip()
        m = re.match(r"n(\d+)([si])\.txt$", name)
        if not m:
            continue
        out[name] = {"n": int(m.group(1)), "type": m.group(2),
                     "timeout": int(p[4]), "best": float(p[5].strip())}
    return out


def parse_log(path):
    rows = []
    for line in pathlib.Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
        parts = line.rstrip("\n").split("\t")
        if len(parts) < 5:
            continue
        try:
            inst, seed = parts[0], int(parts[1])
            found, ms = float(parts[2]), int(float(parts[3]))
            viol = [float(x) for x in parts[4:] if x.strip() != ""]
        except ValueError:
            continue
        feasible = all(abs(v) <= 1e-6 for v in viol)
        rows.append({"instance": inst, "seed": seed, "found": found, "ms": ms,
                     "feasible": feasible, "viol": viol})
    return rows


def load_stage_batch(batch_dir, variant, instances, repeat):
    rows = parse_log(pathlib.Path(batch_dir) / variant / "run.log")
    by = defaultdict(list)
    seen = set()
    dup = 0
    for r in rows:
        if r["instance"] not in instances:
            continue
        key = (r["instance"], r["seed"])
        if key in seen:
            dup += 1
        seen.add(key)
        by[r["instance"]].append(r)
    out = {}
    problems = []
    for inst in instances:
        rs = by.get(inst, [])
        if len(rs) != repeat:
            problems.append((variant, inst, len(rs)))
        out[inst] = rs
    return {"by_inst": out, "dup": dup, "problems": problems, "rows": rows}


def analyze_stage3(base, spec_paths, batch_dirs, out_path):
    instances = None
    repeat = 5
    for sp in spec_paths:
        s = json.loads(pathlib.Path(sp).read_text())
        instances = s["instances"]
        repeat = s["repeat"]
        variants = [v["label"] for v in s["variants"]]
    B = {}  # (variant, instance, batch_idx) -> best
    single = {}  # (variant, instance, batch_idx) -> list of run found values ordered by seed
    problems = []
    all_feasible = True
    for bi, bdir in enumerate(batch_dirs):
        dirs = [d for d in (bdir / v for v in variants) if (d / "run.log").is_file()]
        for v in variants:
            d = load_stage_batch(bdir, v, instances, repeat)
            problems.extend(d["problems"])
            if d["dup"]:
                problems.append((v, "duplicates", d["dup"]))
            for inst in instances:
                rs = sorted(d["by_inst"][inst], key=lambda r: r["seed"])
                if any(not r["feasible"] for r in rs):
                    all_feasible = False
                vals = [r["found"] for r in rs]
                single[(v, inst, bi)] = vals
                B[(v, inst, bi)] = min(vals) if vals else float("inf")

    def g5(cand, ctrl, inst_subset=None, batches=(0, 1)):
        insts = instances if inst_subset is None else inst_subset
        vals = []
        per_ib = {}
        for inst in insts:
            for bi in batches:
                b = B[(ctrl, inst, bi)]
                p = B[(cand, inst, bi)]
                val = 100.0 * (b - p) / b
                vals.append(val)
                per_ib[(inst, bi)] = val
        return statistics.mean(vals), per_ib

    def g1(cand, ctrl, inst_subset=None):
        insts = instances if inst_subset is None else inst_subset
        vals = []
        for inst in insts:
            for bi in (0, 1):
                cs = single[(ctrl, inst, bi)]
                ps = single[(cand, inst, bi)]
                for j in range(min(len(cs), len(ps))):
                    vals.append(100.0 * (cs[j] - ps[j]) / cs[j])
        return statistics.mean(vals)

    def hit_stats(v):
        hits = 0
        total = 0
        score_sum = 0.0
        for inst in instances:
            b = base[inst]["best"]
            for bi in (0, 1):
                for val in single[(v, inst, bi)]:
                    total += 1
                    if val <= b + HIT_TOL:
                        hits += 1
                    r = max(0.0, abs(val - b) / b)
                    score_sum += math.exp(-r)
        return {"hits": hits, "total": total, "practical_score": score_sum}

    res = {
        "candidate": "C", "variants": variants, "instances": instances,
        "problems": [list(p) for p in problems], "all_feasible": all_feasible,
        "per_variant": {v: hit_stats(v) for v in variants},
        "comparisons": {},
    }
    controls = ["F", "A"]
    for ctrl in controls:
        g5_all, per_ib = g5("C", ctrl)
        g5_b0, _ = g5("C", ctrl, batches=(0,))
        g5_b1, _ = g5("C", ctrl, batches=(1,))
        g1_val = g1("C", ctrl)
        # cluster bootstrap by circle count
        n_groups = defaultdict(list)
        for inst in instances:
            n_groups[base[inst]["n"]].append(inst)
        keys = sorted(n_groups)
        rng = random.Random(BOOT_SEED)
        boot = []
        for _ in range(BOOT_ITERS):
            chosen = [rng.choice(keys) for _ in keys]
            vals = []
            for n in chosen:
                for inst in n_groups[n]:
                    for bi in (0, 1):
                        b = B[(ctrl, inst, bi)]
                        p = B[("C", inst, bi)]
                        vals.append(100.0 * (b - p) / b)
            boot.append(statistics.mean(vals))
        boot.sort()
        def pct(q):
            idx = int(q * (len(boot) - 1))
            return boot[idx]
        # leave-one-n-out
        loo = {}
        for n in keys:
            subset = [i for i in instances if base[i]["n"] != n]
            loo[str(n)] = g5("C", ctrl, inst_subset=subset)[0]
        # per-n mean over i,b
        per_n = {str(n): statistics.mean(per_ib[(inst, bi)] for inst in n_groups[n] for bi in (0, 1))
                 for n in keys}
        # paired sign test on instance-batch contributions (positive = candidate better)
        diffs = []
        for inst in instances:
            for bi in (0, 1):
                b = B[(ctrl, inst, bi)]
                p = B[("C", inst, bi)]
                diffs.append(b - p)
        pos = sum(1 for d in diffs if d > 1e-12 * max(1.0, abs(d)))
        neg = sum(1 for d in diffs if d < -1e-12 * max(1.0, abs(d)))
        zero = len(diffs) - pos - neg
        p_value = 0.0
        if pos + neg > 0:
            m = pos + neg
            k = min(pos, neg)
            # two-sided exact binomial under p=0.5
            p_value = min(1.0, 2.0 * sum(math.comb(m, i) for i in range(0, k + 1)) / (2 ** m))
        res["comparisons"][ctrl] = {
            "G5": g5_all, "G5_batch0": g5_b0, "G5_batch1": g5_b1,
            "G1": g1_val, "G5_minus_G1": g5_all - g1_val,
            "bootstrap_CI95": [pct(0.025), pct(0.975)],
            "leave_one_n_out": loo, "per_n": per_n,
            "per_instance_batch": {f"{inst}|b{bi}": v for (inst, bi), v in per_ib.items()},
            "sign_test": {"pos": pos, "neg": neg, "zero": zero, "p_two_sided": p_value},
        }
    # optional addon comparisons (R/D candidate vs G same T / A2 same T) on enabled interval
    if "G_sameT" in variants:
        meta = json.loads(pathlib.Path(spec_paths[0]).read_text())
        T = None
        # find T from candidate variant params if present in spec
        for v in meta["variants"]:
            if v["label"] == "C":
                T = int(v["params"].get("contactAdaptiveMinCircles", 0))
        enabled = [i for i in instances if base[i]["n"] >= (T if T is not None else 0)]
        add = {}
        for extra in ("G_sameT", "A2_sameT"):
            if extra not in variants:
                continue
            g, _ = g5("C", extra, inst_subset=enabled)
            gb0, _ = g5("C", extra, inst_subset=enabled, batches=(0,))
            gb1, _ = g5("C", extra, inst_subset=enabled, batches=(1,))
            add[extra] = {"G5_enabled": g, "G5_enabled_batch0": gb0, "G5_enabled_batch1": gb1,
                          "n_enabled_instances": len(enabled)}
        res["addon_comparisons"] = add
    # adoption decision
    pass_cond = {}
    for ctrl in controls:
        c = res["comparisons"][ctrl]
        pass_cond[ctrl] = {
            "G5_ge_0.03": c["G5"] >= 0.03,
            "both_batches_positive": c["G5_batch0"] > 0 and c["G5_batch1"] > 0,
            "CI_lower_gt_0": c["bootstrap_CI95"][0] > 0,
            "all_leave_one_out_positive": all(v > 0 for v in c["leave_one_n_out"].values()),
            "G1_ge_-0.02": c["G1"] >= -0.02,
        }
    res["adoption_checks"] = pass_cond
    res["adopted"] = (all(all(d.values()) for d in pass_cond.values()) and all_feasible
                      and not problems)
    if "addon_comparisons" in res:
        ok_addon = True
        for extra, vals in res["addon_comparisons"].items():
            ok_addon = ok_addon and vals["G5_enabled"] > 0 and vals["G5_enabled_batch0"] > 0 and vals["G5_enabled_batch1"] > 0
        res["adoption_checks"]["addon_positive"] = ok_addon
        res["adopted"] = res["adopted"] and ok_addon
    pathlib.Path(out_path).write_text(json.dumps(res, indent=2), encoding="utf-8")
    print(f"stage3 variants={variants} problems={len(problems)} feasible={all_feasible}")
    for ctrl in controls:
        c = res["comparisons"][ctrl]
        print(f"  C vs {ctrl}: G5={c['G5']:+.4f}pp [{c['bootstrap_CI95'][0]:+.4f},{c['bootstrap_CI95'][1]:+.4f}] "
              f"b0={c['G5_batch0']:+.4f} b1={c['G5_batch1']:+.4f} G1={c['G1']:+.4f} "
              f"sign +{c['sign_test']['pos']}/-{c['sign_test']['neg']} p={c['sign_test']['p_two_sided']:.4g}")
        print(f"    checks={pass_cond[ctrl]}")
    if "addon_comparisons" in res:
        print("  addons:", res["addon_comparisons"])
    print(f"  adopted={res['adopted']}")
    return res


def analyze_stage4(base, spec_path, batch_dir, out_path):
    spec = json.loads(pathlib.Path(spec_path).read_text())
    instances = spec["instances"]
    repeat = spec["repeat"]
    variants = [v["label"] for v in spec["variants"]]
    data = {}
    problems = []
    for v in variants:
        d = load_stage_batch(batch_dir, v, instances, repeat)
        data[v] = d
        problems.extend(d["problems"])
    L0 = [i for i in instances if base[i]["n"] <= 6]
    L1 = [i for i in instances if 7 <= base[i]["n"] <= 15]
    res = {"variants": variants, "problems": [list(p) for p in problems], "L0": {}, "L1": {}}
    for v in variants:
        for tag, subset in (("L0", L0), ("L1", L1)):
            hits = total = 0
            gaps = []
            for inst in subset:
                b = base[inst]["best"]
                for r in data[v]["by_inst"][inst]:
                    total += 1
                    gaps.append(100.0 * max(0.0, r["found"] - b) / b)
                    if r["feasible"] and r["found"] <= b + HIT_TOL:
                        hits += 1
            res[tag][v] = {"hits": hits, "total": total, "mean_gap_pp": statistics.mean(gaps)}
    # single-run paired mean gap difference (C - F) and (C - A) on L1
    paired = {}
    for ctrl in ("F", "A"):
        if ctrl not in variants or "C" not in variants:
            continue
        diffs = []
        hit_diff = 0
        for inst in L1:
            b = base[inst]["best"]
            cf = {r["seed"]: r for r in data["C"]["by_inst"][inst]}
            ct = {r["seed"]: r for r in data[ctrl]["by_inst"][inst]}
            for seed in sorted(set(cf) & set(ct)):
                gc = 100.0 * max(0.0, cf[seed]["found"] - b) / b
                gt = 100.0 * max(0.0, ct[seed]["found"] - b) / b
                diffs.append(gc - gt)  # positive means candidate gap increased
                hc = int(cf[seed]["feasible"] and cf[seed]["found"] <= b + HIT_TOL)
                ht = int(ct[seed]["feasible"] and ct[seed]["found"] <= b + HIT_TOL)
                hit_diff += hc - ht
        paired[ctrl] = {"mean_gap_increase_pp": statistics.mean(diffs) if diffs else float("nan"),
                        "hit_delta": hit_diff}
    res["paired_L1"] = paired
    checks = {
        "complete": not problems,
        "L0_C_hits_20_of_20": res["L0"].get("C", {}).get("hits") == res["L0"].get("C", {}).get("total") == 20,
        "L1_hit_drop_vs_F_le_1": paired.get("F", {}).get("hit_delta", -999) >= -1,
        "L1_mean_gap_increase_vs_F_le_0.02": paired.get("F", {}).get("mean_gap_increase_pp", 999) <= 0.02,
        "L1_mean_gap_increase_vs_A_le_0.02": paired.get("A", {}).get("mean_gap_increase_pp", 999) <= 0.02,
    }
    res["checks"] = checks
    res["passed"] = all(checks.values())
    pathlib.Path(out_path).write_text(json.dumps(res, indent=2), encoding="utf-8")
    print("stage4 L0:", {v: res["L0"][v] for v in variants})
    print("stage4 L1:", {v: res["L1"][v] for v in variants})
    print("stage4 paired:", paired)
    print("stage4 checks:", checks, "passed=", res["passed"])
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("which", choices=["stage3", "stage4"])
    ap.add_argument("--spec", nargs="+", required=True)
    ap.add_argument("--dirs", nargs="+", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    base = load_baseline()
    if args.which == "stage3":
        analyze_stage3(base, args.spec, [pathlib.Path(d) for d in args.dirs], args.out)
    else:
        analyze_stage4(base, args.spec[0], pathlib.Path(args.dirs[0]), args.out)


if __name__ == "__main__":
    main()
