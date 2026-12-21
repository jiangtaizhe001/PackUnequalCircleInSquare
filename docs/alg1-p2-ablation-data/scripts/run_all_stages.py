#!/usr/bin/env python3
"""Run the complete P2 ablation experiment end-to-end:

  stage0  offline mechanism probes
  stage1  14-instance x 5-seed x 5-arm screening (seed 20261224)
  stage2  full level-1 confirmation (seed 20261221, 10 seeds; V0, V_FULL, best stage1 arm)
  stage3  L0 regression, boundary panel, large-n tail, benchmark-timeout large-n check
          (seed 20261223)

Stage 2 chooses its third arm automatically from the stage-1 paired analysis unless
--stage2-candidate is given.  Every stage is analyzed after its logs are written.
All outputs go under Results/p2-ablation/.  --fresh removes only this experiment's
previous Results/p2-ablation tree, pucs_p2var_* binaries and the stage executables /
Submission log directories created by this experiment; other SDK data and archived
P1/P0 executables are left untouched.
"""
import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parents[2]
PROB = ROOT / "PackUnequalCircleInSquare"
SRC = PROB / "Src"
RESULTS_ROOT = ROOT / "Results" / "p2-ablation"
SPECS_DIR = RESULTS_ROOT / "specs"
BASELINE = PROB / "Data" / "0.Baseline.txt"
MINGW_BIN = r"D:\mingw64\bin"

STAGE1_ROOT = RESULTS_ROOT / "stage1" / "20261224"
STAGE2_ROOT = RESULTS_ROOT / "stage2" / "20261221"
STAGE3_SEED = "20261223"

STAGE3_SUBPANELS = {
    "stage3_l0": {
        "stage": "stage3_l0",
        "seed": 20261223,
        "repeat": 5,
        "instances": ["n5s.txt", "n5i.txt", "n6s.txt", "n6i.txt"],
        "timeout": None,
        "timeout_overrides": {},
    },
    "stage3_boundary": {
        "stage": "stage3_boundary",
        "seed": 20261223,
        "repeat": 3,
        "instances": [
            "n16s.txt", "n16i.txt", "n31s.txt", "n31i.txt",
            "n32s.txt", "n32i.txt", "n40s.txt", "n40i.txt",
            "n41s.txt", "n41i.txt",
        ],
        "timeout": 25,
        "timeout_overrides": {},
    },
    "stage3_tail": {
        "stage": "stage3_tail",
        "seed": 20261223,
        "repeat": 5,
        "instances": [
            "n50s.txt", "n50i.txt", "n80s.txt", "n80i.txt",
            "n100s.txt", "n100i.txt",
        ],
        "timeout": 60,
        "timeout_overrides": {},
    },
    "stage3_baseline": {
        "stage": "stage3_baseline",
        "seed": 20261223,
        "repeat": 3,
        "instances": ["n50s.txt", "n50i.txt", "n100s.txt", "n100i.txt"],
        "timeout": None,
        "timeout_overrides": {},
    },
}


def env_with_mingw():
    env = os.environ.copy()
    env["PATH"] = MINGW_BIN + os.pathsep + env.get("PATH", "")
    env.pop("PJ_DUMP_FILE", None)
    return env


def run_cmd(cmd, log_path=None):
    cmd = [str(x) for x in cmd]
    print(f"[pipeline] {time.strftime('%H:%M:%S')} {' '.join(cmd)}", flush=True)
    if log_path is None:
        proc = subprocess.run(cmd, cwd=str(ROOT), env=env_with_mingw())
    else:
        log_path = pathlib.Path(log_path)
        log_path.parent.mkdir(parents=True, exist_ok=True)
        with log_path.open("a", encoding="utf-8") as lf:
            lf.write(f"\n===== {time.strftime('%Y-%m-%d %H:%M:%S')} {' '.join(cmd)}\n")
            lf.flush()
            proc = subprocess.run(cmd, cwd=str(ROOT), env=env_with_mingw(),
                                  stdout=lf, stderr=subprocess.STDOUT)
    if proc.returncode != 0:
        tail = ""
        if log_path is not None and pathlib.Path(log_path).is_file():
            tail = "\n" + "\n".join(pathlib.Path(log_path).read_text(
                encoding="utf-8", errors="replace").splitlines()[-30:])
        raise RuntimeError(f"command failed (rc={proc.returncode}): {cmd}{tail}")
    return proc


