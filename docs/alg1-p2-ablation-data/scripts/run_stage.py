#!/usr/bin/env python3
"""Build P2 parameter variants and run one ablation stage with a fixed --jobs count.

Conventions follow docs/alg1-p2-ablation-plan.md:
  * derived seed for repeat k: (base_seed * 1000003 + k) % 2**31 or 1
  * every variant, instance and repeat within a stage shares that derived seed
  * variants are rotated and tasks are interleaved (longest timeouts first)
  * every variant gets its own executable name and Submission/<exe>/run.log
  * raw outputs are stored under Results/p2-ablation/<stage>/<base_seed>/<label>/
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
SRC = PROB / "Src"
BASE_SRC = SRC / "PackUnequalCircleInSquare.cpp"
RESULTS_ROOT = ROOT / "Results" / "p2-ablation"
BUILD_DIR = RESULTS_ROOT / "build"
MINGW_BIN = r"D:\mingw64\bin"
CXX = shutil.which("g++") or "g++"

P2_DEFAULTS = {
    "useHagerZhangLineSearch": True,
    "hzDelta": 0.1,
    "hzSigma": 0.9,
    "hzExpandFactor": 5.0,
    "hzMaxEvals": 40,
    "useNeighborMaintenance": True,
    "sumtAdjMarginFraction": 0.5,
    "sumtAdjRebuildLimit": 2,
    "twoStageAdjRebuildLimit": 2,
    "twoStageAdjMarginFraction": 0.5,
    "useRsaInit": True,
    "rsaDensity": 0.65,
    "rsaShrinkFactor": 0.85,
    "rsaMaxTrials": 6,
    "rsaAttemptsPerCircle": 64,
    "randomPackDensity": 0.75,
    "randomPackLocalIter": 30,
    "rsaInitCandidates": 1,
    "rsaRestartProb": 0.5,
}

# Only patch the subset that appears in Params; every pattern must match once.
PATCH_RULES = {
    "useHagerZhangLineSearch": (r"(bool useHagerZhangLineSearch = )(?:true|false)(;)", "bool"),
    "hzDelta": (r"(Coord hzDelta = )[^;]+(;)", "coord"),
    "hzSigma": (r"(Coord hzSigma = )[^;]+(;)", "coord"),
    "hzExpandFactor": (r"(Coord hzExpandFactor = )[^;]+(;)", "coord"),
    "hzMaxEvals": (r"(int hzMaxEvals = )[^;]+(;)", "int"),
    "useNeighborMaintenance": (r"(bool useNeighborMaintenance = )(?:true|false)(;)", "bool"),
    "sumtAdjMarginFraction": (r"(Coord sumtAdjMarginFraction = )[^;]+(;)", "coord"),
    "sumtAdjRebuildLimit": (r"(int sumtAdjRebuildLimit = )[^;]+(;)", "int"),
    "twoStageAdjRebuildLimit": (r"(int twoStageAdjRebuildLimit = )[^;]+(;)", "int"),
    "twoStageAdjMarginFraction": (r"(Coord twoStageAdjMarginFraction = )[^;]+(;)", "coord"),
    "useRsaInit": (r"(bool useRsaInit = )(?:true|false)(;)", "bool"),
    "rsaDensity": (r"(Coord rsaDensity = )[^;]+(;)", "coord"),
    "rsaShrinkFactor": (r"(Coord rsaShrinkFactor = )[^;]+(;)", "coord"),
    "rsaMaxTrials": (r"(int rsaMaxTrials = )[^;]+(;)", "int"),
    "rsaAttemptsPerCircle": (r"(int rsaAttemptsPerCircle = )[^;]+(;)", "int"),
    "randomPackDensity": (r"(Coord randomPackDensity = )[^;]+(;)", "coord"),
    "randomPackLocalIter": (r"(int randomPackLocalIter = )[^;]+(;)", "int"),
    "rsaInitCandidates": (r"(int rsaInitCandidates = )[^;]+(;)", "int"),
    "rsaRestartProb": (r"(Coord rsaRestartProb = )[^;]+(;)", "coord"),
}


def env_with_mingw():
    env = os.environ.copy()
    env["PATH"] = MINGW_BIN + os.pathsep + env.get("PATH", "")
    env.pop("PJ_DUMP_FILE", None)
    return env


def fmt(v, kind):
    if kind == "bool":
        return "true" if bool(v) else "false"
    if kind == "int":
        return str(int(v))
    return f"{float(v):.17g}"


def patch_source(text, params):
    p = dict(P2_DEFAULTS)
    p.update(params)
    out = text
    for key, value in params.items():
        if key not in PATCH_RULES:
            raise RuntimeError(f"unknown patch key: {key}")
        pat, kind = PATCH_RULES[key]
        out, cnt = re.subn(pat, lambda m: m.group(1) + fmt(value, kind) + m.group(2), out)
        if cnt != 1:
            raise RuntimeError(f"source patch failed for {key}: matched {cnt}")
    return out


def read_baseline():
    insts = {}
    order = []
    for line in (PROB / "Data" / "0.Baseline.txt").read_text().splitlines():
        parts = line.split("\t")
        if len(parts) < 6:
            continue
        name = parts[1].strip()
        insts[name] = {
            "level": int(parts[0]),
            "repeat": int(parts[2]),
            "min_opt_run": int(parts[3]),
            "timeout": int(parts[4]),
            "best": parts[5].strip(),
        }
        order.append(name)
    return insts, order


def exe_for_params(params):
    key = json.dumps({k: float(v) if not isinstance(v, (bool, int)) else v
                      for k, v in sorted({**P2_DEFAULTS, **params}.items())}, sort_keys=True)
    h = hashlib.sha1(key.encode()).hexdigest()[:10]
    return PROB / f"pucs_p2var_{h}.exe"


def build_variant(params):
    base_exe = exe_for_params(params)
    if base_exe.is_file():
        return base_exe
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    text = BASE_SRC.read_text(encoding="utf-8")
    variant_src = BUILD_DIR / "src_variants" / (base_exe.stem + ".cpp")
    variant_src.parent.mkdir(parents=True, exist_ok=True)
    variant_src.write_text(patch_source(text, params), encoding="utf-8")
    cmd = [CXX, "-std=c++17", "-O2", "-pipe", f"-I{SRC}",
           str(SRC / "Main.cpp"), str(SRC / "PackUnequalCircleInSquareTester.cpp"), str(variant_src),
           "-o", str(base_exe)]
    t0 = time.time()
    proc = subprocess.run(cmd, cwd=str(PROB), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, env=env_with_mingw())
    if proc.returncode != 0:
        raise RuntimeError(f"compile failed for {params}:\n{proc.stdout}")
    print(f"[build] {base_exe.name} params={params} ({time.time()-t0:.1f}s)", flush=True)
    return base_exe


def copy_exe_stage(base_exe, stage_exe):
    if not stage_exe.is_file() or stage_exe.stat().st_mtime < base_exe.stat().st_mtime:
        shutil.copyfile(base_exe, stage_exe)
    (PROB / "Submission" / stage_exe.stem).mkdir(parents=True, exist_ok=True)


def run_one(task):
    exe_path, stage_exe, inst, seed, timeout, cwd = task
    t0 = time.time()
    cmd = [str(exe_path), str(timeout), str(seed), inst["name"], inst["best"]]
    error = None
    code = None
    try:
        with open(PROB / "Data" / inst["name"], "rb") as fin:
            proc = subprocess.run(cmd, cwd=str(cwd), stdin=fin, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=timeout + 15,
                                  env=env_with_mingw())
        code = proc.returncode
        if code != 0:
            out = (proc.stdout or b"").decode("utf-8", "replace")
            error = f"exit={code} {out[:160]}"
    except subprocess.TimeoutExpired:
        error = f"process timeout >{timeout + 15}s"
    elapsed = time.time() - t0
    return {
        "variant": stage_exe.stem, "instance": inst["name"], "seed": seed,
        "timeout": timeout, "elapsed": round(elapsed, 3), "exit": code, "error": error,
    }


def validate_log(path, expected_keys):
    """Return (rows, missing, duplicates, extra) for a variant run.log."""
    rows = []
    if path.is_file():
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            if not line.strip():
                continue
            parts = line.split("\t")
            if len(parts) < 6:
                continue
            name = parts[0].strip()
            try:
                seed = int(parts[1])
            except ValueError:
                continue
            rows.append((name, seed))
    counts = {}
    for key in rows:
        counts[key] = counts.get(key, 0) + 1
    expected = set(expected_keys)
    got = set(counts)
    missing = sorted(expected - got)
    extra = sorted(got - expected)
    duplicates = sorted(k for k, n in counts.items() if n > 1)
    return len(rows), missing, duplicates, extra


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    spec = json.loads(pathlib.Path(args.spec).read_text(encoding="utf-8"))
    stage = spec["stage"]
    base_seed = int(spec["seed"])
    repeat = int(spec["repeat"])
    instances_all, _ = read_baseline()
    names = spec["instances"]
    timeout_override = spec.get("timeout")
    timeout_overrides = {k: int(v) for k, v in spec.get("timeout_overrides", {}).items()}
    variants = spec["variants"]

    RESULTS_ROOT.mkdir(parents=True, exist_ok=True)
    stage_root = RESULTS_ROOT / stage / str(base_seed)
    stage_root.mkdir(parents=True, exist_ok=True)

    stage_exes = {}
    variant_meta = {}
    for v in variants:
        label = v["label"]
        params = v.get("params", {})
        if args.dry_run:
            base_exe = exe_for_params(params)
            stage_exe = PROB / f"pucs_{stage}_{base_seed}_{label}.exe"
        else:
            base_exe = build_variant(params)
            stage_exe = PROB / f"pucs_{stage}_{base_seed}_{label}.exe"
            copy_exe_stage(base_exe, stage_exe)
            log_path = PROB / "Submission" / stage_exe.stem / "run.log"
            if log_path.exists():
                log_path.unlink()
        stage_exes[label] = stage_exe
        variant_meta[label] = {
            "params": params,
            "base_exe": str(base_exe),
            "stage_exe": str(stage_exe),
            "base_exe_sha256": hashlib.sha256(base_exe.read_bytes()).hexdigest() if base_exe.is_file() else "",
        }

    derived_seeds = [((base_seed * 1000003 + k) % (1 << 31)) or 1 for k in range(repeat)]
    if len(set(derived_seeds)) != len(derived_seeds):
        raise RuntimeError(f"duplicate derived seeds: {derived_seeds}")
    insts = []
    for name in names:
        if name not in instances_all:
            raise RuntimeError(f"instance {name} missing from baseline")
        meta = dict(instances_all[name])
        meta["name"] = name
        if name in timeout_overrides:
            meta["timeout"] = timeout_overrides[name]
        elif timeout_override is not None:
            meta["timeout"] = int(timeout_override)
        insts.append(meta)
    expected_rows = len(insts) * repeat
    expected_keys = [(inst["name"], seed) for seed in derived_seeds for inst in insts]

    labels = [v["label"] for v in variants]
    tasks = []
    for k in range(repeat):
        seed = derived_seeds[k]
        round_insts = sorted(insts, key=lambda x: (-x["timeout"], x["name"]))
        shift = k % len(labels) if labels else 0
        rlabels = labels[shift:] + labels[:shift] if labels else labels
        for inst in round_insts:
            for label in rlabels:
                stage_exe = stage_exes[label]
                tasks.append((stage_exe, stage_exe, inst, seed, inst["timeout"], PROB))

    meta = {
        "stage": stage,
        "base_seed": base_seed,
        "derived_seeds": derived_seeds,
        "repeat": repeat,
        "jobs": args.jobs,
        "instances": names,
        "timeouts": {x["name"]: x["timeout"] for x in insts},
        "timeout_override": timeout_override,
        "timeout_overrides": timeout_overrides,
        "variants": variant_meta,
        "tasks": len(tasks),
        "expected_rows_per_variant": expected_rows,
        "expected_keys": [[n, s] for n, s in expected_keys],
        "compiler": subprocess.run([CXX, "--version"], capture_output=True, text=True,
                                   env=env_with_mingw()).stdout.splitlines()[0],
        "source_sha256": hashlib.sha256(BASE_SRC.read_bytes()).hexdigest(),
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "spec": spec,
    }
    (stage_root / "experiment.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    (stage_root / "spec.json").write_text(json.dumps(spec, indent=2), encoding="utf-8")
    print(f"[run] stage={stage} seed={base_seed} variants={labels} instances={len(insts)} "
          f"tasks={len(tasks)} repeat={repeat} jobs={args.jobs} derived_seeds={derived_seeds}",
          flush=True)
    if args.dry_run:
        (stage_root / "dry_run.json").write_text(json.dumps(
            [{"variant": t[1].stem, "instance": t[2]["name"],
              "seed": t[3], "timeout": t[4]} for t in tasks], indent=2), encoding="utf-8")
        print(f"[dry-run] {len(tasks)} tasks written", flush=True)
        return 0

    progress_path = stage_root / "progress.jsonl"
    lock = threading.Lock()
    done = {"n": 0, "errors": 0}
    t_start = time.time()
    with open(progress_path, "w", encoding="utf-8") as pf, \
            concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futs = [pool.submit(run_one, t) for t in tasks]
        for fut in concurrent.futures.as_completed(futs):
            rec = fut.result()
            with lock:
                pf.write(json.dumps(rec) + "\n")
                pf.flush()
                done["n"] += 1
                if rec["error"]:
                    done["errors"] += 1
                    print(f"[run] ERROR {rec}", flush=True)
                n = done["n"]
                if n % 20 == 0 or n == len(tasks):
                    el = time.time() - t_start
                    print(f"[run] {n}/{len(tasks)} done, errors={done['errors']}, "
                          f"elapsed={el/60:.1f}min", flush=True)
    wall = time.time() - t_start
    meta["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
    meta["wall_time_s"] = round(wall, 2)
    (stage_root / "experiment.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")

    completeness = {}
    for label in labels:
        src_log = PROB / "Submission" / f"pucs_{stage}_{base_seed}_{label}" / "run.log"
        out_dir = stage_root / label
        out_dir.mkdir(parents=True, exist_ok=True)
        if src_log.is_file():
            shutil.copyfile(src_log, out_dir / "run.log")
        nrows, missing, duplicates, extra = validate_log(out_dir / "run.log", expected_keys)
        completeness[label] = {
            "rows": nrows, "expected": expected_rows,
            "missing": [[n, s] for n, s in missing[:20]], "missing_count": len(missing),
            "duplicates": [[n, s] for n, s in duplicates[:20]], "duplicate_count": len(duplicates),
            "extra_count": len(extra),
        }
        (out_dir / "version.txt").write_text(
            f"stage={stage}\nbase_seed={base_seed}\nderived_seeds={derived_seeds}\n"
            f"label={label}\nparams={json.dumps(variant_meta[label]['params'], sort_keys=True)}\n"
            f"source_sha256={meta['source_sha256']}\n"
            f"variant_exe_sha256={variant_meta[label]['base_exe_sha256']}\n",
            encoding="utf-8")
    incomplete = {k: v for k, v in completeness.items()
                  if v["missing_count"] or v["duplicate_count"] or v["extra_count"]
                  or v["rows"] != v["expected"]}
    summary = {
        "stage": stage, "seed": base_seed, "wall_time_s": round(wall, 2),
        "tasks": len(tasks), "errors": done["errors"],
        "complete": not incomplete, "completeness": completeness,
    }
    (stage_root / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    if incomplete:
        print(f"[run] INCOMPLETE logs: {json.dumps(incomplete, indent=1)}", flush=True)
    else:
        print(f"[run] all variants complete ({expected_rows} rows each), wall={wall/3600:.2f}h", flush=True)
    return 1 if (incomplete or done["errors"]) else 0


if __name__ == "__main__":
    sys.exit(main())
