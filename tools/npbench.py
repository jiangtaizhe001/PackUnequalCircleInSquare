#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
NPBenchmark-SDK 本地测试脚本(仅依赖 Python 标准库).

功能
----
  list    列出 SDK 中可测试的问题
  build   编译某个问题的 Src 目录下全部源码 (产出 <问题>/<exe>.exe)
  run     按 Data/0.Baseline.txt 逐个算例、逐次重复地运行测试, 汇总得分
  bench   build + run
  report  不重新运行, 只解析已有的 Submission/<exe>/run.log
  clean   删除编译产物、日志与结果

用法示例
--------
  python tools/npbench.py list
  python tools/npbench.py build MaxNumber
  python tools/npbench.py run   MaxNumber
  python tools/npbench.py bench MaxNumber --repeat 1 --timeout 2
  python tools/npbench.py run   MaxNumber --filter "0n6|2n11" --jobs 2 --seed 4082
  python tools/npbench.py report MaxNumber

扩展方式
--------
  1) 新问题只需在 Src + Data/0.Baseline.txt 齐备, 脚本会自动发现(默认 sense="min");
     也可在 PROBLEM_REGISTRY 中登记更好的默认值(exe 名 / 目标函数方向 / 日志列位置)。
  2) 目标方向不同 -> sense="max"|"min"; 日志列不同 -> obj_col/time_col/viol_cols。
  3) 换编译器或加编译参数 -> --cxx / --flags / --std (也可写在注册表 flags 里)。
  4) 想把提交源码放到别的目录 -> build --extra-src <目录> 会一并编译并加 -I 包含路径。

约定(与 SDK 模板一致)
----------------------
  * 可执行文件名决定日志目录: 可执行文件叫 mn.exe -> 日志在 Submission/mn/run.log。
  * run.log 每行: 算例名 \t 随机种子 \t 目标值 \t 用时(ms) \t 违约量1 \t 违约量2 ...
    (违约量全为 0 视为可行解)。
  * 单算例模式: <exe> <secTimeout> <seed> <instanceName> <bestKnown> < Data/<instanceName>
