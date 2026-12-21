#!/usr/bin/env python3
"""Run a sequence of P2 ablation stages and analyze each one.

Examples:
  python docs/alg1-p2-ablation-data/scripts/run_pipeline.py --stage0
  python docs/alg1-p2-ablation-data/scripts/run_pipeline.py \
      --spec docs/alg1-p2-ablation-data/scripts/stage1_spec.json --jobs 3
  python docs/alg1-p2-ablation-data/scripts/run_pipeline.py \
      --spec stage1_spec.json --spec stage2_spec.json --jobs 3 --analyze
"""
import argparse
import json
import pathlib
import subprocess
import sys
import time

SCRIPTS = pathlib.Path(__file__).resolve().parent
ROOT = SCRIPTS.parents[2]
RESULTS_ROOT = ROOT / "Results" / "p2-ablation"


def run(cmd):
    print("[pipeline]", " ".join(str(x) for x in cmd), flush=True)
    proc = subprocess.run([str(x) for x in cmd], cwd=str(ROOT))
    if proc.returncode != 0:
        raise SystemExit(f"command failed rc={proc.returncode}: {cmd[0]}")


def stage_root_from_spec(spec_path):
    spec = json.loads(pathlib.Path(spec_path).read_text(encoding="utf-8"))
    return RESULTS_ROOT / spec["stage"] / str(spec["seed"])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stage0", action="store_true")
    ap.add_argument("--spec", action="append", default=[])
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--analyze", action="store_true")
    ap.add_argument("--reference", default="V0")
    ap.add_argument("--bootstrap", type=int, default=50000)
    args = ap.parse_args()

    t0 = time.time()
    if args.stage0:
        run([sys.executable, SCRIPTS / "run_stage0.py"])
    for spec in args.spec:
        spec_path = pathlib.Path(spec)
        if not spec_path.is_absolute():
            candidate = SCRIPTS / spec_path
            if candidate.is_file():
                spec_path = candidate
        run([sys.executable, SCRIPTS / "run_stage.py", "--spec", spec_path, "--jobs", args.jobs])
        if args.analyze:
            run([sys.executable, SCRIPTS / "analyze_stage.py",
                 "--stage-root", stage_root_from_spec(spec_path),
                 "--reference", args.reference, "--bootstrap", args.bootstrap])
    print(f"[pipeline] finished in {time.time()-t0:.1f}s", flush=True)


if __name__ == "__main__":
    main()