def clean_outputs():
    print("[pipeline] --fresh: clearing previous P2 experiment outputs", flush=True)
    if RESULTS_ROOT.exists():
        shutil.rmtree(RESULTS_ROOT)
    patterns = [
        "pucs_p2var_*.exe",
        "pucs_stage1_20261224_*.exe",
        "pucs_stage2_20261221_*.exe",
        "pucs_stage3_*_20261223_*.exe",
    ]
    for pat in patterns:
        for p in PROB.glob(pat):
            if p.is_file():
                p.unlink()
    prefixes = [
        "pucs_p2var_",
        "pucs_stage1_20261224_",
        "pucs_stage2_20261221_",
        "pucs_stage3_",
    ]
    sub = PROB / "Submission"
    if sub.is_dir():
        for d in sub.iterdir():
            if not d.is_dir():
                continue
            if any(d.name.startswith(pref) for pref in prefixes):
                # Avoid touching archived P1/P0 stage1/stage2 dirs: only delete
                # generated P2 prefixes above; check seed suffix for stage3.
                if d.name.startswith("pucs_stage3_") and "20261223" not in d.name:
                    continue
                if d.name.startswith("pucs_stage1_") and "20261224" not in d.name:
                    continue
                if d.name.startswith("pucs_stage2_") and "20261221" not in d.name:
                    continue
                shutil.rmtree(d, ignore_errors=True)
    RESULTS_ROOT.mkdir(parents=True, exist_ok=True)
    SPECS_DIR.mkdir(parents=True, exist_ok=True)


def stage_complete(stage_root):
    p = pathlib.Path(stage_root) / "summary.json"
    if not p.is_file():
        return False
    try:
        s = json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return False
    return bool(s.get("complete")) and int(s.get("errors", 0)) == 0


def run_stage_with_spec(spec_path, stage_root, jobs, specs_out=None):
    spec_path = pathlib.Path(spec_path)
    if specs_out is not None:
        specs_out = pathlib.Path(specs_out)
        specs_out.parent.mkdir(parents=True, exist_ok=True)
        specs_out.write_text(spec_path.read_text(encoding="utf-8"), encoding="utf-8")
    stage_root = pathlib.Path(stage_root)
    if stage_complete(stage_root):
        print(f"[pipeline] skip completed {stage_root}", flush=True)
    else:
        if stage_root.exists():
            raise RuntimeError(
                f"incomplete stage directory exists: {stage_root}; use --fresh to restart")
        stage_root.parent.mkdir(parents=True, exist_ok=True)
        runner_log = stage_root.parent / f"{stage_root.name}_runner.log"
        run_cmd([sys.executable, "-u", SCRIPTS / "run_stage.py",
                 "--spec", spec_path, "--jobs", jobs], log_path=runner_log)
        if not stage_complete(stage_root):
            raise RuntimeError(f"stage did not finish cleanly: {stage_root} (see {runner_log})")
    analyze(stage_root)


def analyze(stage_root, reference="V0", bootstrap=50000):
    run_cmd([sys.executable, "-u", SCRIPTS / "analyze_stage.py",
             "--stage-root", stage_root, "--reference", reference,
             "--bootstrap", bootstrap])
    summary = json.loads((pathlib.Path(stage_root) / "analysis" / "summary.json").read_text(
        encoding="utf-8"))
    return summary


def load_stage1_candidate(stage1_root, stage1_spec, override):
    if not (pathlib.Path(stage1_root) / "analysis" / "summary.json").is_file():
        analyze(stage1_root)
    summary = json.loads((pathlib.Path(stage1_root) / "analysis" / "summary.json").read_text(
        encoding="utf-8"))
    paired = json.loads((pathlib.Path(stage1_root) / "analysis" / "paired_summary.json").read_text(
        encoding="utf-8"))
    variants = {v["label"]: v for v in stage1_spec["variants"]}
    if override:
        if override not in variants:
            raise RuntimeError(f"stage2 candidate {override} not in stage1 variants {list(variants)}")
        chosen = override
    else:
        eligible = [v for v in variants if v not in ("V0", "V_FULL")]
        if not eligible:
            raise RuntimeError("no single-component variants available for stage2 candidate")
        def key(label):
            p = paired.get(label, {})
            dgap = p.get("mean_delta_gap_pp")
            dhit = p.get("mean_delta_hit")
            # Prefer the largest mean gap improvement (lowest candidate - V0 delta),
            # then the largest hit improvement, then label for determinism.
            return (dgap if dgap is not None else float("inf"),
                    -(dhit if dhit is not None else 0.0), label)
        chosen = min(eligible, key=key)
    info = paired.get(chosen, {})
    print(f"[pipeline] stage2 candidate = {chosen} "
          f"(stage1 mean_delta_gap_pp={info.get('mean_delta_gap_pp')}, "
          f"CI95={info.get('ci95_delta_gap_pp')}, "
          f"mean_delta_hit={info.get('mean_delta_hit')})", flush=True)
    return chosen, variants[chosen]["params"]


