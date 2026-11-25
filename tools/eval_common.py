"""Shared helpers for the evaluation scripts of this SDK copy.

`run_quicktest.py` (fast profile, foreground) and `run_fulltest.py` (complete baseline scan,
background) both build on the helpers below.  `npbench.py` remains the only component that
talks to the SDK: this module just adds

  * the instance grouping of the quick profile,
  * the two evaluation flows themselves (``run_quicktest`` / ``run_fulltest``) so that
    ``tools/run_quicktest.py`` and ``tools/run_fulltest.py`` stay thin argument parsers,
  * the ``Test/<kind>_YYMMDDHHMM/`` bundle (``report.md`` + ``data.csv``) required by
    ``docs/testinfo.md``,
  * the "compare with the previous test" logic used by both reports.

Both flows run in the foreground and block until finished.  Moving a run to the background is
left to the caller (see the launch commands in ``docs/testinfo.md``); this module never spawns
detached processes nor keeps state files.
"""

from __future__ import annotations

import csv
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Dict, List, Optional, Sequence

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
DEFAULT_PROBLEM = "PackUnequalCircleInSquare"
TEST_DIR = ROOT / "Test"

# quick / more profile grouping, see the tables in docs/testinfo.md
QUICK_GROUP_SIZES = {"small": (5, 6, 7), "medium": (50,), "large": (100,)}
MORE_GROUP_SIZES = {"small": (5, 6, 7, 8, 9, 10), "medium": (50, 60, 70),
                    "large": (90, 100)}

DATA_COLUMNS = ["level", "category", "instance", "runs", "feasible_runs",
                "known_best", "found", "gap", "relative_gap", "score", "avg_ms", "errors"]

KIND_TITLE = {"quicktest": "快速评测", "moretest": "更多评测", "fulltest": "全量评测"}


# --------------------------------------------------------------------------- npbench


def npbench():
    """Import the sibling ``npbench.py`` module (same directory)."""
    if str(TOOLS_DIR) not in sys.path:
        sys.path.insert(0, str(TOOLS_DIR))
    import npbench as nb  # noqa: WPS433 (deliberate late import)
    return nb


def resolve(problem: str):
    """Return ``(problem_dir, cfg, npbench_module)`` for ``problem``."""
    nb = npbench()
    problem_dir, cfg = nb.resolve_problem(ROOT, problem)
    return problem_dir, cfg, nb


# --------------------------------------------------------------------------- basics


def stamp_now() -> str:
    """``YYMMDDHHMM`` as required by docs/testinfo.md."""
    return time.strftime("%y%m%d%H%M")


def parse_instance_size(name: str) -> Optional[int]:
    """``"n52i.txt"`` -> 52, anything unparsable -> None."""
    if not (name.startswith("n") and name.endswith(".txt")):
        return None
    digits = ""
    for ch in name[1:-4]:
        if not ch.isdigit():
            break
        digits += ch
    return int(digits) if digits else None


def category_of(circle_num: Optional[int],
                groups: Optional[Dict[str, Sequence[int]]] = None) -> str:
    """Category of an instance size for one of the grouped profiles."""
    if circle_num is None:
        return ""
    for name, sizes in (groups or QUICK_GROUP_SIZES).items():
        if circle_num in sizes:
            return name
    return ""


def pattern_of(names: Sequence[str]) -> str:
    """Exact-match regex for a list of instance names."""
    return "^(" + "|".join(n.replace(".", r"\.") for n in names) + ")$"


# --------------------------------------------------------------------------- rows


def rows_from_report(report: Dict, category: str = "") -> List[Dict]:
    """Flatten the ``instances`` part of an npbench report into data.csv rows."""
    rows: List[Dict] = []
    for r in report.get("instances", []):
        rows.append({
            "level": r["level"],
            "category": category,
            "instance": r["instance"],
            "runs": r["runs"],
            "feasible_runs": r["feasible_runs"],
            "known_best": r["known_best"],
            "found": r["found"],
            "gap": r["gap"],
            "relative_gap": r["relative_gap"],
            "score": r["score"],
            "avg_ms": r["avg_ms"],
            "errors": "; ".join(r.get("errors") or []),
        })
    return rows


