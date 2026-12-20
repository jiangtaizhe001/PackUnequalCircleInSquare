#!/usr/bin/env python3
"""Analyze a screening stage (stage 1 or stage 2) according to the plan.

Stage 1: assemble G(T), R(T,k) and D(T,k1,k2) from the full-open variant logs.
Stage 2: compare directly run candidate variants listed in the stage spec.

Outputs JSON + readable summary and (for stage 1) writes selected candidates
that can be used to build the next stage.
"""
import argparse
import json
import math
import pathlib
import re
import statistics
import sys
from collections import defaultdict

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
TIE_PP = 0.01
D_MIN_GAIN_PP = 0.02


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
        out[name] = {
            "n": int(m.group(1)), "type": m.group(2),
            "timeout": int(p[4]), "best": float(p[5].strip()),
        }
    return out


def parse_log(path):
    rows = []
    for line in pathlib.Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
        parts = line.rstrip("\n").split("\t")
        if len(parts) < 5:
            continue
        try:
            inst = parts[0]
            seed = int(parts[1])
            found = float(parts[2])
            ms = int(float(parts[3]))
            viol = [float(x) for x in parts[4:] if x.strip() != ""]
        except ValueError:
            continue
        feasible = all(abs(v) <= 1e-6 for v in viol)
        rows.append({"instance": inst, "seed": seed, "found": found, "ms": ms,
                     "viol": viol, "feasible": feasible})
    return rows


def load_variant(stage_root, label, expected_instances, expected_repeat):
    log = stage_root / label / "run.log"
    rows = parse_log(log)
    by_inst = defaultdict(list)
    keys = set()
    dup = 0
    for r in rows:
        if r["instance"] not in expected_instances:
            continue
        key = (r["instance"], r["seed"])
        if key in keys:
            dup += 1
        keys.add(key)
        by_inst[r["instance"]].append(r)
    missing = []
    B = {}
    feas_count = 0
    total = 0
    for inst in expected_instances:
        rs = by_inst.get(inst, [])
        total += len(rs)
        feas = [r for r in rs if r["feasible"]]
        feas_count += len(feas)
        if len(rs) != expected_repeat or dup:
            missing.append((inst, len(rs)))
        if feas:
            B[inst] = min(r["found"] for r in feas)
        elif rs:
            B[inst] = float("inf")
    return {"rows": rows, "B": B, "missing": missing, "duplicates": dup,
            "feasible": feas_count, "total": total}


def g5(policy_B, control_B, instances):
    vals = []
    per_inst = {}
    for inst in instances:
        b = control_B[inst]
        p = policy_B[inst]
        v = 100.0 * (b - p) / b
        per_inst[inst] = v
        vals.append(v)
    return statistics.mean(vals) if vals else float("nan"), per_inst