def write_spec(name, obj):
    SPECS_DIR.mkdir(parents=True, exist_ok=True)
    path = SPECS_DIR / f"{name}.json"
    path.write_text(json.dumps(obj, indent=2), encoding="utf-8")
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--fresh", action="store_true",
                    help="delete previous P2 experiment outputs and restart from stage 0")
    ap.add_argument("--stage2-candidate", default=None,
                    help="override automatic stage-1 arm selection (V_HZ/V_NM/V_RSA)")
    ap.add_argument("--bootstrap", type=int, default=50000)
    args = ap.parse_args()

    t_all = time.time()
    if args.fresh:
        clean_outputs()
    RESULTS_ROOT.mkdir(parents=True, exist_ok=True)
    SPECS_DIR.mkdir(parents=True, exist_ok=True)
    stage1_spec_path = SCRIPTS / "stage1_spec.json"
    stage1_spec = json.loads(stage1_spec_path.read_text(encoding="utf-8"))
    param_variants = {v["label"]: v["params"] for v in stage1_spec["variants"]}

    print(f"[pipeline] start {time.strftime('%Y-%m-%d %H:%M:%S')} jobs={args.jobs} "
          f"fresh={args.fresh}", flush=True)

    # ---------------- stage 0: offline probes ----------------
    print("[pipeline] ===== stage 0: offline probes =====", flush=True)
    run_cmd([sys.executable, "-u", SCRIPTS / "run_stage0.py"])

    # ---------------- stage 1: screening ----------------
    print("[pipeline] ===== stage 1: screening panel =====", flush=True)
    run_stage_with_spec(stage1_spec_path, STAGE1_ROOT, args.jobs,
                        specs_out=SPECS_DIR / "stage1_spec.json")

    # ---------------- stage 2: full L1 confirmation ----------------
    print("[pipeline] ===== stage 2: full level-1 confirmation =====", flush=True)
    chosen_label, chosen_params = load_stage1_candidate(
        STAGE1_ROOT, stage1_spec, args.stage2_candidate)
    l1_instances = []
    for line in BASELINE.read_text(encoding="utf-8").splitlines():
        p = line.split("\t")
        if len(p) >= 6 and int(p[0]) == 1:
            l1_instances.append(p[1].strip())
    if len(l1_instances) != 18:
        raise RuntimeError(f"expected 18 level-1 instances, got {len(l1_instances)}")
    stage2_variants = [
        {"label": "V0", "params": param_variants["V0"]},
        {"label": "V_FULL", "params": param_variants["V_FULL"]},
    ]
    if chosen_label not in ("V0", "V_FULL"):
        stage2_variants.append({"label": chosen_label, "params": chosen_params})
    stage2_spec = {
        "stage": "stage2",
        "seed": 20261221,
        "repeat": 10,
        "instances": l1_instances,
        "timeout": None,
        "timeout_overrides": {},
        "variants": stage2_variants,
    }
    stage2_spec_path = write_spec("stage2_spec", stage2_spec)
    run_stage_with_spec(stage2_spec_path, STAGE2_ROOT, args.jobs)

    # ---------------- stage 3: L0 / boundary / large-n ----------------
    print("[pipeline] ===== stage 3: L0, boundary and large-n checks =====", flush=True)
    stage3_variants = [
        {"label": "V0", "params": param_variants["V0"]},
        {"label": "V_FULL", "params": param_variants["V_FULL"]},
    ]
    if chosen_label not in ("V0", "V_FULL"):
        stage3_variants.append({"label": chosen_label, "params": chosen_params})
    stage3_results = {}
    for sub_name, template in STAGE3_SUBPANELS.items():
        sub_spec = dict(template)
        sub_spec["variants"] = stage3_variants
        sub_path = write_spec(f"{sub_name}_spec", sub_spec)
        sub_root = RESULTS_ROOT / sub_name / STAGE3_SEED
        print(f"[pipeline] --- {sub_name}: {len(sub_spec['instances'])} instances x "
              f"{sub_spec['repeat']} seeds x {len(stage3_variants)} variants ---", flush=True)
        run_stage_with_spec(sub_path, sub_root, args.jobs)
        stage3_results[sub_name] = str(sub_root / "analysis" / "summary.json")

    final = {
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "wall_time_s": round(time.time() - t_all, 1),
        "jobs": args.jobs,
        "stage1": {"root": str(STAGE1_ROOT),
                   "analysis": str(STAGE1_ROOT / "analysis" / "summary.json")},
        "stage2": {"root": str(STAGE2_ROOT),
                   "candidate": chosen_label,
                   "analysis": str(STAGE2_ROOT / "analysis" / "summary.json")},
        "stage3": stage3_results,
    }
    (RESULTS_ROOT / "final_summary.json").write_text(json.dumps(final, indent=2), encoding="utf-8")
    print(f"[pipeline] ALL STAGES COMPLETE wall={final['wall_time_s']/3600:.2f}h "
          f"stage2_candidate={chosen_label}", flush=True)
    print(f"[pipeline] final_summary={RESULTS_ROOT / 'final_summary.json'}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