def num(x) -> Optional[float]:
    """Tolerant float conversion (values may come from a CSV as strings)."""
    try:
        if x is None or x == "" or x == "-":
            return None
        return float(x)
    except (TypeError, ValueError):
        return None


def summarize_rows(rows: Sequence[Dict]) -> Dict:
    feasible = [r for r in rows if num(r.get("found")) is not None]
    gaps = [num(r.get("relative_gap")) for r in feasible]
    gaps = [g for g in gaps if g is not None]
    return {
        "instances": len(rows),
        "feasible": len(feasible),
        "mean_gap": (sum(gaps) / len(gaps)) if gaps else None,
        "worst_gap": max(gaps) if gaps else None,
        "score": sum(num(r.get("score")) or 0.0 for r in feasible),
        "ms": sum(int(num(r.get("avg_ms")) or 0) for r in feasible),
    }


def sort_rows(rows: Sequence[Dict]) -> List[Dict]:
    return sorted(rows, key=lambda r: (int(num(r.get("level")) or 0),
                                       parse_instance_size(r.get("instance", "")) or 0,
                                       r.get("instance", "")))


# --------------------------------------------------------------------------- bundle


def write_bundle(kind: str, stamp: str, rows: Sequence[Dict], report_md: str) -> Path:
    """Create ``Test/<kind>_<stamp>/`` holding exactly ``report.md`` and ``data.csv``."""
    folder = TEST_DIR / f"{kind}_{stamp}"
    folder.mkdir(parents=True, exist_ok=True)
    with (folder / "data.csv").open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=DATA_COLUMNS, extrasaction="ignore")
        writer.writeheader()
        for row in sort_rows(rows):
            writer.writerow({k: ("" if row.get(k) is None else row.get(k)) for k in DATA_COLUMNS})
    (folder / "report.md").write_text(report_md, encoding="utf-8")
    return folder


def load_previous(kind: str, current_stamp: str = "") -> Optional[Dict]:
    """Newest previous ``Test/<kind>_*/data.csv`` (excluding the current stamp)."""
    if not TEST_DIR.is_dir():
        return None
    folders = sorted(d for d in TEST_DIR.iterdir()
                     if d.is_dir() and d.name.startswith(kind + "_")
                     and (d / "data.csv").is_file()
                     and d.name != f"{kind}_{current_stamp}")
    if not folders:
        return None
    folder = folders[-1]
    with (folder / "data.csv").open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    return {"folder": folder, "rows": rows}


# --------------------------------------------------------------------------- compare


def compare_rows(current: Sequence[Dict], previous: Sequence[Dict]) -> Dict:
    """Compare ``relative_gap`` of the current run against a previous one."""
    prev = {r["instance"]: r for r in previous}
    details: List[Dict] = []
    improved = worsened = same = 0
    for row in current:
        old = prev.get(row.get("instance", ""))
        if old is None:
            continue
        g_now, g_old = num(row.get("relative_gap")), num(old.get("relative_gap"))
        if g_now is None or g_old is None:
            continue
        delta = g_now - g_old
        if delta < -1e-12:
            improved += 1
        elif delta > 1e-12:
            worsened += 1
        else:
            same += 1
        details.append({"instance": row["instance"], "prev_gap": g_old,
                        "gap": g_now, "delta": delta})
    details.sort(key=lambda d: d["delta"])
    return {"improved": improved, "worsened": worsened, "same": same,
            "details": details, "count": len(details)}


# --------------------------------------------------------------------------- report


def _f(x, digits: int = 8) -> str:
    v = num(x)
    return "-" if v is None else f"{v:.{digits}g}"


def _score(x) -> str:
    v = num(x)
    return "-" if v is None else f"{v:.4f}"


def _pct(x) -> str:
    v = num(x)
    return "-" if v is None else f"{100.0 * v:.2f}%"


def _delta_pct(x) -> str:
    v = num(x)
    if v is None:
        return "-"
    return f"{100.0 * v:+.2f}pp"


