#!/usr/bin/env python3
"""Wait for calibration, analyze it, run same-panel screening with the chosen number of rounds."""
import json
import pathlib
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[3]
WORK = ROOT / "Results" / "p1-contact-tol-repeat"
SCRIPTS = WORK / "scripts"
PY = sys.executable
JOBS = "3"


def log(msg):
    print(f"[{time.strftime('%Y-%m-%d %H:%M:%S')}] {msg}", flush=True)


def run(cmd, check=True):
    log("RUN " + " ".join(str(c) for c in cmd))
    proc = subprocess.run([str(c) for c in cmd], cwd=str(ROOT),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.stdout:
        print(proc.stdout, end="", flush=True)
    if check and proc.returncode != 0:
        raise RuntimeError(f"command failed rc={proc.returncode}: {cmd}")
    return proc


def main():
    jobs = sys.argv[1] if len(sys.argv) > 1 else JOBS
    # 1. wait for calibration experiment.json with finished
    cal_exp = WORK / "calibration" / "37192811" / "experiment.json"
    log("waiting for calibration completion ...")
    while True:
        if cal_exp.is_file():
            try:
                d = json.loads(cal_exp.read_text())
                if d.get("finished"):
                    log(f"calibration finished wall={d.get('wall_time_s')}s ok={d.get('ok_records')} statuses={d.get('status_counts')}")
                    if d.get("ok_records") != len(d.get("statuses", {}) and []) and False:
                        pass
                    break
            except Exception:
                pass
        time.sleep(30)
    # verify calibration complete: expected 400 ok records
    exp = json.loads(cal_exp.read_text())
    if exp.get("ok_records") != 400 or any(k not in ("ok", "ok_after_retry") for k in exp.get("status_counts", {})):
        raise SystemExit(f"calibration incomplete: ok={exp.get('ok_records')} statuses={exp.get('status_counts')}")

    # 2. analyze calibration
    cal_out = WORK / "calibration" / "37192811" / "analysis"
    run([PY, SCRIPTS / "analyze_calibration.py",
         "--spec", SCRIPTS / "calibration_spec.json",
         "--stage-dir", WORK / "calibration" / "37192811",
         "--out-dir", cal_out])
    cal = json.loads((cal_out / "calibration.json").read_text())
    rounds = int(cal["screen_rounds_decision"])
    log(f"calibration decision: screen_rounds={rounds}, panel SD={cal['panel_best5_A_vs_F_sd_pp']:.4f}pp")

    # 3. screening specs (2 seed groups x F/A/R x 18 instances x 5 seeds x rounds)
    seeds = json.loads((WORK / "seeds.json").read_text())["groups"]
    F = {"label": "F", "params": {"useAdaptiveContactTol": False}}
    A = {"label": "A", "params": {"useAdaptiveContactTol": True, "contactTolMax": 1e-3}}
    R = {"label": "R", "params": {
        "useAdaptiveContactTol": True, "contactTolMax": 2e-3,
        "contactAdaptiveMinCircles": 24, "contactRelativeSplit": 0,
        "contactTolRelMax": 0.008, "contactTolRelMaxLarge": 0.0}}
    insts = [f"n{n}{t}.txt" for n in (13, 20, 28, 36, 44, 52, 72, 88, 96) for t in ("s", "i")]
    screen_specs = []
    for key in ("screen1", "screen2"):
        spec = {
            "stage": "screening", "seed_group": seeds[key]["main"],
            "derived_seeds": seeds[key]["derived"], "rounds": rounds,
            "timeout": 25, "instances": insts, "variants": [F, A, R],
        }
        sp = SCRIPTS / f"screening_{key}_spec.json"
        sp.write_text(json.dumps(spec, indent=2), encoding="utf-8")
        screen_specs.append(sp)
    (SCRIPTS / "screening_rounds.json").write_text(json.dumps({
        "screen_rounds": rounds,
        "source": "calibration panel best5 SD vs 0.03pp threshold",
        "calibration_panel_sd_pp": cal["panel_best5_A_vs_F_sd_pp"],
    }, indent=2), encoding="utf-8")

    # 4. run screening groups
    for sp in screen_specs:
        run([PY, SCRIPTS / "repeat_runner.py", "--spec", sp, "--jobs", jobs])
        spec = json.loads(sp.read_text())
        gd = WORK / "screening" / str(spec["seed_group"])
        exp = json.loads((gd / "experiment.json").read_text())
        expected = len(insts) * len(spec["derived_seeds"]) * 3 * rounds
        log(f"screening group {spec['seed_group']}: wall={exp.get('wall_time_s')}s ok={exp.get('ok_records')}/{expected} statuses={exp.get('status_counts')}")
        if exp.get("ok_records") != expected or int(exp.get("status_counts", {}).get("missing_log", 0)) > 0:
            raise SystemExit(f"screening group {spec['seed_group']} incomplete")

    # 5. analyze screening
    out_dir = WORK / "screening" / "analysis"
    run([PY, SCRIPTS / "analyze_screening_repeat.py",
         "--specs"] + screen_specs + ["--stage-root", WORK / "screening", "--out-dir", out_dir])
    scr = json.loads((out_dir / "screening.json").read_text())
    decision = scr.get("decision", {})
    log("screening decision: " + json.dumps(decision))
    (WORK / "pipeline_done.json").write_text(json.dumps({
        "calibration_done": True,
        "screen_rounds": rounds,
        "screening_done": True,
        "decision": decision,
    }, indent=2), encoding="utf-8")
    log("REPEAT PIPELINE DONE (calibration + screening)")


if __name__ == "__main__":
    main()
