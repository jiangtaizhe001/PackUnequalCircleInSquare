#!/usr/bin/env python3
"""Stage 0: build the snapshot-dump solver, collect supplemental snapshots,
and build/run the offline threshold replay tool."""
import concurrent.futures
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
SRC = PROB / "Src"
WORK = pathlib.Path(__file__).resolve().parents[1]
SCRIPTS = WORK / "scripts"
MINGW_BIN = r"D:\mingw64\bin"
CXX = shutil.which("g++") or "g++"


def env_with_mingw():
    env = os.environ.copy()
    env["PATH"] = MINGW_BIN + os.pathsep + env.get("PATH", "")
    return env


def build_dump_exe():
    out = PROB / "pucs_dump_size.exe"
    if out.is_file() and out.stat().st_mtime >= (SRC / "PackUnequalCircleInSquare.cpp").stat().st_mtime:
        return out
    text = (SRC / "PackUnequalCircleInSquare.cpp").read_text(encoding="utf-8")
    # unconditional includes needed by the temporary dump hook
    anchor = '#include <vector>\n'
    extra_includes = anchor + '\n#include <cstdlib>\n#include <fstream>\n'
    text = text.replace(anchor, extra_includes, 1)
    helper = r'''
static void dumpSizeSnapshot(const common::Layout& lay, const std::vector<Coord>& a, Coord sGeo)
{
	const char* path = std::getenv("PJ_DUMP_FILE");
	if (path == nullptr || path[0] == '\0') { return; }
	static int dumped = 0;
	if (dumped >= 60) { return; }
	++dumped;
	std::ofstream out(path, std::ios::app);
	if (!out) { return; }
	out.precision(17);
	const int n = static_cast<int>(a.size());
	out << "S " << n << " " << lay.s << " " << sGeo << "\n";
	out << "A";
	for (int i = 0; i < n; ++i) { out << " " << a[i]; }
	out << "\nP";
	for (int i = 0; i < n; ++i) { out << " " << lay.p[i][0] << " " << lay.p[i][1]; }
	out << "\n";
}

'''
    marker = "ContactTolChoice chooseContactTolerance(const common::Layout& lay, const std::vector<Coord>& a,\n\tCoord sGeo, const common::Params& pr, const TimeLeft& restMilliSec)\n{\n"
    if marker not in text:
        raise RuntimeError("chooseContactTolerance marker not found")
    text = text.replace(marker, helper + marker + "\tdumpSizeSnapshot(lay, a, sGeo);\n", 1)
    src_path = WORK / "src_variants" / "pucs_dump_size.cpp"
    src_path.parent.mkdir(parents=True, exist_ok=True)
    src_path.write_text(text, encoding="utf-8")
    cmd = [CXX, "-std=c++17", "-O2", "-pipe", f"-I{SRC}", str(SRC / "Main.cpp"),
           str(SRC / "PackUnequalCircleInSquareTester.cpp"), str(src_path), "-o", str(out)]
    t0 = time.time()
    proc = subprocess.run(cmd, cwd=str(PROB), capture_output=True, text=True, env=env_with_mingw())
    if proc.returncode != 0:
        raise RuntimeError(proc.stdout + proc.stderr)
    print(f"[stage0] built {out.name} in {time.time()-t0:.1f}s", flush=True)
    return out


def collect_snapshots():
    exe = build_dump_exe()
    snap_dir = WORK / "stage0" / "snapshots"
    snap_dir.mkdir(parents=True, exist_ok=True)
    baseline = {}
    for line in (PROB / "Data" / "0.Baseline.txt").read_text().splitlines():
        p = line.split("\t")
        if len(p) >= 6:
            baseline[p[1].strip()] = p[5].strip()
    names = [f"n{n}{t}.txt" for n in (32, 50, 64, 80, 100) for t in ("s", "i")]
    seed, timeout = 37192741, 25

    def one(name):
        fp = snap_dir / f"{name}.snap"
        if fp.exists():
            fp.unlink()
        env = env_with_mingw()
        env["PJ_DUMP_FILE"] = str(fp)
        t0 = time.time()
        with open(PROB / "Data" / name, "rb") as fin:
            proc = subprocess.run([str(exe), str(timeout), str(seed), name, baseline[name]],
                                  cwd=str(PROB), stdin=fin, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=timeout + 15, env=env)
        lines = fp.read_text().splitlines() if fp.exists() else []
        ns = sum(1 for l in lines if l.startswith("S "))
        return {"instance": name, "exit": proc.returncode, "snapshots": ns,
                "elapsed": round(time.time() - t0, 2)}

    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        for r in pool.map(one, names):
            print("[stage0] snapshot", r, flush=True)
            results.append(r)
    (WORK / "stage0" / "snapshots_summary.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    total_lines = 0
    for fp in sorted(snap_dir.glob("*.snap")):
        total_lines += sum(1 for l in fp.read_text().splitlines() if l.startswith("S "))
    print(f"[stage0] supplemental snapshots total={total_lines}", flush=True)


def build_sweep():
    src = SCRIPTS / "size_sweep.cpp"
    out = SCRIPTS / "size_sweep.exe"
    cmd = [CXX, "-std=c++17", "-O2", "-pipe", f"-I{SRC}", str(src), "-o", str(out)]
    t0 = time.time()
    proc = subprocess.run(cmd, cwd=str(ROOT), capture_output=True, text=True, env=env_with_mingw())
    if proc.returncode != 0:
        raise RuntimeError(proc.stdout + proc.stderr)
    print(f"[stage0] built {out.name} in {time.time()-t0:.1f}s", flush=True)
    return out


def run_sweep():
    exe = build_sweep()
    snaps = sorted((WORK / "stage0" / "snapshots").glob("*.snap"))
    old_snaps = sorted((ROOT / "docs" / "alg1-p1-contact-tol-data" / "stage0" / "snapshots").glob("*.snap"))
    all_snaps = snaps + old_snaps
    out_csv = WORK / "stage0" / "replay.csv"
    cmd = [str(exe), str(out_csv)] + [str(p) for p in all_snaps]
    proc = subprocess.run(cmd, cwd=str(PROB), capture_output=True, text=True, env=env_with_mingw())
    print(proc.stdout, flush=True)
    if proc.returncode != 0:
        print(proc.stderr, flush=True)
        raise RuntimeError(f"size_sweep failed rc={proc.returncode}")
    print(f"[stage0] replay written to {out_csv}", flush=True)


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "all"
    if cmd in ("all", "snapshots"):
        collect_snapshots()
    if cmd in ("all", "sweep"):
        run_sweep()
