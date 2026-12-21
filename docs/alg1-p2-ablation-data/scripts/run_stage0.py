#!/usr/bin/env python3
"""Stage 0 for docs/alg1-p2-ablation-plan.md.

Builds an instrumented copy of the solver source, compiles scripts/probe_p2.cpp,
runs the HZ / neighbour-list / RSA probes and writes CSVs under
Results/p2-ablation/stage0/.
"""
import csv
import hashlib
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[3]
PROB = ROOT / "PackUnequalCircleInSquare"
SRC = PROB / "Src"
BASE_SRC = SRC / "PackUnequalCircleInSquare.cpp"
SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
RESULTS_ROOT = ROOT / "Results" / "p2-ablation"
OUT_DIR = RESULTS_ROOT / "stage0"
BUILD_DIR = RESULTS_ROOT / "build"
MINGW_BIN = r"D:\mingw64\bin"
CXX = shutil.which("g++") or "g++"


def env_with_mingw():
    env = os.environ.copy()
    env["PATH"] = MINGW_BIN + os.pathsep + env.get("PATH", "")
    return env


def replace_once(text, old, new, label):
    n = text.count(old)
    if n != 1:
        raise RuntimeError(f"instrumentation anchor {label} matched {n} times")
    return text.replace(old, new, 1)


def make_instrumented_source():
    text = BASE_SRC.read_text(encoding="utf-8")
    text = replace_once(
        text,
        "namespace linesearch {\n",
        "namespace linesearch {\n"
        "inline long long gHzCalls = 0, gHzEvals = 0, gHzAccepted = 0;\n"
        "inline long long gHzFallback = 0, gHzExpand = 0, gHzExhaust = 0;\n",
        "linesearch counters")
    text = replace_once(
        text,
        "\tconst int maxEval = (pr.hzMaxEvals > 0) ? pr.hzMaxEvals : 40;\n",
        "\tconst int maxEval = (pr.hzMaxEvals > 0) ? pr.hzMaxEvals : 40;\n"
        "\t++gHzCalls;\n",
        "hz call")
    text = replace_once(
        text,
        "\t\t++evals;\n",
        "\t\t++evals;\n\t\t++gHzEvals;\n",
        "hz eval")
    text = replace_once(
        text,
        "\t\t\tif (satisfied) {\n\t\t\t\txOut = xTrial;",
        "\t\t\tif (satisfied) {\n\t\t\t\t++gHzAccepted;\n\t\t\t\txOut = xTrial;",
        "hz accept")
    text = replace_once(
        text,
        "\t\t\t\t\talpha = lo + (lo - oldLo) * ratio;\n",
        "\t\t\t\t\t++gHzExpand;\n\t\t\t\t\talpha = lo + (lo - oldLo) * ratio;\n",
        "hz expand")
    text = replace_once(
        text,
        "\tif (!hasBest) { return false; }\n\txOut = bestX;",
        "\tif (evals >= maxEval) { ++gHzExhaust; }\n"
        "\tif (!hasBest) { return false; }\n"
        "\t++gHzFallback;\n"
        "\txOut = bestX;",
        "hz fallback")

    # common neighbour-list counters
    text = replace_once(
        text,
        "struct NeighborState {\n",
        "inline long long gNbInitCalls = 0, gNbTriggers = 0, gNbRebuilds = 0;\n"
        "inline long long gNbFullFallbacks = 0, gNbMismatches = 0, gNbPairsTotal = 0;\n\n"
        "struct NeighborState {\n",
        "neighbor counters")
    text = replace_once(
        text,
        "\tstate.full = false;\n"
        "\tstate.base.assign(x.begin(), x.begin() + 2 * n);\n"
        "\tstate.cutoff = dCut * scale;\n"
        "\tbuildNeighborListsAt(x, n, state.cutoff, state.lists);\n"
        "}",
        "\tstate.full = false;\n"
        "\tstate.base.assign(x.begin(), x.begin() + 2 * n);\n"
        "\tstate.cutoff = dCut * scale;\n"
        "\tbuildNeighborListsAt(x, n, state.cutoff, state.lists);\n"
        "\t++gNbInitCalls;\n"
        "\tfor (const auto& list : state.lists) { gNbPairsTotal += static_cast<long long>(list.size()); }\n"
        "}",
        "neighbor init")
    text = replace_once(
        text,
        "\t++state.rebuilds;\n"
        "\tstate.base.assign(x.begin(), x.begin() + 2 * n);\n"
        "\tstate.cutoff = state.dCut * scale;\n"
        "\tbuildNeighborListsAt(x, n, state.cutoff, state.lists);\n"
        "\treturn true;",
        "\t++state.rebuilds;\n"
        "\tstate.base.assign(x.begin(), x.begin() + 2 * n);\n"
        "\tstate.cutoff = state.dCut * scale;\n"
        "\tbuildNeighborListsAt(x, n, state.cutoff, state.lists);\n"
        "\t++gNbRebuilds;\n"
        "\tfor (const auto& list : state.lists) { gNbPairsTotal += static_cast<long long>(list.size()); }\n"
        "\treturn true;",
        "neighbor rebuild")
    text = replace_once(
        text,
        "\tif (state.rebuilds >= state.rebuildLimit || !(scale > 0.0) || !std::isfinite(scale)\n"
        "\t\t|| !(state.dCut > 0.0) || static_cast<int>(x.size()) < 2 * n) {\n"
        "\t\tstate.full = true;",
        "\tif (state.rebuilds >= state.rebuildLimit || !(scale > 0.0) || !std::isfinite(scale)\n"
        "\t\t|| !(state.dCut > 0.0) || static_cast<int>(x.size()) < 2 * n) {\n"
        "\t\t++gNbFullFallbacks;\n"
        "\t\tstate.full = true;",
        "neighbor full fallback")
    text = replace_once(
        text,
        "\tif (!stale) { return; }\n\trebuildNeighborState(state, x, n, scale);",
        "\tif (!stale) { return; }\n\t++gNbTriggers;\n\trebuildNeighborState(state, x, n, scale);",
        "neighbor trigger")
    text = replace_once(
        text,
        "\t\tif (!(fullValue > neighborValue + eps)) { return; }\n"
        "\t\t// The neighbour model missed an overlapping pair; discard the history learned from it.",
        "\t\tif (!(fullValue > neighborValue + eps)) { return; }\n"
        "\t\t++common::gNbMismatches;\n"
        "\t\t// The neighbour model missed an overlapping pair; discard the history learned from it.",
        "sumt mismatch")
    text = replace_once(
        text,
        "\t\t// The list missed an overlapping pair (normally impossible with the guard, but kept as\n"
        "\t\t// a safety net): rebuild at the current positions and retry while budget remains.\n"
        "\t\tpacked = packPositions(p);",
        "\t\t// The list missed an overlapping pair (normally impossible with the guard, but kept as\n"
        "\t\t// a safety net): rebuild at the current positions and retry while budget remains.\n"
        "\t\t++common::gNbMismatches;\n"
        "\t\tpacked = packPositions(p);",
        "two-stage mismatch")
    return text


