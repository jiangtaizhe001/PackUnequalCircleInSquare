#!/usr/bin/env python3
"""Build parameter variants and run one experiment stage with a fixed --jobs count.

The runner follows the seed rule and interleaving policy of
docs/alg1-p1-contact-tol-size-plan.md:
  * derived seed for repeat k: (base_seed * 1000003 + k) % 2**31 or 1
  * every variant and instance in a repeat shares that derived seed
  * per repeat round the variant order is rotated; tasks are interleaved by
    instance and variant (longest timeouts first for good packing).
"""
import argparse
import concurrent.futures
import copy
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
WORK = pathlib.Path(__file__).resolve().parents[1]
MINGW_BIN = r"D:\mingw64\bin"
CXX = shutil.which("g++") or "g++"

DEFAULT_PARAMS = {
    "useAdaptiveContactTol": True,
    "contactTolMax": 1e-3,
    "contactAdaptiveMinCircles": 0,
    "contactRelativeSplit": 0,
    "contactTolRelMax": 0.0,
    "contactTolRelMaxLarge": 0.0,
}


def env_with_mingw():
    env = os.environ.copy()
    env["PATH"] = MINGW_BIN + os.pathsep + env.get("PATH", "")
    env.pop("PJ_DUMP_FILE", None)
    return env


def fmt(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    return f"{float(v):.17g}"


def patch_source(text, params):
    p = dict(DEFAULT_PARAMS)
    p.update(params)
    subs = [
        (r"(bool useAdaptiveContactTol = )(?:true|false)(;)", "useAdaptiveContactTol", lambda v: "true" if v else "false"),
        (r"(Coord contactTolMax = )[^;]+(;)", "contactTolMax", lambda v: fmt(v)),
        (r"(int contactAdaptiveMinCircles = )[^;]+(;)", "contactAdaptiveMinCircles", lambda v: str(int(v))),
        (r"(int contactRelativeSplit = )[^;]+(;)", "contactRelativeSplit", lambda v: str(int(v))),
        (r"(Coord contactTolRelMax = )[^;]+(;)", "contactTolRelMax", lambda v: fmt(v)),
        (r"(Coord contactTolRelMaxLarge = )[^;]+(;)", "contactTolRelMaxLarge", lambda v: fmt(v)),
    ]
    out = text
    for pat, key, conv in subs:
        out, cnt = re.subn(pat, lambda m: m.group(1) + conv(p[key]) + m.group(2), out)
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
                      for k, v in sorted({**DEFAULT_PARAMS, **params}.items())}, sort_keys=True)
    h = hashlib.sha1(key.encode()).hexdigest()[:10]
    return PROB / f"pucs_var_{h}.exe"


def build_variant(params):
    base_exe = exe_for_params(params)
    if base_exe.is_file():
        return base_exe
    text = BASE_SRC.read_text(encoding="utf-8")
    variant_src = WORK / "src_variants" / (base_exe.stem + ".cpp")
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
    log_path = PROB / "Submission" / stage_exe.stem / "run.log"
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--jobs", type=int, default=3)
    args = ap.parse_args()
    spec = json.loads(pathlib.Path(args.spec).read_text(encoding="utf-8"))
    stage = spec["stage"]
    base_seed = int(spec["seed"])
    repeat = int(spec["repeat"])
    instances_all, _ = read_baseline()
    names = spec["instances"]
    timeout_override = spec.get("timeout")
    variants = spec["variants"]

    stage_root = WORK / stage / str(base_seed)
    stage_root.mkdir(parents=True, exist_ok=True)

    # build and prepare per-stage executables/logs
    stage_exes = {}
    variant_meta = {}
    for v in variants:
        label = v["label"]
        params = v.get("params", {})
        base_exe = build_variant(params)
        stage_exe = PROB / f"pucs_{stage}_{base_seed}_{label}.exe"
        copy_exe_stage(base_exe, stage_exe)
        log_path = PROB / "Submission" / stage_exe.stem / "run.log"
        if log_path.exists():
            log_path.unlink()
        stage_exes[label] = stage_exe
        variant_meta[label] = params

    derived_seeds = [((base_seed * 1000003 + k) % (1 << 31)) or 1 for k in range(repeat)]
    insts = []
    for name in names:
        meta = dict(instances_all[name])
        meta["name"] = name
        meta["timeout"] = int(timeout_override) if timeout_override is not None else meta["timeout"]
        insts.append(meta)
    expected_rows = len(insts) * repeat

    # task queue: repeat round -> instance (longest timeout first) -> rotated variants
    tasks = []
    labels = [v["label"] for v in variants]
    for k in range(repeat):
        seed = derived_seeds[k]
        round_insts = sorted(insts, key=lambda x: (-x["timeout"], x["name"]))
        # rotate equal-timeout ordering by round to vary tie order
        if len(labels) > 0:
            shift = k % len(labels)
            rlabels = labels[shift:] + labels[:shift]
        else:
            rlabels = labels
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
        "timeout_override": timeout_override,
        "variants": variant_meta,
        "expected_rows_per_variant": expected_rows,
        "compiler": subprocess.run([CXX, "--version"], capture_output=True, text=True,
                                   env=env_with_mingw()).stdout.splitlines()[0],
        "source_sha256": hashlib.sha256(BASE_SRC.read_bytes()).hexdigest(),
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "source_files": {v: hashlib.sha256((PROB / f"pucs_{stage}_{base_seed}_{l}.exe").read_bytes()).hexdigest()
                         for l, v in []},
    }
    progress_path = stage_root / "progress.jsonl"
    lock = threading.Lock()
    done = {"n": 0, "errors": 0}
    t_start = time.time()
    print(f"[run] stage={stage} seed={base_seed} variants={labels} instances={len(insts)} "
          f"tasks={len(tasks)} repeat={repeat} jobs={args.jobs}", flush=True)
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
                    print(f"[run] {n}/{len(tasks)} done, errors={done['errors']}, elapsed={el/3600:.2f}h", flush=True)
    wall = time.time() - t_start
    meta["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
    meta["wall_time_s"] = round(wall, 2)
    (stage_root / "experiment.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")

    # copy logs and validate completeness
    missing = {}
    for label in labels:
        src_log = PROB / "Submission" / f"pucs_{stage}_{base_seed}_{label}" / "run.log"
        out_dir = stage_root / label
        out_dir.mkdir(parents=True, exist_ok=True)
        if src_log.is_file():
            shutil.copyfile(src_log, out_dir / "run.log")
            lines = [ln for ln in src_log.read_text(encoding="utf-8", errors="replace").splitlines() if ln.strip()]
        else:
            lines = []
        if len(lines) != expected_rows:
            missing[label] = {"got": len(lines), "expected": expected_rows}
    if missing:
        print(f"[run] INCOMPLETE logs: {missing}", flush=True)
    else:
        print(f"[run] all variants complete ({expected_rows} rows each), wall={wall/3600:.2f}h", flush=True)
    (stage_root / "summary.json").write_text(json.dumps({
        "stage": stage, "seed": base_seed, "wall_time_s": round(wall, 2),
        "tasks": len(tasks), "errors": done["errors"], "incomplete": missing,
    }, indent=2), encoding="utf-8")
    return 1 if (missing or done["errors"]) else 0


if __name__ == "__main__":
    sys.exit(main())
