#!/usr/bin/env python3
"""Build stage 2/3/4 specs from previous screening outputs."""
import argparse
import json
import pathlib
import sys

WORK = pathlib.Path(__file__).resolve().parents[1]


def params_for_candidate(cand):
    fam = cand["family"]
    T = int(cand.get("T", 0))
    if fam == "G":
        return {
            "useAdaptiveContactTol": True, "contactTolMax": 1e-3,
            "contactAdaptiveMinCircles": T, "contactRelativeSplit": 0,
            "contactTolRelMax": 0.0, "contactTolRelMaxLarge": 0.0,
        }
    if fam == "R":
        return {
            "useAdaptiveContactTol": True, "contactTolMax": 2e-3,
            "contactAdaptiveMinCircles": T, "contactRelativeSplit": 0,
            "contactTolRelMax": float(cand["k"]), "contactTolRelMaxLarge": 0.0,
        }
    if fam == "D":
        return {
            "useAdaptiveContactTol": True, "contactTolMax": 2e-3,
            "contactAdaptiveMinCircles": T, "contactRelativeSplit": 64,
            "contactTolRelMax": float(cand["k1"]), "contactTolRelMaxLarge": float(cand["k2"]),
        }
    raise ValueError(f"unknown family {fam}")


def label_for_candidate(cand):
    fam = cand["family"]
    T = int(cand.get("T", 0))

    def ktag(k):
        k = float(k)
        return {0.001: "001", 0.002: "002", 0.004: "004", 0.008: "008", 0.016: "016"}.get(
            round(k, 12), f"{k:g}".replace(".", "p"))

    if fam == "G":
        return f"G{T}"
    if fam == "R":
        return f"R{T}k{ktag(cand['k'])}"
    if fam == "D":
        return f"D{T}k{ktag(cand['k1'])}k{ktag(cand['k2'])}"
    raise ValueError(fam)


def make_stage2(screening_path, out_path):
    scr = json.loads(pathlib.Path(screening_path).read_text())
    promoted = scr.get("promoted", [])
    if not promoted:
        raise SystemExit("stage 1 没有同时改善 F 和 A 的候选，按计划停止晋级")
    variants = [
        {"label": "F", "family": "F", "desc": "fixed 1e-6",
         "params": {"useAdaptiveContactTol": False}},
        {"label": "A", "family": "A", "desc": "adaptive absolute 1e-3",
         "params": {"useAdaptiveContactTol": True, "contactTolMax": 1e-3}},
    ]
    for cand in promoted:
        variants.append({
            "label": label_for_candidate(cand), "family": cand["family"],
            "desc": cand["desc"], "T": cand.get("T"), "tiers": cand.get("tiers", 1),
            "coeff": cand.get("coeff", 0.0),
            "params": params_for_candidate(cand),
        })
    insts = [f"n{n}{t}.txt" for n in [13, 20, 28, 36, 44, 52, 72, 88, 96] for t in ("s", "i")]
    spec = {
        "stage": "stage2", "analysis": "stage2", "seed": 37192743,
        "repeat": 5, "timeout": 25, "instances": insts, "variants": variants,
    }
    pathlib.Path(out_path).write_text(json.dumps(spec, indent=2), encoding="utf-8")
    print(f"stage2 spec: {len(insts)} instances x {len(variants)} variants x 5 = {len(insts)*len(variants)*5} runs")
    for v in variants:
        print(" ", v["label"], v.get("desc"), v["params"])


def truncation_for_candidate(cand, replay_csv):
    """Fraction of enabled snapshots where the relative cap is clipped by contactTolMax."""
    import csv
    fam = cand.get("family")
    if fam not in ("R", "D"):
        return {"clipped_fraction": 0.0, "at_cap_fraction": 0.0, "n_enabled": 0}
    split = int(cand.get("T", 0))
    k1 = float(cand.get("k", cand.get("k1", 0.0)))
    k2 = float(cand.get("k2", k1))
    by_inst = {}
    with open(replay_csv, newline="") as f:
        for row in csv.DictReader(f):
            n = int(row["n"])
            # use A2-like raw snapshot cap? replay only has full-open variants A/A2/R*
            if n < split:
                continue
            k = k2 if (fam == "D" and n >= 64) else k1
            lay_s = float(row["lay_s"])
            cap_expected = min(2e-3, k * lay_s) if k * lay_s > 1e-6 else 1e-6
            max_expected = max(1e-6, cap_expected)
            clipped = (k * lay_s) > 2e-3
            key = row["snapshot"]
            by_inst.setdefault(key, {"n": n, "clipped": clipped, "lay_s": lay_s})
    if not by_inst:
        return {"clipped_fraction": 0.0, "at_cap_fraction": 0.0, "n_enabled": 0}
    clipped = sum(1 for v in by_inst.values() if v["clipped"])
    return {"clipped_fraction": clipped / len(by_inst), "n_enabled": len(by_inst),
            "snapshots_clipped": clipped, "snapshots_enabled": len(by_inst)}