def read_csv_summary(path, key_fields):
    rows = []
    with path.open(newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            rows.append(row)
    return rows


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    instrumented = make_instrumented_source()
    solver_path = BUILD_DIR / "probe_solver.cpp"
    solver_path.write_text(instrumented, encoding="utf-8")
    exe_path = BUILD_DIR / "probe_p2.exe"
    cmd = [CXX, "-std=c++17", "-O2", "-pipe", f"-I{BUILD_DIR}", f"-I{SRC}",
           str(SCRIPT_DIR / "probe_p2.cpp"), "-o", str(exe_path)]
    t0 = time.time()
    proc = subprocess.run(cmd, cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, env=env_with_mingw())
    if proc.returncode != 0:
        print(proc.stdout, file=sys.stderr)
        raise RuntimeError("probe compile failed")
    build_ms = (time.time() - t0) * 1000.0
    print(f"[stage0] built {exe_path.name} in {build_ms/1000:.1f}s", flush=True)

    t0 = time.time()
    proc = subprocess.run([str(exe_path), str(OUT_DIR)], cwd=str(ROOT), stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, env=env_with_mingw())
    run_s = time.time() - t0
    (OUT_DIR / "probe_run.log").write_text(proc.stdout or "", encoding="utf-8")
    if proc.returncode != 0:
        print(proc.stdout, file=sys.stderr)
        raise RuntimeError(f"probe failed rc={proc.returncode}")
    print(proc.stdout.strip(), flush=True)

    summary = {
        "stage": "stage0",
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "compile_s": round(build_ms / 1000.0, 2),
        "run_s": round(run_s, 2),
        "source_sha256": hashlib.sha256(BASE_SRC.read_bytes()).hexdigest(),
        "instrumented_sha256": hashlib.sha256(instrumented.encode()).hexdigest(),
        "probe_exe_sha256": hashlib.sha256(exe_path.read_bytes()).hexdigest(),
        "compiler": subprocess.run([CXX, "--version"], capture_output=True, text=True,
                                   env=env_with_mingw()).stdout.splitlines()[0],
    }
    hz = read_csv_summary(OUT_DIR / "hz_probe.csv", [])
    nb = read_csv_summary(OUT_DIR / "neighbor_probe.csv", [])
    rsa = read_csv_summary(OUT_DIR / "rsa_probe.csv", [])
    summary["hz_rows"] = len(hz)
    summary["neighbor_rows"] = len(nb)
    summary["rsa_rows"] = len(rsa)
    (OUT_DIR / "stage0_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"[stage0] done: hz={len(hz)} neighbor={len(nb)} rsa={len(rsa)} rows, "
          f"probe run {run_s:.1f}s", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
