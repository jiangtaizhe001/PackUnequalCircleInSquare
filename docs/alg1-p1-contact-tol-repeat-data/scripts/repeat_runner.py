#!/usr/bin/env python3
"""Runner for the P1 contact-tolerance repeat experiment.

Supports repeated rounds per seed: each round runs every (instance, variant,
derived seed) once with a fresh solver process. Per-round orders are shuffled
and config order rotated. Logs, task lists, round metadata and a structured
runs.csv are written under Results/p1-contact-tol-repeat/<stage>/<main_seed>/.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import random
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
WORK = ROOT / "Results" / "p1-contact-tol-repeat"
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
        out, cnt = re.subn(pat, lambda m, key=key: m.group(1) + conv(p[key]) + m.group(2), out)
        if cnt != 1:
            raise RuntimeError(f"source patch failed for {key}: matched {cnt}")
    return out


def read_baseline():
    insts, order = {}, []
    for line in (PROB / "Data" / "0.Baseline.txt").read_text().splitlines():
        parts = line.split("\t")
        if len(parts) < 6:
            continue
        name = parts[1].strip()
        insts[name] = {"level": int(parts[0]), "repeat": int(parts[2]),
                       "min_opt_run": int(parts[3]), "timeout": int(parts[4]),
                       "best": parts[5].strip()}
        order.append(name)
    return insts, order


def source_sha():
    return hashlib.sha256(BASE_SRC.read_bytes()).hexdigest()


def build_variant(params):
    src_hash = source_sha()[:10]
    key = json.dumps({k: float(v) if not isinstance(v, (bool, int)) else v
                      for k, v in sorted({**DEFAULT_PARAMS, **params}.items())}, sort_keys=True)
    h = hashlib.sha1((src_hash + "|" + key).encode()).hexdigest()[:10]
    exe = PROB / f"pucs_rep_{src_hash}_{h}.exe"
    if exe.is_file():
        return exe
    text = BASE_SRC.read_text(encoding="utf-8")
    vdir = WORK / "src_variants"
    vdir.mkdir(parents=True, exist_ok=True)
    vsrc = vdir / (exe.stem + ".cpp")
    vsrc.write_text(patch_source(text, params), encoding="utf-8")
    cmd = [CXX, "-std=c++17", "-O2", "-pipe", f"-I{SRC}",
           str(SRC / "Main.cpp"), str(SRC / "PackUnequalCircleInSquareTester.cpp"), str(vsrc),
           "-o", str(exe)]
    t0 = time.time()
    proc = subprocess.run(cmd, cwd=str(PROB), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, env=env_with_mingw())
    if proc.returncode != 0:
        raise RuntimeError(f"compile failed for {params}:\n{proc.stdout}")
    print(f"[build] {exe.name} params={params} ({time.time()-t0:.1f}s)", flush=True)
    return exe


def cpu_load_sample():
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command",
                              "(Get-CimInstance Win32_Processor | Measure-Object -Property LoadPercentage -Average).Average"],
                             capture_output=True, text=True, timeout=10)
        return float(out.stdout.strip())
    except Exception:
        return None


def parse_log_rows(path):
    rows = {}
    if not pathlib.Path(path).is_file():
        return rows, []
    raw = []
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
        rec = {"instance": inst, "seed": seed, "found": found, "ms": ms,
               "viol": viol, "circleNumDiff": viol[0] if viol else 0.0,
               "overlapLen": viol[1] if len(viol) > 1 else 0.0,
               "feasible": all(abs(v) <= 1e-6 for v in viol)}
        raw.append(rec)
        key = (inst, seed)
        if key in rows:
            rows[key]["duplicate"] = True
        else:
            rows[key] = rec
    return rows, raw


def run_one(task, cwd):
    exe_path = task["exe_path"]
    t0 = time.time()
    error = None
    code = None
    try:
        with open(PROB / "Data" / task["instance"], "rb") as fin:
            proc = subprocess.run([str(exe_path), str(task["timeout"]), str(task["seed"]),
                                   task["instance"], task["best"]],
                                  cwd=str(cwd), stdin=fin, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=task["timeout"] + 15,
                                  env=env_with_mingw())
        code = proc.returncode
        if code != 0:
            out = (proc.stdout or b"").decode("utf-8", "replace")
            error = f"exit={code} {out[:160]}"
    except subprocess.TimeoutExpired:
        error = f"process timeout >{task['timeout'] + 15}s"
    return {"order": task["order"], "round": task["round"], "variant": task["variant"],
            "instance": task["instance"], "seed": task["seed"], "seed_group": task["seed_group"],
            "timeout": task["timeout"], "elapsed": round(time.time() - t0, 3),
            "exit": code, "error": error}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--spec", required=True)
    ap.add_argument("--jobs", type=int, default=3)
    args = ap.parse_args()
    spec = json.loads(pathlib.Path(args.spec).read_text(encoding="utf-8"))
    stage = spec["stage"]
    main_seed = int(spec["seed_group"])
    derived = [int(x) for x in spec["derived_seeds"]]
    rounds = int(spec["rounds"])
    instances_all, _ = read_baseline()
    timeout_override = spec.get("timeout")
    variants = spec["variants"]
    labels = [v["label"] for v in variants]

    stage_dir = WORK / stage / str(main_seed)
    stage_dir.mkdir(parents=True, exist_ok=True)
    (stage_dir / "task_list.json").write_text(json.dumps({
        "stage": stage, "seed_group": main_seed, "derived_seeds": derived,
        "rounds": rounds, "instances": spec["instances"],
        "variants": variants, "jobs": args.jobs, "timeout_override": timeout_override,
    }, indent=2), encoding="utf-8")

    # build canonical binaries and per-round exe copies
    canonical = {}
    bin_hashes = {}
    for v in variants:
        lab = v["label"]
        exe = build_variant(v.get("params", {}))
        canonical[lab] = exe
        bin_hashes[lab] = hashlib.sha256(exe.read_bytes()).hexdigest()

    insts = []
    for name in spec["instances"]:
        if name not in instances_all:
            raise RuntimeError(f"unknown instance {name}")
        meta = dict(instances_all[name])
        meta["name"] = name
        if timeout_override is not None:
            meta["timeout"] = int(timeout_override)
        insts.append(meta)

    meta = {
        "stage": stage, "seed_group": main_seed, "derived_seeds": derived,
        "rounds": rounds, "jobs": args.jobs, "instances": [i["name"] for i in insts],
        "timeout_override": timeout_override, "variants": variants,
        "compiler": subprocess.run([CXX, "--version"], capture_output=True, text=True,
                                   env=env_with_mingw()).stdout.splitlines()[0],
        "source_sha256": source_sha(),
        "binary_sha256": bin_hashes,
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "cpu_count": os.cpu_count(),
        "runs_per_round": len(insts) * len(derived) * len(variants),
    }
    (stage_dir / "experiment.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"[run] stage={stage} group={main_seed} rounds={rounds} instances={len(insts)} "
          f"seeds={len(derived)} variants={labels} runs/round={meta['runs_per_round']} "
          f"total={meta['runs_per_round']*rounds} jobs={args.jobs}", flush=True)

    all_records = []
    round_meta = []
    t_stage = time.time()
    for r in range(1, rounds + 1):
        rdir = stage_dir / f"round_{r}"
        rdir.mkdir(parents=True, exist_ok=True)
        # per-round exe names for isolated logs
        round_exes = {}
        for lab in labels:
            stage_exe = PROB / f"pucs_rep_{stage}_{main_seed}_r{r}_{lab}.exe"
            shutil.copyfile(canonical[lab], stage_exe)
            (PROB / "Submission" / stage_exe.stem).mkdir(parents=True, exist_ok=True)
            lp = PROB / "Submission" / stage_exe.stem / "run.log"
            if lp.exists():
                lp.unlink()
            round_exes[lab] = stage_exe
        rng = random.Random(1000003 + main_seed * 97 + r)
        inst_order = list(insts)
        seed_order = list(derived)
        rng.shuffle(inst_order)
        rng.shuffle(seed_order)
        shift = (r - 1) % len(labels)
        v_order = labels[shift:] + labels[:shift]
        tasks = []
        idx = 0
        for inst in inst_order:
            for seed in seed_order:
                for lab in v_order:
                    tasks.append({
                        "order": idx, "round": r, "variant": lab,
                        "instance": inst["name"], "best": inst["best"],
                        "seed": seed, "seed_group": main_seed,
                        "timeout": inst["timeout"],
                        "exe_path": round_exes[lab],
                    })
                    idx += 1
        (rdir / "task_list.json").write_text(json.dumps([
            {**{k: v for k, v in t.items() if k != "exe_path"}, "exe": t["exe_path"].name}
            for t in tasks], indent=2), encoding="utf-8")
        load_before = cpu_load_sample()
        r_start = time.strftime("%Y-%m-%d %H:%M:%S")
        t0 = time.time()
        progress = []
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futs = [pool.submit(run_one, t, PROB) for t in tasks]
            for k, fut in enumerate(concurrent.futures.as_completed(futs), 1):
                rec = fut.result()
                progress.append(rec)
                if rec["error"]:
                    print(f"[run] ERROR r{r} {rec}", flush=True)
                if k % 20 == 0 or k == len(tasks):
                    print(f"[run] {stage}/{main_seed} r{r} {k}/{len(tasks)} elapsed={(time.time()-t0):.0f}s", flush=True)
        load_after = cpu_load_sample()
        # join tasks with log rows
        order_by_key = {(t["instance"], t["seed"], t["variant"]): t for t in tasks}
        round_rows = []
        missing = []
        for lab in labels:
            lp = PROB / "Submission" / round_exes[lab].stem / "run.log"
            rows, raw = parse_log_rows(lp)
            out_dir = rdir / lab
            out_dir.mkdir(parents=True, exist_ok=True)
            if lp.is_file():
                shutil.copyfile(lp, out_dir / "run.log")
            for t in tasks:
                if t["variant"] != lab:
                    continue
                key = (t["instance"], t["seed"])
                rec = rows.get(key)
                base_rec = {"stage": stage, "seed_group": main_seed, "round": r,
                            "order": t["order"], "instance": t["instance"],
                            "n": int(re.match(r"n(\d+)", t["instance"]).group(1)),
                            "type": t["instance"][-5], "variant": lab,
                            "seed": t["seed"], "timeout": t["timeout"]}
                if rec is None or rec.get("duplicate"):
                    missing.append(t)
                    base_rec.update({"found": "", "ms": "", "circleNumDiff": "", "overlapLen": "",
                                     "feasible": 0, "elapsed": "", "exit_code": "", "status": "missing_log"})
                else:
                    prog = next((p for p in progress if p["order"] == t["order"] and p["variant"] == lab
                                 and p["instance"] == t["instance"] and p["seed"] == t["seed"]), None)
                    base_rec.update({
                        "found": f"{rec['found']:.15g}", "ms": rec["ms"],
                        "circleNumDiff": f"{rec['circleNumDiff']:.6g}",
                        "overlapLen": f"{rec['overlapLen']:.6g}",
                        "feasible": int(rec["feasible"]),
                        "elapsed": prog["elapsed"] if prog else "",
                        "exit_code": prog["exit"] if prog else "",
                        "status": "ok" if (prog is None or prog["error"] is None) and prog is not None and prog["exit"] == 0 else (prog["error"] if prog else "no_progress"),
                    })
                round_rows.append(base_rec)
        # retry infrastructure failures with missing log once, preserving the original failure row
        if missing:
            print(f"[run] r{r} retrying {len(missing)} missing-log tasks", flush=True)
            for t in missing:
                err_rec = run_one(t, PROB)
                key = (t["instance"], t["seed"])
                lp = PROB / "Submission" / round_exes[t["variant"]].stem / "run.log"
                rows, _ = parse_log_rows(lp)
                rec = rows.get(key)
                fail_row = {
                    "stage": stage, "seed_group": main_seed, "round": r, "order": t["order"],
                    "instance": t["instance"], "n": int(re.match(r"n(\d+)", t["instance"]).group(1)),
                    "type": t["instance"][-5], "variant": t["variant"], "seed": t["seed"],
                    "timeout": t["timeout"], "found": "", "ms": "", "circleNumDiff": "",
                    "overlapLen": "", "feasible": 0, "elapsed": err_rec["elapsed"],
                    "exit_code": err_rec["exit"] if err_rec["exit"] is not None else "",
                    "status": f"attempt1_missing_log;retry:{err_rec['error'] or 'ok'}",
                }
                # replace the missing row entry in round_rows and keep error record appended
                for i, rr in enumerate(round_rows):
                    if rr["round"] == r and rr["variant"] == t["variant"] and rr["instance"] == t["instance"] and rr["seed"] == t["seed"]:
                        round_rows[i] = fail_row
                        break
                if rec is not None:
                    ok_row = dict(fail_row)
                    ok_row.update({
                        "found": f"{rec['found']:.15g}", "ms": rec["ms"],
                        "circleNumDiff": f"{rec['circleNumDiff']:.6g}",
                        "overlapLen": f"{rec['overlapLen']:.6g}", "feasible": int(rec["feasible"]),
                        "exit_code": "", "status": "ok_after_retry",
                    })
                    ok_row["attempt"] = 2
                    round_rows.append(ok_row)
        elapsed = time.time() - t0
        r_end = time.strftime("%Y-%m-%d %H:%M:%S")
        rm = {
            "stage": stage, "seed_group": main_seed, "round": r,
            "started": r_start, "finished": r_end, "wall_time_s": round(elapsed, 2),
            "cpu_load_before": load_before, "cpu_load_after": load_after,
            "tasks": len(tasks), "retried": len(missing),
            "instance_order": [i["name"] for i in inst_order],
            "seed_order": seed_order, "variant_order": v_order,
            "ok_rows": sum(1 for x in round_rows if x["status"] in ("ok", "ok_after_retry")),
        }
        round_meta.append(rm)
        (rdir / "meta.json").write_text(json.dumps(rm, indent=2), encoding="utf-8")
        with open(rdir / "progress.jsonl", "w", encoding="utf-8") as pf:
            for p in progress:
                pf.write(json.dumps(p) + "\n")
        all_records.extend(round_rows)
        print(f"[run] round {r} done wall={elapsed:.1f}s ok={rm['ok_rows']}/{len(tasks)} retried={len(missing)}", flush=True)

    # write structured runs.csv
    import csv
    fields = ["stage", "seed_group", "round", "order", "instance", "n", "type", "variant",
              "seed", "timeout", "found", "ms", "circleNumDiff", "overlapLen", "feasible",
              "elapsed", "exit_code", "status"]
    with open(stage_dir / "runs.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields, extrasaction="ignore")
        w.writeheader()
        for rec in sorted(all_records, key=lambda x: (x["round"], x["order"])):
            w.writerow(rec)
    meta["rounds_meta"] = round_meta
    meta["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
    meta["wall_time_s"] = round(time.time() - t_stage, 2)
    meta["ok_records"] = sum(1 for x in all_records if x["status"] in ("ok", "ok_after_retry"))
    meta["status_counts"] = {}
    for x in all_records:
        meta["status_counts"][x["status"]] = meta["status_counts"].get(x["status"], 0) + 1
    (stage_dir / "experiment.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"[run] stage {stage}/{main_seed} finished wall={meta['wall_time_s']/3600:.2f}h "
          f"ok={meta['ok_records']}/{len(all_records)} statuses={meta['status_counts']}", flush=True)
    return 0 if meta["ok_records"] == len(all_records) and all(x["status"] in ("ok", "ok_after_retry") for x in all_records) else 1


if __name__ == "__main__":
    sys.exit(main())