def render_report(kind: str, stamp: str, meta: Dict, rows: Sequence[Dict],
                  previous: Optional[Dict], group_field: str = "category") -> str:
    """Markdown report: totals, per-group totals, per-instance table, comparison."""
    title = KIND_TITLE.get(kind, kind)
    total = summarize_rows(rows)
    sorted_rows = sort_rows(rows)
    out: List[str] = []

    out.append(f"# {title}报告 — `{kind}_{stamp}`")
    out.append("")
    out.append("## 1. 测试信息")
    out.append("")
    out.append("| 项 | 值 |")
    out.append("| --- | --- |")
    for key, value in meta.items():
        out.append(f"| {key} | {value} |")
    out.append("")

    out.append("## 2. 总体结果")
    out.append("")
    out.append("| 算例数 | 可行数 | 平均相对差距 | 最差相对差距 | 总得分 | 最优解耗时合计 |")
    out.append("| --- | --- | --- | --- | --- | --- |")
    out.append(f"| {total['instances']} | {total['feasible']} | {_pct(total['mean_gap'])} | "
               f"{_pct(total['worst_gap'])} | {total['score']:.2f} / {total['instances']} | "
               f"{total['ms']} ms |")
    out.append("")

    # per group
    group_name = "分类" if group_field == "category" else "难度等级"
    out.append(f"## 3. 按{group_name}汇总")
    out.append("")
    out.append(f"| {group_name} | 算例数 | 可行数 | 平均相对差距 | 最差相对差距 | 总得分 |")
    out.append("| --- | --- | --- | --- | --- | --- |")
    keys: List[str] = []
    for row in sorted_rows:
        key = str(row.get(group_field, "") or row.get("level", ""))
        if key not in keys:
            keys.append(key)
    for key in keys:
        sub = [r for r in sorted_rows if str(r.get(group_field, "") or r.get("level", "")) == key]
        s = summarize_rows(sub)
        out.append(f"| {key} | {s['instances']} | {s['feasible']} | {_pct(s['mean_gap'])} | "
                   f"{_pct(s['worst_gap'])} | {s['score']:.2f} / {s['instances']} |")
    out.append("")

    # per instance
    out.append("## 4. 算例明细")
    out.append("")
    out.append("| 等级 | 分类 | 算例 | 次数 | 可行 | 已知最优 | 本次求得 | 相对差距 | 得分 | 用时(ms) | 备注 |")
    out.append("| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |")
    for row in sorted_rows:
        found = _f(row.get("found"))
        if num(row.get("found")) is None:
            found = "**不可行**"
        note = row.get("errors") or ""
        out.append(f"| {row.get('level')} | {row.get('category') or '-'} | {row.get('instance')} | "
                   f"{row.get('runs')} | {row.get('feasible_runs')} | {_f(row.get('known_best'))} | "
                   f"{found} | {_pct(row.get('relative_gap'))} | {_score(row.get('score'))} | "
                   f"{row.get('avg_ms') if row.get('avg_ms') is not None else '-'} | {note} |")
    out.append("")

    # comparison
    out.append("## 5. 与上次测试的对比")
    out.append("")
    if previous is None:
        out.append("首次测试（`Test/` 下没有同类历史记录），无对比数据。")
        out.append("")
    else:
        cmp = compare_rows(rows, previous["rows"])
        prev_sum = summarize_rows(previous["rows"])
        out.append(f"对比基准：`{previous['folder'].name}/data.csv`（共 {prev_sum['instances']} 个算例）。")
        out.append("")
        out.append("| 指标 | 上次 | 本次 | 变化 |")
        out.append("| --- | --- | --- | --- |")
        out.append(f"| 平均相对差距 | {_pct(prev_sum['mean_gap'])} | {_pct(total['mean_gap'])} | "
                   f"{_delta_pct((num(total['mean_gap']) or 0) - (num(prev_sum['mean_gap']) or 0))} |")
        out.append(f"| 最差相对差距 | {_pct(prev_sum['worst_gap'])} | {_pct(total['worst_gap'])} | "
                   f"{_delta_pct((num(total['worst_gap']) or 0) - (num(prev_sum['worst_gap']) or 0))} |")
        out.append(f"| 总得分 | {prev_sum['score']:.2f} | {total['score']:.2f} | "
                   f"{total['score'] - prev_sum['score']:+.2f} |")
        out.append(f"| 可行数 | {prev_sum['feasible']} | {total['feasible']} | "
                   f"{total['feasible'] - prev_sum['feasible']:+d} |")
        out.append("")
        if cmp["count"] == 0:
            out.append("两次测试没有共同算例，无法逐例比较。")
            out.append("")
        else:
            out.append(f"逐例比较（{cmp['count']} 例）：变好 **{cmp['improved']}**，变差 "
                       f"**{cmp['worsened']}**，持平 {cmp['same']}。")
            out.append("")
            limit = None if len(cmp["details"]) <= 60 else 15
            if limit is None:
                shown = cmp["details"]
            else:
                shown = cmp["details"][:limit] + cmp["details"][-limit:]
            out.append("| 算例 | 上次相对差距 | 本次相对差距 | 变化 |")
            out.append("| --- | --- | --- | --- |")
            for d in shown:
                out.append(f"| {d['instance']} | {_pct(d['prev_gap'])} | {_pct(d['gap'])} | "
                           f"{_delta_pct(d['delta'])} |")
            if limit is not None:
                out.append("")
                out.append(f"（共 {len(cmp['details'])} 例，仅显示改善最多与变差最多的各 {limit} 例，"
                           f"完整数据见 `data.csv`。）")
            out.append("")

    problems = [r for r in sorted_rows if num(r.get("found")) is None]
    if problems:
        out.append("## 6. 异常算例")
        out.append("")
        for row in problems:
            reason = row.get("errors") or "无可行解 / 未测试"
            out.append(f"- `{row.get('instance')}`：{reason}")
        out.append("")

    return "\n".join(out)


