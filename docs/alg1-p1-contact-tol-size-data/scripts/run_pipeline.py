#!/usr/bin/env python3
"""Wait for stage 1 to finish, then run analysis and chain stages 2-4 automatically."""
import json
import pathlib
import subprocess
import sys
import time

WORK = pathlib.Path(__file__).resolve().parents[1]
SCRIPTS = WORK / "scripts"
PY = sys.executable
JOBS = "3"


def log(msg):
    print(f"[{time.strftime('%Y-%m-%d %H:%M:%S')}] {msg}", flush=True)


def run(cmd, check=True):
    log("RUN " + " ".join(str(c) for c in cmd))
    proc = subprocess.run([str(c) for c in cmd], cwd=str(WORK.parents[1]),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.stdout:
        print(proc.stdout, end="", flush=True)
    if check and proc.returncode != 0:
        raise RuntimeError(f"command failed rc={proc.returncode}: {cmd}")
    return proc


def main():
    jobs = sys.argv[1] if len(sys.argv) > 1 else JOBS
    # 1. wait for stage 1 summary
    s1_summary = WORK / "stage1" / "37192742" / "summary.json"
    log("waiting for stage 1 summary ...")
    while not s1_summary.is_file():
        time.sleep(30)
    s1 = json.loads(s1_summary.read_text())
    log(f"stage1 finished: {s1}")
    if s1.get("errors") or s1.get("incomplete"):
        raise SystemExit("stage 1 incomplete; stopping pipeline")

    # 2. stage 1 screening
    run([PY, SCRIPTS / "analyze_screening.py",
         "--spec", SCRIPTS / "stage1_spec.json",
         "--stage-dir", WORK / "stage1" / "37192742",
         "--out", WORK / "stage1" / "37192742" / "screening.json"])
    scr1 = json.loads((WORK / "stage1" / "37192742" / "screening.json").read_text())
    if not scr1.get("promoted"):
        log("no stage-1 candidate improves both F and A; per plan stopping promotion")
        (WORK / "pipeline_done.json").write_text(json.dumps({"stopped_after": "stage1"}, indent=2))
        return

    # 3. stage 2
    run([PY, SCRIPTS / "make_next_spec.py", "stage2",
         "--screening", WORK / "stage1" / "37192742" / "screening.json",
         "--out", SCRIPTS / "stage2_spec.json"])
    run([PY, SCRIPTS / "run_stage.py", "--spec", SCRIPTS / "stage2_spec.json", "--jobs", jobs])
    s2_summary = WORK / "stage2" / "37192743" / "summary.json"
    s2 = json.loads(s2_summary.read_text())
    log(f"stage2 finished: {s2}")
    if s2.get("errors") or s2.get("incomplete"):
        raise SystemExit("stage 2 incomplete; stopping pipeline")
    run([PY, SCRIPTS / "analyze_screening.py",
         "--spec", SCRIPTS / "stage2_spec.json",
         "--stage-dir", WORK / "stage2" / "37192743",
         "--out", WORK / "stage2" / "37192743" / "screening.json"])
    scr2 = json.loads((WORK / "stage2" / "37192743" / "screening.json").read_text())
    if not scr2.get("promoted"):
        log("stage-2 chosen candidate does not improve both F and A; per plan stopping promotion")
        (WORK / "pipeline_done.json").write_text(json.dumps({"stopped_after": "stage2"}, indent=2))
        return

    # 4. stage 3 (two independent batches)
    s3dir = WORK / "stage3"
    s3dir.mkdir(parents=True, exist_ok=True)
    run([PY, SCRIPTS / "make_next_spec.py", "stage3",
         "--stage2-spec", SCRIPTS / "stage2_spec.json",
         "--screening", WORK / "stage2" / "37192743" / "screening.json",
         "--out", s3dir,
         "--replay", WORK / "stage0" / "replay.csv"])
    s3_specs = sorted(s3dir.glob("stage3_*_spec.json"))
    for sp in s3_specs:
        run([PY, SCRIPTS / "run_stage.py", "--spec", sp, "--jobs", jobs])
        seed = json.loads(sp.read_text())["seed"]
        ssum = WORK / "stage3" / str(seed) / "summary.json"
        sm = json.loads(ssum.read_text())
        log(f"stage3 batch {seed} finished: {sm}")
        if sm.get("errors") or sm.get("incomplete"):
            raise SystemExit(f"stage3 batch {seed} incomplete")
    run([PY, SCRIPTS / "analyze_validation.py", "stage3",
         "--spec"] + s3_specs + ["--dirs", WORK / "stage3" / "37192744", WORK / "stage3" / "37192745",
         "--out", s3dir / "validation.json"])

    # 5. stage 4
    run([PY, SCRIPTS / "make_next_spec.py", "stage4",
         "--stage2-spec", SCRIPTS / "stage2_spec.json",
         "--screening", WORK / "stage2" / "37192743" / "screening.json",
         "--out", SCRIPTS / "stage4_spec.json"])
    run([PY, SCRIPTS / "run_stage.py", "--spec", SCRIPTS / "stage4_spec.json", "--jobs", jobs])
    s4_summary = WORK / "stage4" / "37192746" / "summary.json"
    s4 = json.loads(s4_summary.read_text())
    log(f"stage4 finished: {s4}")
    if s4.get("errors") or s4.get("incomplete"):
        raise SystemExit("stage 4 incomplete")
    run([PY, SCRIPTS / "analyze_validation.py", "stage4",
         "--spec", SCRIPTS / "stage4_spec.json",
         "--dirs", WORK / "stage4" / "37192746",
         "--out", WORK / "stage4" / "validation.json"])
    log("PIPELINE DONE")
    (WORK / "pipeline_done.json").write_text(json.dumps({"stopped_after": None, "done": True}, indent=2))


if __name__ == "__main__":
    main()
