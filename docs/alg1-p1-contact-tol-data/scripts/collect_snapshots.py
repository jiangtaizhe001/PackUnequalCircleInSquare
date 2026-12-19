import os, subprocess, pathlib, concurrent.futures, shutil
root = pathlib.Path(__file__).resolve().parents[3]
prob = root / "PackUnequalCircleInSquare"
data = prob / "Data"
base = {}
for line in (data / "0.Baseline.txt").read_text().splitlines():
    p = line.split("\t")
    if len(p) >= 6:
        base[p[1]] = (p[5].strip(), p[4].strip())
insts = ["n7s.txt","n8i.txt","n9s.txt","n9i.txt","n10s.txt","n11i.txt","n13s.txt","n15i.txt","n16s.txt","n32i.txt","n50s.txt","n100i.txt"]
snap_dir = root / "Results" / "p1-contact-tol" / "snapshots"
snap_dir.mkdir(parents=True, exist_ok=True)
log_dir = prob / "Submission" / "pucs_dump"
log_dir.mkdir(parents=True, exist_ok=True)
exe = prob / "pucs_dump.exe"

def run(inst):
    fp = snap_dir / (inst + ".snap")
    if fp.exists(): fp.unlink()
    env = os.environ.copy()
    env["PJ_DUMP_FILE"] = str(fp)
    p = subprocess.run([str(exe), "4", "20261217", inst, base[inst][0]],
                       cwd=str(prob), stdin=open(data / inst, "rb"),
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                       env=env, timeout=20)
    return inst, p.returncode, fp.stat().st_size if fp.exists() else 0

with concurrent.futures.ThreadPoolExecutor(max_workers=2) as ex:
    for r in ex.map(run, insts):
        print(r, flush=True)