# --------------------------------------------------------------------------- run flows

QUICK_CATEGORIES = list(QUICK_GROUP_SIZES)
MORE_CATEGORIES = list(MORE_GROUP_SIZES)


def _build(problem_dir, cfg, nb, skip_build: bool, dry_run: bool) -> None:
    if skip_build or dry_run:
        return
    print("\n== 编译 ==")
    nb.do_build(problem_dir, cfg, ROOT, force=True)


def _summary_line(total: Dict) -> str:
    return (f"算例 {total['instances']} 个, 可行 {total['feasible']} 个, "
            f"平均相对差距 {_pct(total['mean_gap'])}, 最差 {_pct(total['worst_gap'])}, "
            f"总得分 {total['score']:.2f} / {total['instances']}")


def _finish(kind: str, stamp: str, meta: Dict, rows: Sequence[Dict],
            group_field: str) -> Path:
    """Render the report, write ``Test/<kind>_<stamp>/`` and print the summary."""
    previous = load_previous(kind, stamp)
    report_md = render_report(kind, stamp, meta, rows, previous, group_field=group_field)
    folder = write_bundle(kind, stamp, rows, report_md)

    total = summarize_rows(rows)
    print("\n== 汇总 ==")
    print("  " + _summary_line(total))
    if previous is None:
        print(f"  首次{KIND_TITLE.get(kind, kind)}，无历史对比")
    else:
        cmp = compare_rows(rows, previous["rows"])
        print(f"  对比 {previous['folder'].name}: 变好 {cmp['improved']}, "
              f"变差 {cmp['worsened']}, 持平 {cmp['same']}")
    print(f"  报告: {folder / 'report.md'}")
    print(f"  数据: {folder / 'data.csv'}")
    return folder