def effective_cap(k, n, L_ref, max_tol=2e-3, base=1e-6):
    lay_s = math.sqrt(n) / L_ref
    return max(base, min(max_tol, k * lay_s)) if k > 0 else max(base, max_tol)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--stage-dir", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    spec = json.loads(pathlib.Path(args.spec).read_text())
    stage_root = pathlib.Path(args.stage_dir)
    base = load_baseline()
    instances = spec["instances"]
    repeat = int(spec["repeat"])
    labels = [v["label"] for v in spec["variants"]]

    data = {}
    problems = {}
    for label in labels:
        d = load_variant(stage_root, label, instances, repeat)
        data[label] = d
        if d["missing"] or d["duplicates"] or d["feasible"] != d["total"]:
            problems[label] = {
                "missing": d["missing"][:10], "duplicates": d["duplicates"],
                "feasible": d["feasible"], "total": d["total"],
            }
    labels_list = spec["variants"]
    stage_kind = spec.get("analysis", "stage1")

    if stage_kind == "stage1":
        B = {lab: data[lab]["B"] for lab in labels}
        Ts = [int(t) for t in spec.get("thresholds", [16, 24, 32, 40, 50, 64])]
        ks = [float(k) for k in spec.get("coefficients", [0.001, 0.002, 0.004, 0.008, 0.016])]

        def klabel(k):
            if abs(k - 0.001) < 1e-12: return "001"
            if abs(k - 0.002) < 1e-12: return "002"
            if abs(k - 0.004) < 1e-12: return "004"
            if abs(k - 0.008) < 1e-12: return "008"
            if abs(k - 0.016) < 1e-12: return "016"
            return f"{k:.0e}"

        policies = []

        def add_policy(family, desc, Bp, extra):
            gF, piF = g5(Bp, B["F"], instances)
            gA, piA = g5(Bp, B["A"], instances)
            gA2, piA2 = g5(Bp, B["A2"], instances) if "A2" in B else (float("nan"), {})
            score = min(gF, gA)
            policies.append({
                "family": family, "desc": desc, "G5_vs_F": gF, "G5_vs_A": gA,
                "G5_vs_A2": gA2, "score": score, **extra,
                "per_instance_vs_F": piF, "per_instance_vs_A": piA,
            })

        for T in Ts:
            Bp = {inst: (B["F"][inst] if base[inst]["n"] < T else B["A"][inst]) for inst in instances}
            add_policy("G", f"G(T={T})", Bp, {"T": T, "tiers": 1, "coeff": 0.0})
        for T in Ts:
            for k in ks:
                rlab = "R" + klabel(k)
                Bp = {inst: (B["F"][inst] if base[inst]["n"] < T else B[rlab][inst]) for inst in instances}
                add_policy("R", f"R(T={T},k={k})", Bp, {"T": T, "k": k, "tiers": 1, "coeff": k})
        # dual-tier: only T<64, k1!=k2, and effective caps distinguishable on n>=64 instances
        high_insts = [i for i in instances if base[i]["n"] >= 64]
        for T in Ts:
            if T >= 64:
                continue
            for k1 in ks:
                for k2 in ks:
                    if k1 == k2:
                        continue
                    caps1 = [effective_cap(k1, base[i]["n"], base[i]["best"]) for i in high_insts]
                    caps2 = [effective_cap(k2, base[i]["n"], base[i]["best"]) for i in high_insts]
                    if not any(abs(a - b) > 1e-12 for a, b in zip(caps1, caps2)):
                        continue
                    r1, r2 = "R" + klabel(k1), "R" + klabel(k2)
                    Bp = {}
                    for inst in instances:
                        n = base[inst]["n"]
                        if n < T:
                            Bp[inst] = B["F"][inst]
                        elif n < 64:
                            Bp[inst] = B[r1][inst]
                        else:
                            Bp[inst] = B[r2][inst]
                    add_policy("D", f"D(T={T},k1={k1},k2={k2})", Bp,
                               {"T": T, "k1": k1, "k2": k2, "tiers": 2,
                                "coeff": max(k1, k2), "coeff_pair": (k1, k2)})

        def tie_key(p):
            # fewer tiers, then smaller coefficient(s), then higher threshold
            pair = p.get("coeff_pair", (p.get("coeff", 0.0), p.get("coeff", 0.0)))
            return (p["tiers"], p["coeff"], pair[0], pair[1], -p["T"])

        best_per_family = {}
        for fam in ("G", "R", "D"):
            fam_pol = [p for p in policies if p["family"] == fam]
            if not fam_pol:
                continue
            top = max(p["score"] for p in fam_pol)
            near = [p for p in fam_pol if p["score"] >= top - TIE_PP]
            # prefer fewer tiers within family, then coefficient, then higher T
            chosen = min(near, key=tie_key)
            best_per_family[fam] = {
                "chosen": chosen, "family_best_score": top,
                "near_count": len(near),
            }
        # D pruning
        d_note = None
        if "D" in best_per_family and ("G" in best_per_family or "R" in best_per_family):
            single_best = max(best_per_family[f]["chosen"]["score"] for f in ("G", "R") if f in best_per_family)
            dgain = best_per_family["D"]["chosen"]["score"] - single_best
            d_note = {"single_best": single_best, "D_gain_pp": dgain,
                      "keep_D": dgain >= D_MIN_GAIN_PP}
            if dgain < D_MIN_GAIN_PP:
                best_per_family["D"]["stopped"] = True

        promoted = []
        for fam in ("G", "R", "D"):
            if fam not in best_per_family:
                continue
            info = best_per_family[fam]
            if info.get("stopped"):
                continue
            ch = info["chosen"]
            if ch["G5_vs_F"] > 0 and ch["G5_vs_A"] > 0:
                promoted.append({"family": fam, **{k: v for k, v in ch.items()
                                                   if not k.startswith("per_instance")}})
        out = {
            "stage": spec["stage"], "seed": spec["seed"], "problems": problems,
            "n_instances": len(instances),
            "policies": [{k: v for k, v in p.items() if not k.startswith("per_instance")} for p in policies],
            "best_per_family": {fam: {
                "chosen": {k: v for k, v in info["chosen"].items() if not k.startswith("per_instance")},
                "family_best_score": info["family_best_score"],
                "near_count": info["near_count"],
                "stopped": info.get("stopped", False),
            } for fam, info in best_per_family.items()},
            "d_check": d_note,
            "promoted": promoted,
        }
        pathlib.Path(args.out).write_text(json.dumps(out, indent=2), encoding="utf-8")
        print(f"stage={spec['stage']} instances={len(instances)} policies={len(policies)} problems={problems}")
        for fam in ("G", "R", "D"):
            if fam in best_per_family:
                ch = best_per_family[fam]["chosen"]
                print(f"  best {fam}: {ch['desc']:28s} score={ch['score']:+.4f}pp "
                      f"vsF={ch['G5_vs_F']:+.4f} vsA={ch['G5_vs_A']:+.4f} vsA2={ch['G5_vs_A2']:+.4f}"
                      f" stopped={best_per_family[fam].get('stopped', False)}")
        print(f"  D check: {d_note}")
        print(f"  promoted: {[p['desc'] for p in promoted]}")
    else:
        # stage 2: candidate variants were run directly; evaluate their logs vs F and A
        B = {lab: data[lab]["B"] for lab in labels}
        vmeta = {v["label"]: v for v in spec["variants"]}
        candidates = []
        for lab in labels:
            if lab in ("F", "A", "A2"):
                continue
            gF, piF = g5(B[lab], B["F"], instances)
            gA, piA = g5(B[lab], B["A"], instances)
            gA2, piA2 = g5(B[lab], B["A2"], instances) if "A2" in B else (float("nan"), {})
            meta = vmeta[lab]
            candidates.append({
                "label": lab, "family": meta.get("family"), "desc": meta.get("desc", lab),
                "T": meta.get("T", 0), "tiers": meta.get("tiers", 1), "coeff": meta.get("coeff", 0.0),
                "G5_vs_F": gF, "G5_vs_A": gA, "G5_vs_A2": gA2,
                "score": min(gF, gA),
                "per_instance_vs_F": piF, "per_instance_vs_A": piA,
            })
        out = {"stage": spec["stage"], "seed": spec["seed"], "problems": problems,
               "candidates": [{k: v for k, v in c.items() if not k.startswith("per_instance")}
                              for c in candidates]}
        if candidates:
            top = max(c["score"] for c in candidates)
            near = [c for c in candidates if c["score"] >= top - TIE_PP]
            # prefer fewer tiers / smaller coeffs is encoded by spec order; use explicit metadata if present
            chosen = min(near, key=lambda c: (c.get("tiers", 1), c.get("coeff", 0.0), -c.get("T", 0), c["label"]))
            out["chosen"] = {k: v for k, v in chosen.items() if not k.startswith("per_instance")}
            out["promoted"] = bool(chosen["G5_vs_F"] > 0 and chosen["G5_vs_A"] > 0)
            print(f"stage2 chosen={chosen['desc']} score={chosen['score']:+.4f}pp "
                  f"vsF={chosen['G5_vs_F']:+.4f} vsA={chosen['G5_vs_A']:+.4f} promoted={out['promoted']}")
        pathlib.Path(args.out).write_text(json.dumps(out, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