def make_stage3(stage2_spec_path, screening_path, out_spec_dir, replay_csv):
    spec2 = json.loads(pathlib.Path(stage2_spec_path).read_text())
    scr2 = json.loads(pathlib.Path(screening_path).read_text())
    chosen = scr2.get("chosen")
    if not chosen:
        raise SystemExit("stage 2 没有候选")
    label_c = chosen["label"]
    v_c = next(v for v in spec2["variants"] if v["label"] == label_c)
    variants = [
        {"label": "F", "family": "F", "params": {"useAdaptiveContactTol": False}},
        {"label": "A", "family": "A", "params": {"useAdaptiveContactTol": True, "contactTolMax": 1e-3}},
        {"label": "C", "family": v_c["family"], "desc": v_c.get("desc"),
         "T": v_c.get("T"), "params": v_c["params"]},
    ]
    info = {}
    fam = v_c["family"]
    T = int(v_c.get("T", 0) or 0)
    if fam in ("R", "D"):
        g_params = {
            "useAdaptiveContactTol": True, "contactTolMax": 1e-3,
            "contactAdaptiveMinCircles": T, "contactRelativeSplit": 0,
            "contactTolRelMax": 0.0, "contactTolRelMaxLarge": 0.0,
        }
        variants.append({"label": "G_sameT", "family": "G", "desc": f"G(T={T})", "params": g_params})
        info["added_G"] = True
        tr = truncation_for_candidate(chosen, replay_csv)
        info["truncation"] = tr
        # Operational definition of "截断比例较高": at least 25% of enabled snapshots clipped by 2e-3.
        if tr.get("clipped_fraction", 0.0) >= 0.25:
            a2_params = {
                "useAdaptiveContactTol": True, "contactTolMax": 2e-3,
                "contactAdaptiveMinCircles": T, "contactRelativeSplit": 0,
                "contactTolRelMax": 0.0, "contactTolRelMaxLarge": 0.0,
            }
            variants.append({"label": "A2_sameT", "family": "A2", "desc": f"A2(T={T})", "params": a2_params})
            info["added_A2"] = True
    insts = [f"n{n}{t}.txt" for n in [14, 18, 26, 34, 42, 54, 68, 84, 98] for t in ("s", "i")]
    out_dir = pathlib.Path(out_spec_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    for seed in (37192744, 37192745):
        spec = {
            "stage": "stage3", "analysis": "stage3", "seed": seed,
            "repeat": 5, "timeout": None, "instances": insts, "variants": variants,
        }
        (out_dir / f"stage3_{seed}_spec.json").write_text(json.dumps(spec, indent=2), encoding="utf-8")
    (out_dir / "stage3_meta.json").write_text(json.dumps({
        "candidate_label": label_c, "candidate_family": fam, "candidate_desc": v_c.get("desc"),
        "T": T, **info,
    }, indent=2), encoding="utf-8")
    print("stage3 candidate:", label_c, fam, v_c.get("desc"))
    print("stage3 variants:", [v["label"] for v in variants])
    print("stage3 info:", info)
    print(f"stage3 runs per batch: {len(insts)} x {len(variants)} x 5 = {len(insts)*len(variants)*5}")


def make_stage4(stage2_spec_path, screening_path, out_path):
    spec2 = json.loads(pathlib.Path(stage2_spec_path).read_text())
    scr2 = json.loads(pathlib.Path(screening_path).read_text())
    chosen = scr2["chosen"]
    v_c = next(v for v in spec2["variants"] if v["label"] == chosen["label"])
    variants = [
        {"label": "F", "family": "F", "params": {"useAdaptiveContactTol": False}},
        {"label": "A", "family": "A", "params": {"useAdaptiveContactTol": True, "contactTolMax": 1e-3}},
        {"label": "C", "family": v_c["family"], "desc": v_c.get("desc"),
         "T": v_c.get("T"), "params": v_c["params"]},
    ]
    insts = [f"n{n}{t}.txt" for n in range(5, 16) for t in ("s", "i")]
    spec = {
        "stage": "stage4", "analysis": "stage4", "seed": 37192746,
        "repeat": 5, "timeout": None, "instances": insts, "variants": variants,
    }
    pathlib.Path(out_path).write_text(json.dumps(spec, indent=2), encoding="utf-8")
    print(f"stage4 spec: {len(insts)} instances x {len(variants)} variants x 5 = {len(insts)*len(variants)*5} runs")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["stage2", "stage3", "stage4"])
    ap.add_argument("--screening", required=True)
    ap.add_argument("--stage2-spec")
    ap.add_argument("--out", required=True)
    ap.add_argument("--replay", default=str(WORK / "stage0" / "replay.csv"))
    args = ap.parse_args()
    if args.cmd == "stage2":
        make_stage2(args.screening, args.out)
    elif args.cmd == "stage3":
        make_stage3(args.stage2_spec, args.screening, args.out, args.replay)
    else:
        make_stage4(args.stage2_spec, args.screening, args.out)


if __name__ == "__main__":
    main()