def _run_grouped(kind: str, group_sizes: Dict[str, Sequence[int]], problem: str,
                 categories: Sequence[str], repeat: int, timeout: int, seed: int,
                 skip_build: bool, dry_run: bool) -> Optional[Path]:
    """Shared flow of the grouped profiles (quicktest / moretest)."""
    problem_dir, cfg, nb = resolve(problem)
    instances = nb.load_baseline(problem_dir)

    unknown = [c for c in categories if c not in group_sizes]
    if unknown:
        raise SystemExit(f"未知分类: {', '.join(unknown)}（可选 {'/'.join(group_sizes)}）")

    by_name = {i.name: i for i in instances}
    groups = []
    for category in categories:
        names = [i.name for i in instances
                 if category_of(parse_instance_size(i.name), group_sizes) == category]
        if not names:
            print(f"[warn] 分类 {category} 在 baseline 中没有算例，跳过")
            continue
        groups.append((category, names))
    if not groups:
        raise SystemExit("没有可测试的算例（检查 --categories 与 Data/0.Baseline.txt）")

    title = KIND_TITLE.get(kind, kind)
    print(f"== {title}: {problem_dir.name} (exe={cfg.exe}.exe) ==")
    plan_sec = 0
    solves = 0
    for category, names in groups:
        secs = 0
        for name in names:
            inst = by_name[name]
            reps = repeat if repeat > 0 else inst.repeat
            solves += reps
            secs += (timeout if timeout > 0 else inst.sec_timeout) * reps
        plan_sec += secs
        print(f"  {category:<6} {len(names):>2} 个算例 {secs:>6}s  {', '.join(names)}")
    print(f"  共 {solves} 次求解, 总时限 {plan_sec} s ({plan_sec / 60.0:.1f} min)")

    if dry_run:
        print("[dry-run] 未执行求解")
        return None

    _build(problem_dir, cfg, nb, skip_build, dry_run)

    stamp = stamp_now()
    rows: List[Dict] = []
    started = time.time()
    for category, names in groups:
        print(f"\n== {category}: {len(names)} 个算例 ==")
        report = nb.do_run(problem_dir, cfg, ROOT,
                           repeat=(repeat if repeat > 0 else None),
                           timeout=(timeout if timeout > 0 else None),
                           seed=(seed if seed > 0 else None),
                           pattern=pattern_of(names),
                           gate=False, jobs=1)
        rows.extend(rows_from_report(report, category))
    elapsed = time.time() - started

    plan = " / ".join(",".join(str(n) for n in group_sizes[c])
                      for c in group_sizes if c in categories)
    meta = {
        "问题": problem_dir.name,
        "可执行文件": f"{cfg.exe}.exe",
        "测试类型": f"{title}（前台运行）",
        "算例": f"baseline 中 n={plan} 的算例",
        "总计": f"{solves} 次求解，时限合计 {plan_sec} s（{plan_sec / 60.0:.1f} min）",
        "时限": "各算例 baseline 时限" if timeout <= 0 else f"统一覆盖 {timeout} s",
        "重复次数": str(repeat) if repeat > 0 else "baseline 重复次数",
        "基准种子": str(seed) if seed > 0 else "随机（每个分组独立，已打印）",
        "目标方向": cfg.sense,
        "墙钟": f"{elapsed:.1f} s",
        "生成时间": time.strftime("%Y-%m-%d %H:%M:%S"),
    }
    return _finish(kind, stamp, meta, rows, "category")


def run_quicktest(problem: str = DEFAULT_PROBLEM,
                  categories: Sequence[str] = QUICK_CATEGORIES,
                  repeat: int = 1, timeout: int = 0, seed: int = 0,
                  skip_build: bool = False, dry_run: bool = False) -> Optional[Path]:
    """快速评测（n=5,6,7 / 50 / 100），返回 ``Test/quicktest_*`` 目录。

    ``repeat``/``timeout`` 为 0 时使用 ``Data/0.Baseline.txt`` 中的值。
    """
    return _run_grouped("quicktest", QUICK_GROUP_SIZES, problem, categories, repeat, timeout,
                        seed, skip_build, dry_run)