"""

from __future__ import annotations

import argparse
import copy
import csv
import json
import math
import random
import re
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

SDK_ROOT = Path(__file__).resolve().parent.parent
SOURCE_EXTS = {".cpp", ".cc", ".c", ".cxx"}
EXIT_MARGIN_SEC = 15  # 模板 tester 自带 secTimeout+8 的看门狗, 这里再留出余量
VIOLATION_EPS = 1e-6


# --------------------------------------------------------------------------- 配置


@dataclass
class ProblemConfig:
    """单个问题的测试/编译约定。"""

    exe: str = ""                      # 可执行文件名(不含扩展名), 同时决定日志目录
    sense: str = "min"                 # 目标函数方向: "max" 越大越好 / "min" 越小越好
    obj_col: int = 2                   # run.log 中目标值的列号
    time_col: int = 3                  # run.log 中用时的列号
    viol_cols: Optional[List[int]] = None  # 违约量列号, None 表示从 obj/time 之后全部
    std: str = "c++17"
    flags: List[str] = field(default_factory=list)
    process_safe_log: bool = False      # Tester 是否用跨进程锁串行化 run.log 追加


# 已知问题的默认约定; 未登记的问题会被自动发现并使用通用默认值。
PROBLEM_REGISTRY: Dict[str, ProblemConfig] = {
    "MaxNumber": ProblemConfig(exe="mn", sense="max"),
    "PackUnequalCircleInSquare": ProblemConfig(exe="pucs", sense="min", process_safe_log=True),
}


def discover_problems(root: Path) -> Dict[str, ProblemConfig]:
    """扫描 SDK 根目录, 返回 {问题名: 配置}。"""
    found: Dict[str, ProblemConfig] = {}
    for d in sorted(p for p in root.iterdir() if p.is_dir()):
        if not (d / "Src").is_dir() or not (d / "Data" / "0.Baseline.txt").is_file():
            continue
        cfg = copy.deepcopy(PROBLEM_REGISTRY.get(d.name, ProblemConfig()))
        if not cfg.exe:
            cfg.exe = re.sub(r"[^a-z0-9]+", "", d.name.lower()) or d.name.lower()
        found[d.name] = cfg
    return found


def resolve_problem(root: Path, name: str) -> Tuple[Path, ProblemConfig]:
    problems = discover_problems(root)
    if name in problems:
        return root / name, problems[name]
    for key, cfg in problems.items():  # 大小写/前缀不敏感匹配
        if key.lower() == name.lower():
            return root / key, cfg
    raise SystemExit(f"未找到问题 {name!r}; 可用: {', '.join(problems) or '(无)'}")


# --------------------------------------------------------------------------- 数据


@dataclass
class Instance:
    """Data/0.Baseline.txt 的一行。"""

    level: int
    name: str
    repeat: int
    min_opt_run: int  # 该难度等级内必须"持平最优"的最少次数
    sec_timeout: int
    best: float       # 已知最优目标值


@dataclass
class RunRecord:
    """一次运行在 run.log 中留下的一行。"""

    instance: str
    seed: int
    obj: float
    ms: int
    viol: List[float] = field(default_factory=list)
    exit_code: Optional[int] = None
    error: str = ""

    @property
    def feasible(self) -> bool:
        return not self.error and all(abs(v) <= VIOLATION_EPS for v in self.viol)

    @property
    def violation_sum(self) -> float:
        return sum(abs(v) for v in self.viol)


@dataclass
class InstanceResult:
    instance: Instance
    runs: List[RunRecord] = field(default_factory=list)

    def best_run(self, sense: str) -> Optional[RunRecord]:
        feas = [r for r in self.runs if r.feasible]
        if not feas:
            return None
        return max(feas, key=lambda r: r.obj) if sense == "max" else min(feas, key=lambda r: r.obj)


# --------------------------------------------------------------------------- 工具


def load_baseline(problem_dir: Path) -> List[Instance]:
    path = problem_dir / "Data" / "0.Baseline.txt"
    instances: List[Instance] = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        tok = line.split()
        if len(tok) < 6:
            continue  # 空行/注释行
        instances.append(Instance(int(tok[0]), tok[1], int(tok[2]), int(tok[3]),
                                  int(tok[4]), float(tok[5])))
    return instances


def fmt_num(x: float) -> str:
    if x == int(x) and abs(x) < 1e15:
        return str(int(x))
    return repr(x)


def source_files(src_dir: Path) -> List[Path]:
    return sorted(p for p in src_dir.rglob("*") if p.is_file() and p.suffix.lower() in SOURCE_EXTS)


def rel(path: Path, root: Path) -> str:
    try:
        return str(path.relative_to(root))
    except ValueError:
        return str(path)


def run_cmd(cmd: Sequence[str], cwd: Path, log_path: Path, quiet: bool) -> int:
    proc = subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    out = proc.stdout or ""
    log_path.parent.mkdir(parents=True, exist_ok=True)
    # Keep only the latest invocation.  Appending here used to leave errors from
    # previously fixed source revisions in build.log forever (and a successful
    # compiler run without warnings wrote nothing at all).
    with log_path.open("w", encoding="utf-8") as f:
        f.write(" ".join(cmd) + "\n")
        if out:
            f.write(out)
            if not out.endswith("\n"):
                f.write("\n")
    if out.strip():
        if not quiet:
            print(out.rstrip())
    return proc.returncode


def compiler_compat_flags(compiler: str, std: str, cwd: Path, flags: Sequence[str]) -> List[str]:
    """Return a local workaround only when this compiler's own <cmath> cannot compile.

    Some MinGW GCC 13.2 packages have libstdc++ headers that call
    __builtin_nexttowardl, while their cc1plus does not provide that builtin.
    Even a minimal `#include <cmath>` then fails through no fault of the solver.
    Probe once and map the missing builtin to the available generic builtin; do
    nothing on healthy toolchains or when the caller already passed the macro.
    """
    macro = "-D__builtin_nexttowardl=__builtin_nexttoward"
    if any(item == macro or item.startswith(macro + "=") for item in flags):
        return []
    probe = "#include <cmath>\nint main() { return 0; }\n"
    base = [compiler, f"-std={std}", "-x", "c++", "-fsyntax-only", "-"]
    try:
        healthy = subprocess.run(base, cwd=str(cwd), input=probe, stdout=subprocess.DEVNULL,
                                 stderr=subprocess.DEVNULL, text=True)
        if healthy.returncode == 0:
            return []
        with_flag = subprocess.run(base + [macro], cwd=str(cwd), input=probe,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, text=True)
        return [macro] if with_flag.returncode == 0 else []
    except OSError:
        return []


# --------------------------------------------------------------------------- build


def do_build(problem_dir: Path, cfg: ProblemConfig, root: Path, *, exe: Optional[str] = None,
             extra_src: Sequence[str] = (), cxx: Optional[str] = None, std: Optional[str] = None,
             flags: Sequence[str] = (), force: bool = False, quiet: bool = False) -> Path:
    exe_name = exe or cfg.exe
    src_dir = problem_dir / "Src"
    sources = source_files(src_dir)
    if not sources:
        raise SystemExit(f"{rel(src_dir, root)} 中没有可编译的源文件")

    include_dirs = [src_dir]
    for extra in extra_src:
        p = Path(extra).resolve()
        if not p.is_dir():
            raise SystemExit(f"额外的源码目录不存在: {extra}")
        include_dirs.append(p)
        sources.extend(source_files(p))

    out_exe = problem_dir / f"{exe_name}.exe"
    compiler = cxx or shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        raise SystemExit("未找到 C++ 编译器, 请用 --cxx 指定 (如 g++, clang++, cl)")

    if not force and out_exe.is_file():
        newest = max(p.stat().st_mtime for p in sources)
        if out_exe.stat().st_mtime >= newest:
            print(f"[build] {rel(out_exe, root)} 已是最新, 跳过 (--force 可强制重编译)")
            (problem_dir / "Submission" / exe_name).mkdir(parents=True, exist_ok=True)
            return out_exe

    chosen_std = std or cfg.std
    requested_flags = [*cfg.flags, *flags]
    compat_flags = compiler_compat_flags(compiler, chosen_std, problem_dir, requested_flags)
    if compat_flags and not quiet:
        print("[build] 检测到本机编译器 <cmath> 缺少 __builtin_nexttowardl，已自动加入兼容宏")
    cmd = [compiler, f"-std={chosen_std}", "-O2", "-pipe", *requested_flags, *compat_flags]
    cmd += [f"-I{d}" for d in include_dirs]
    cmd += [str(p) for p in sources]
    cmd += ["-o", str(out_exe)]

    print(f"[build] {len(sources)} 个源文件 -> {rel(out_exe, root)}")
    t0 = time.time()
    code = run_cmd(cmd, problem_dir, root / "Results" / "build.log", quiet)
    if code != 0:
        raise SystemExit(f"[build] 编译失败 (exit={code}), 详见 Results/build.log")
    (problem_dir / "Submission" / exe_name).mkdir(parents=True, exist_ok=True)
    print(f"[build] 完成, 用时 {time.time() - t0:.1f}s")
    return out_exe


# --------------------------------------------------------------------------- run


def log_path_of(problem_dir: Path, exe_name: str) -> Path:
    return problem_dir / "Submission" / exe_name / "run.log"


def parse_log(path: Path, cfg: ProblemConfig) -> List[RunRecord]:
    records: List[RunRecord] = []
    if not path.is_file():
        return records
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        parts = raw.split("\t")
        if len(parts) <= max(cfg.obj_col, cfg.time_col):
            continue
        try:
            obj = float(parts[cfg.obj_col])
            ms = int(float(parts[cfg.time_col]))
        except ValueError:
            continue
        viol_idx = cfg.viol_cols if cfg.viol_cols is not None else range(cfg.time_col + 1, len(parts))
        viol: List[float] = []
        try:
            for i in viol_idx:
                if i < len(parts):
                    viol.append(float(parts[i]))
        except ValueError:
            continue
        try:
            seed = int(parts[1])
        except (IndexError, ValueError):
            seed = -1
        records.append(RunRecord(instance=parts[0], seed=seed, obj=obj, ms=ms, viol=viol))
    return records


def run_one(exe: Path, problem_dir: Path, inst: Instance, seed: int, timeout: int) -> RunRecord:
    data_path = problem_dir / "Data" / inst.name
    cmd = [str(exe), str(timeout), str(seed), inst.name, fmt_num(inst.best)]
    t0 = time.time()
    try:
        with data_path.open("rb") as fin:
            proc = subprocess.run(cmd, cwd=str(problem_dir), stdin=fin,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  timeout=timeout + EXIT_MARGIN_SEC)
        code, out = proc.returncode, (proc.stdout or b"").decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        return RunRecord(inst.name, seed, 0.0, int((time.time() - t0) * 1000),
                         [-1.0], exit_code=-1, error=f"进程超时(>{timeout + EXIT_MARGIN_SEC}s)")
    except FileNotFoundError:
        return RunRecord(inst.name, seed, 0.0, 0, [-1.0], exit_code=-1, error=f"缺少数据文件 {data_path}")

    if code < 0 or code == 0xFFFFFFFF:  # tester 的看门狗: exit(-1) => 超时
        return RunRecord(inst.name, seed, 0.0, int((time.time() - t0) * 1000),
                         [-1.0], exit_code=code, error="超时(TimeLimitExceeded)")
    if code == 0xFFFFFFFE:
        return RunRecord(inst.name, seed, 0.0, int((time.time() - t0) * 1000),
                         [-1.0], exit_code=code, error="内存超限(OutOfMemory)")
    if code != 0:
        return RunRecord(inst.name, seed, 0.0, int((time.time() - t0) * 1000),
                         [-1.0], exit_code=code, error=f"异常退出 exit={code} {out.strip()[:200]}")
    # 正常情况下目标值/用时以 run.log 为准, 稍后回填。
    return RunRecord(inst.name, seed, 0.0, 0, [], exit_code=0)


def do_run(problem_dir: Path, cfg: ProblemConfig, root: Path, *, exe: Optional[str] = None,
           repeat: Optional[int] = None, timeout: Optional[int] = None,
           seed: Optional[int] = None, pattern: Optional[str] = None,
           levels: Optional[Sequence[int]] = None, jobs: int = 1,
           gate: bool = True, fresh_log: bool = True, dry_run: bool = False,
           score_mode: str = "practical") -> Dict:
    exe_name = exe or cfg.exe
    exe_path = problem_dir / f"{exe_name}.exe"
    if not exe_path.is_file() and not dry_run:
        raise SystemExit(f"未找到 {rel(exe_path, root)}, 请先执行 build")

    instances = load_baseline(problem_dir)
    if pattern:
        rx = re.compile(pattern)
        instances = [i for i in instances if rx.search(i.name)]
    if levels:
        instances = [i for i in instances if i.level in set(levels)]
    if not instances:
        raise SystemExit("没有匹配的算例 (检查 --filter / --levels)")

    lpath = log_path_of(problem_dir, exe_name)
    if fresh_log and lpath.is_file() and not dry_run:
        backup = lpath.with_suffix(".log.prev")
        try:
            shutil.copyfile(lpath, backup)
            lpath.unlink()
        except OSError as e:
            print(f"[run] 警告: 无法清理旧日志 {lpath}: {e}")

    base_seed = seed if seed is not None else random.randrange(1, 1 << 30)
    print(f"[run] 问题={problem_dir.name} 可执行={exe_name}.exe 算例数={len(instances)} "
          f"基准种子={base_seed} 方向={cfg.sense} jobs={jobs}")
    if jobs > 1 and cfg.process_safe_log:
        print("[run] jobs>1 并行运行；Tester 已用跨进程文件锁保护 run.log 追加")
    elif jobs > 1:
        print("[run] 注意: jobs>1 时多个进程会同时追加同一个 run.log, Windows 下不保证写入原子性, "
              "可能出现日志行丢失(表现为 feasible 计数偏少); 追求准确请用 --jobs 1(默认)")

    results: Dict[str, InstanceResult] = {i.name: InstanceResult(i) for i in instances}
    order = sorted({i.level for i in instances})
    seeds: Dict[Tuple[str, int], int] = {}
    for inst in instances:
        for k in range(repeat if repeat is not None else inst.repeat):
            seeds[(inst.name, k)] = (base_seed * 1000003 + k) % (1 << 31) or 1

    if dry_run:
        for inst in instances:
            for k in range(repeat if repeat is not None else inst.repeat):
                to = timeout if timeout is not None else inst.sec_timeout
                print(f"  {' '.join([str(exe_path), str(to), str(seeds[(inst.name, k)]), inst.name, fmt_num(inst.best)])}"
                      f" < Data/{inst.name}")
        return {"dry_run": True}

    # 逐难度等级执行, 复现官方 testAll 的"某等级未达标则提前终止"行为。
    aborted_at: Optional[int] = None
    t0 = time.time()
    for level in order:
        if aborted_at is not None:
            break
        level_insts = [i for i in instances if i.level == level]
        jobs_list = [(i, k) for i in level_insts
                     for k in range(repeat if repeat is not None else i.repeat)]

        def work(item: Tuple[Instance, int]) -> RunRecord:
            inst, k = item
            to = timeout if timeout is not None else inst.sec_timeout
            return run_one(exe_path, problem_dir, inst, seeds[(inst.name, k)], to)

        for rec in map_jobs(jobs, work, jobs_list):
            results[rec.instance].runs.append(rec)
        _refresh_from_log(results, lpath, cfg)

        # 等级内"与已知最优持平"的次数是否满足要求
        need = sum(i.min_opt_run for i in level_insts)
        if gate and need > 0:
            got = sum(1 for inst in level_insts for rec in results[inst.name].runs
                      if rec.feasible and _is_at_least_as_good(rec.obj, inst.best, cfg.sense))
            if got < need:
                aborted_at = level
                print(f"[run] 等级 {level} 持平最优次数 {got} < 要求 {need}, 后续等级提前终止 "
                      f"(与官方 testAll 行为一致; 可用 --no-gate 关闭)")

    # 从日志补齐进程内未返回的数值(目标值/用时以 run.log 为准)
    _refresh_from_log(results, lpath, cfg)

    elapsed = time.time() - t0
    report = summarize(results, cfg, aborted_at=aborted_at, elapsed=elapsed,
                       meta={"problem": problem_dir.name, "exe": exe_name,
                             "seed": base_seed, "repeat": repeat, "timeout": timeout,
                             "jobs": jobs, "gate": gate, "levels": list(levels) if levels else None,
                             "score_mode": score_mode,
                             "timestamp": time.strftime("%Y-%m-%d %H:%M:%S")})
    save_report(root, problem_dir.name, exe_name, report)
    print_report(report, cfg)
    return report


def _refresh_from_log(results: Dict[str, InstanceResult], lpath: Path, cfg: ProblemConfig) -> None:
    """用 run.log 中实际记录的目标值/违约量/用时回填各次运行(进程本身不返回这些值)。"""
    logged = {(r.instance, r.seed): r for r in parse_log(lpath, cfg)}
    for res in results.values():
        for r in res.runs:
            if r.error:
                continue
            rec = logged.get((r.instance, r.seed))
            if rec is None:
                r.error = "run.log 中无对应记录(可能写日志失败)"
                continue
            r.obj, r.ms, r.viol = rec.obj, rec.ms, rec.viol


def _is_at_least_as_good(obj: float, known: float, sense: str) -> bool:
    return obj >= known - VIOLATION_EPS if sense == "max" else obj <= known + VIOLATION_EPS


def score_of(relative_gap: float, mode: str = "practical") -> float:
    """由相对差距 r 计算得分 (t = 1)。

    ReadMe 写作 f = 1 - e^(-t*r), 但该式在 r=0(与最优持平) 时得 0 分, 明显与直觉相反,
    疑为笔误。脚本默认采用等价的常用形式 f = e^(-t*r) (持平得 1, 越差越接近 0),
    需要严格按 ReadMe 公式输出时用 --score-mode readme。
    """
    r = max(0.0, relative_gap)
    return (1.0 - math.exp(-r)) if mode == "readme" else math.exp(-r)


# --------------------------------------------------------------------------- 汇总


def summarize(results: Dict[str, InstanceResult], cfg: ProblemConfig, *,
              aborted_at: Optional[int], elapsed: float, meta: Dict,
              score_mode: str = "practical") -> Dict:
    """按 ReadMe 的评分思路计算每个算例与总得分(相对差距 r = |o-b|/b)。"""
    per_instance: List[Dict] = []
    total_score = 0.0
    total_ms = 0
    infeasible: List[str] = []
    not_tested: List[str] = []

    for name, res in results.items():
        inst = res.instance
        best = res.best_run(cfg.sense)
        row = {"level": inst.level, "instance": name, "runs": len(res.runs),
               "feasible_runs": sum(1 for r in res.runs if r.feasible),
               "known_best": inst.best, "found": None, "gap": None,
               "relative_gap": None, "score": 0.0, "avg_ms": None, "errors": []}

        if not res.runs:
            not_tested.append(name)
            row["errors"] = ["未测试(前序难度等级未达标, 与官方 testAll 一致提前终止)"]
        elif best is None:
            infeasible.append(name)
            row["errors"] = sorted({r.error for r in res.runs if r.error}) or ["无可行解"]
        else:
            b, o = inst.best, best.obj
            if abs(b) <= VIOLATION_EPS:  # ReadMe: b 为 0 时两者同时 +1 避免除零
                b, o = b + 1, o + 1
            gap = abs(o - b)
            r_gap = gap / abs(b)
            row.update(found=best.obj, gap=gap, relative_gap=r_gap,
                       score=score_of(r_gap, score_mode), avg_ms=best.ms)
            total_score += row["score"]
        row["avg_run_ms"] = sum(r.ms for r in res.runs) / len(res.runs) if res.runs else 0
        total_ms += best.ms if best is not None else 0
        per_instance.append(row)

    tested = len(per_instance) - len(not_tested)
    per_instance.sort(key=lambda r: (r["level"], r["instance"]))
    return {
        "meta": meta,
        "summary": {
            "instances": len(per_instance),
            "tested": tested,
            "solved_feasible": tested - len(infeasible),
            "infeasible": infeasible,
            "not_tested": not_tested,
            "score_mode": score_mode,
            "total_score": total_score,
            "max_total_score": float(tested),
            "total_time_ms": total_ms,
            "wall_time_s": round(elapsed, 2),
            "aborted_at_level": aborted_at,
        },
        "instances": per_instance,
    }


def print_report(report: Dict, cfg: ProblemConfig) -> None:
    rows = report["instances"]
    headers = ["level", "instance", "runs", "feasible", "found", "known", "gap", "score", "ms"]
    table: List[List[str]] = []
    for r in rows:
        found = "-" if r["found"] is None else fmt_num(r["found"])
        gap = "-" if r["gap"] is None else f"{r['gap']:.4g}"
        table.append([str(r["level"]), r["instance"], str(r["runs"]), str(r["feasible_runs"]),
                      found, fmt_num(r["known_best"]), gap, f"{r['score']:.4f}",
                      "-" if r["avg_ms"] is None else str(r["avg_ms"])])
    widths = [max(len(h), *(len(row[i]) for row in table)) if table else len(h)
              for i, h in enumerate(headers)]
    print("\n" + "  ".join(h.ljust(w) for h, w in zip(headers, widths)))
    print("  ".join("-" * w for w in widths))
    for row in table:
        print("  ".join(c.ljust(w) for c, w in zip(row, widths)))

    s = report["summary"]
    print(f"\n算例 {s['instances']} 个(已测 {s['tested']}), 求得可行解 {s['solved_feasible']} 个, "
          f"总得分 {s['total_score']:.4f} / {s['max_total_score']:.0f} "
          f"[公式 f=e^(-r), r=|o-b|/b; 可用 --score-mode readme 切换], "
          f"最优解耗时合计 {s['total_time_ms']} ms, 墙钟 {s['wall_time_s']} s")
    if s["infeasible"]:
        print("以下算例未得到可行解:")
        for name in s["infeasible"]:
            errs = next((r["errors"] for r in rows if r["instance"] == name), [])
            print(f"  - {name}: {'; '.join(errs)}")
    if s["aborted_at_level"] is not None:
        print(f"注意: 难度等级 {s['aborted_at_level']} 未达标, 后续等级未测试(官方判题同样会提前终止)")


def save_report(root: Path, problem: str, exe_name: str, report: Dict) -> None:
    out_dir = root / "Results" / problem
    out_dir.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    json_path = out_dir / f"{exe_name}-{stamp}.json"
    json_path.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    csv_path = out_dir / f"{exe_name}-{stamp}.csv"
    with csv_path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=["level", "instance", "runs", "feasible_runs",
                                               "known_best", "found", "gap", "relative_gap",
                                               "score", "avg_ms", "avg_run_ms", "errors"])
        writer.writeheader()
        for row in report["instances"]:
            writer.writerow({**row, "errors": "; ".join(row["errors"])})
    print(f"\n[report] 已保存 {rel(json_path, root)} 与 {rel(csv_path, root)}")


# --------------------------------------------------------------------------- 其他命令


def do_report(problem_dir: Path, cfg: ProblemConfig, root: Path, *, exe: Optional[str] = None,
              score_mode: str = "practical") -> Dict:
    exe_name = exe or cfg.exe
    lpath = log_path_of(problem_dir, exe_name)
    if not lpath.is_file():
        raise SystemExit(f"未找到日志 {rel(lpath, root)}, 请先执行 run")
    records = parse_log(lpath, cfg)

    results: Dict[str, InstanceResult] = {}
    for inst in load_baseline(problem_dir):
        results[inst.name] = InstanceResult(inst)
    for rec in records:
        if rec.instance in results:
            results[rec.instance].runs.append(rec)

    report = summarize(results, cfg, aborted_at=None, elapsed=0.0,
                       meta={"problem": problem_dir.name, "exe": exe_name,
                             "score_mode": score_mode,
                             "timestamp": time.strftime("%Y-%m-%d %H:%M:%S"), "source": str(lpath)},
                       score_mode=score_mode)
    save_report(root, problem_dir.name, exe_name, report)
    print_report(report, cfg)
    return report


def do_clean(problem_dir: Path, cfg: ProblemConfig, root: Path, *, exe: Optional[str] = None) -> None:
    exe_name = exe or cfg.exe
    targets = [problem_dir / f"{exe_name}.exe", problem_dir / "Submission" / exe_name]
    for t in targets:
        if t.is_dir():
            for f in t.glob("*"):
                f.unlink(missing_ok=True)
            t.rmdir()
            print(f"[clean] 已删除 {rel(t, root)}/")
        elif t.is_file():
            t.unlink()
            print(f"[clean] 已删除 {rel(t, root)}")


def do_list(root: Path) -> None:
    problems = discover_problems(root)
    if not problems:
        print("未发现任何问题 (需要 <问题>/Src 与 <问题>/Data/0.Baseline.txt)")
        return
    print(f"{'问题':<30}{'exe':<10}{'方向':<6}{'算例数':<8}{'时间上限(s)'}")
    print("-" * 70)
    for name, cfg in problems.items():
        try:
            insts = load_baseline(root / name)
        except OSError:
            continue
        total = sum(i.sec_timeout * i.repeat for i in insts)
        print(f"{name:<30}{cfg.exe:<10}{cfg.sense:<6}{len(insts):<8}{total}")


# --------------------------------------------------------------------------- CLI


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="NPBenchmark-SDK 本地批量测试脚本",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__)
    parser.add_argument("command", choices=["list", "build", "run", "bench", "report", "clean"])
    parser.add_argument("problem", nargs="?", help="问题名称, 如 MaxNumber")
    parser.add_argument("--root", default=str(SDK_ROOT), help="SDK 根目录 (默认脚本上级目录)")
    parser.add_argument("--exe", help="可执行文件名(不含扩展名), 默认取注册表配置")
    parser.add_argument("--cxx", help="C++ 编译器, 默认自动查找 g++/clang++")
    parser.add_argument("--std", help="C++ 标准, 默认 c++17")
    parser.add_argument("--flags", nargs=argparse.REMAINDER, default=[], help="额外的编译参数")
    parser.add_argument("--extra-src", action="append", default=[], help="额外参与编译的源码目录")
    parser.add_argument("--force", action="store_true", help="强制重新编译")
    parser.add_argument("--quiet", action="store_true", help="不打印编译输出")

    parser.add_argument("--repeat", type=int, help="覆盖每个算例的重复测试次数")
    parser.add_argument("--timeout", type=int, help="覆盖每个算例的求解时间上限(秒)")
    parser.add_argument("--seed", type=int, help="基准随机种子, 默认随机(会打印出来)")
    parser.add_argument("--filter", help="只测试名称匹配该正则的算例")
    parser.add_argument("--levels", help="只测试指定难度等级, 如 0,1")
    parser.add_argument("--jobs", type=int, default=1, help="并行运行的算例进程数(默认 1)")
    parser.add_argument("--no-gate", dest="gate", action="store_false", help="关闭难度等级达标门限(复现官方提前终止行为)")
    parser.add_argument("--keep-log", dest="fresh_log", action="store_false", help="保留旧 run.log(默认先备份并清空)")
    parser.add_argument("--score-mode", choices=["practical", "readme"], default="practical",
                        help="得分公式: practical 为 f=e^(-r)(默认), readme 为 ReadMe 字面的 f=1-e^(-r)")
    parser.add_argument("--dry-run", action="store_true", help="只打印将执行的命令")
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    if args.command == "list":
        do_list(root)
        return 0

    if not args.problem:
        raise SystemExit("请指定问题名称, 如: python tools/npbench.py build MaxNumber")
    problem_dir, cfg = resolve_problem(root, args.problem)

    if args.command in ("build", "bench"):
        do_build(problem_dir, cfg, root, exe=args.exe, extra_src=args.extra_src, cxx=args.cxx,
                 std=args.std, flags=args.flags, force=args.force, quiet=args.quiet)
    if args.command in ("run", "bench"):
        levels = [int(x) for x in args.levels.split(",")] if args.levels else None
        report = do_run(problem_dir, cfg, root, exe=args.exe, repeat=args.repeat,
                        timeout=args.timeout, seed=args.seed, pattern=args.filter,
                        levels=levels, jobs=args.jobs, gate=args.gate,
                        fresh_log=args.fresh_log, dry_run=args.dry_run,
                        score_mode=args.score_mode)
        if not args.dry_run and report["summary"]["infeasible"]:
            return 1
    if args.command == "report":
        do_report(problem_dir, cfg, root, exe=args.exe, score_mode=args.score_mode)
    if args.command == "clean":
        do_clean(problem_dir, cfg, root, exe=args.exe)
    return 0


class ThreadPool:
    """轻量线程池(workers==1 时退化为顺序执行, 便于调试)。"""

    def __init__(self, workers: int):
        self.workers = max(1, workers)

    def map(self, fn, items):
        if self.workers == 1:
            for it in items:
                yield fn(it)
            return
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(max_workers=self.workers) as pool:
            for res in pool.map(fn, items):
                yield res


def map_jobs(workers: int, fn, items):
    """按并行度执行任务并依次产出结果。"""
    return ThreadPool(workers).map(fn, items)


if __name__ == "__main__":
    sys.exit(main())