def run_moretest(problem: str = DEFAULT_PROBLEM,
                 categories: Sequence[str] = MORE_CATEGORIES,
                 repeat: int = 1, timeout: int = 0, seed: int = 0,
                 skip_build: bool = False, dry_run: bool = False) -> Optional[Path]:
    """更多评测（n=5..10 / 50,60,70 / 90,100），返回 ``Test/moretest_*`` 目录。"""
    return _run_grouped("moretest", MORE_GROUP_SIZES, problem, categories, repeat, timeout,
                        seed, skip_build, dry_run)


def _split_instances(instances: Sequence, parts: int, repeat: int):
    """LPT bin packing by planned solve time; returns ``(buckets, loads)``."""
    def cost(inst) -> int:
        reps = repeat if repeat > 0 else inst.repeat
        return reps * inst.sec_timeout

    buckets: List[List] = [[] for _ in range(parts)]
    loads = [0] * parts
    for inst in sorted(instances, key=lambda i: -cost(i)):
        target = loads.index(min(loads))
        buckets[target].append(inst)
        loads[target] += cost(inst)
    return buckets, loads


def _run_sharded(problem_dir, cfg, nb, buckets: Sequence[Sequence], exe_name: str,
                 repeat: int, timeout: int, seed: int):
    """Run every bucket as an independent npbench run on its own exe copy.

    Using ``<exe>_w{k}.exe`` gives every shard its own ``Submission/<exe>_w{k>/run.log``,
    so the concurrent solver processes never interleave writes to one log file.
    """
    workers = len(buckets)
    source = problem_dir / f"{exe_name}.exe"
    if not source.is_file():
        raise SystemExit(f"未找到 {source}, 请先执行 build")

    def run_bucket(k: int):
        target = problem_dir / f"{exe_name}_w{k}.exe"
        shutil.copy2(str(source), str(target))
        # 模板 tester 直接以追加方式写 Submission/<exe>/run.log，不会自建目录。
        (problem_dir / "Submission" / f"{exe_name}_w{k}").mkdir(parents=True, exist_ok=True)
        names = [i.name for i in buckets[k]]
        print(f"[shard w{k}] {len(names)} 个算例 -> {target.name}")
        return nb.do_run(problem_dir, cfg, ROOT,
                         exe=f"{exe_name}_w{k}",
                         repeat=(repeat if repeat > 0 else None),
                         timeout=(timeout if timeout > 0 else None),
                         seed=(seed if seed > 0 else None),
                         pattern=pattern_of(names),
                         jobs=1, gate=False)

    rows: List[Dict] = []
    info: List[str] = []
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futures = {pool.submit(run_bucket, k): k for k in range(workers)}
        for future in as_completed(futures):
            k = futures[future]
            report = future.result()
            shard_rows = rows_from_report(report, "")
            rows.extend(shard_rows)
            feasible = sum(1 for r in shard_rows if num(r.get("found")) is not None)
            score = sum(num(r.get("score")) or 0.0 for r in shard_rows)
            info.append(f"w{k}: {len(shard_rows)} 例, 可行 {feasible}, 得分 {score:.2f}")
    info.sort()

    print("\n== 分片结果 ==")
    for line in info:
        print("  " + line)
    return rows, "; ".join(info)


def run_fulltest(problem: str = DEFAULT_PROBLEM, exe: Optional[str] = None,
                 repeat: int = 0, timeout: int = 0, jobs: int = 1, seed: int = 0,
                 gate: bool = False, levels: Optional[Sequence[int]] = None,
                 skip_build: bool = False, dry_run: bool = False) -> Optional[Path]:
    """全量评测：扫描完整 baseline，返回 ``Test/fulltest_*`` 目录。

    本函数是前台阻塞的；需要后台运行时请按 ``docs/testinfo.md`` 在调用处挂后台。
    ``repeat``/``timeout`` 为 0 时使用 baseline 中的值，``gate=False`` 表示完整扫描。

    ``jobs > 1`` 时按预计耗时把算例分成 ``jobs`` 片，每片用独立的 exe 副本
    (``<exe>_w0.exe``、``<exe>_w1.exe`` ...)，各写各的 run.log 后再合并；
    分片时 ``--gate`` 会被自动关闭（等级门限需要全局统计）。
    """
    problem_dir, cfg, nb = resolve(problem)
    instances = nb.load_baseline(problem_dir)
    exe_name = exe or cfg.exe

    selected = list(instances)
    if levels:
        wanted = set(levels)
        selected = [i for i in instances if i.level in wanted]
        if not selected:
            raise SystemExit(f"--levels {list(levels)} 没有匹配的算例")

    solves = 0
    plan_sec = 0
    for inst in selected:
        reps = repeat if repeat > 0 else inst.repeat
        solves += reps
        plan_sec += (timeout if timeout > 0 else inst.sec_timeout) * reps

    workers = max(1, min(jobs, len(selected)))
    buckets: Optional[List[List]] = None
    loads: Optional[List[int]] = None
    if workers > 1:
        buckets, loads = _split_instances(selected, workers, repeat)

    print(f"== 全量评测: {problem_dir.name} (exe={exe_name}.exe) ==")
    print(f"  算例 {len(selected)} 个, 求解 {solves} 次, "
          f"门限 {'开（未达标提前终止）' if (gate and workers == 1) else '关（完整扫描）'}"
          + (f", 等级 {list(levels)}" if levels else ""))
    if workers > 1:
        print("  分片并行: " + ", ".join(
            f"w{k}({len(buckets[k])} 例/{loads[k]} s)" for k in range(workers)))
        print(f"  预计墙钟 {plan_sec} s ({plan_sec / 3600.0:.1f} h), "
              f"{workers} 路并行约 {plan_sec / workers / 3600.0:.1f} h")
        if gate:
            print("  [warn] 分片并行时等级门限会失真，已自动关闭 --gate")
    else:
        print(f"  预计墙钟 {plan_sec} s ({plan_sec / 3600.0:.1f} h)")
    print("  脚本为前台阻塞运行；后台方式见 docs/testinfo.md（由调用方挂后台）")

    if dry_run:
        print("[dry-run] 未执行求解")
        return None

    _build(problem_dir, cfg, nb, skip_build, dry_run)

    stamp = stamp_now()
    started = time.time()
    if workers > 1:
        rows, shard_info = _run_sharded(problem_dir, cfg, nb, buckets, exe_name,
                                        repeat, timeout, seed)
        gate = False  # 分片后无法做全局等级门限统计
        aborted = None
    else:
        report = nb.do_run(problem_dir, cfg, ROOT, exe=exe,
                           repeat=(repeat if repeat > 0 else None),
                           timeout=(timeout if timeout > 0 else None),
                           seed=(seed if seed > 0 else None),
                           levels=levels, jobs=1, gate=gate)
        rows = rows_from_report(report, "")
        aborted = report.get("summary", {}).get("aborted_at_level")
        shard_info = "-"
    elapsed = time.time() - started

    meta = {
        "问题": problem_dir.name,
        "可执行文件": f"{exe_name}.exe"
                      + (f"（副本 {exe_name}_w0..w{workers - 1}）" if workers > 1 else ""),
        "测试类型": "全量评测（前台运行）",
        "算例": f"baseline 全量 {len(selected)} 个"
                + (f"，等级 {list(levels)}" if levels else ""),
        "总计": f"{solves} 次求解，时限合计 {plan_sec} s（{plan_sec / 3600.0:.2f} h）",
        "时限": "各算例 baseline 时限" if timeout <= 0 else f"统一覆盖 {timeout} s",
        "重复次数": str(repeat) if repeat > 0 else "baseline 重复次数",
        "并行": f"{workers} 片（exe 副本，日志隔离）" if workers > 1 else "单进程",
        "分片": shard_info,
        "基准种子": str(seed) if seed > 0 else "随机（已打印）",
        "门限": "开" if gate else "关（完整扫描）",
        "目标方向": cfg.sense,
        "提前终止等级": "-" if aborted is None else str(aborted),
        "墙钟": f"{elapsed:.1f} s",
        "生成时间": time.strftime("%Y-%m-%d %H:%M:%S"),
    }
    return _finish("fulltest", stamp, meta, rows, "level")
