"""全量评测入口（见 docs/testinfo.md）。

只做参数解析，流程在 ``eval_common.run_fulltest()`` 里：按 Data/0.Baseline.txt 完整扫描，
结果写入 Test/fulltest_YYMMDDHHMM/{report.md,data.csv}（report 会与上次全量评测对比）。

``--jobs K`` 会按预计耗时把算例切成 K 片，各用独立的 ``<exe>_wK.exe`` 副本与 run.log 并行执行，
最后合并成同一份报告（分片时 ``--gate`` 自动关闭）。

脚本本身是**前台阻塞**的；需要后台运行时由调用方挂后台，例如（PowerShell）::

    # 后台启动，输出重定向到日志，关闭终端/对话不影响
    Start-Process -FilePath python -ArgumentList 'tools\\run_fulltest.py' `
        -WorkingDirectory '<SDK 根目录>' -WindowStyle Hidden `
        -RedirectStandardOutput 'logs\\fulltest.log' -RedirectStandardError 'logs\\fulltest.err'

    # 查看进度
    Get-Content 'logs\\fulltest.log' -Tail 20

用法::

    python tools/run_fulltest.py                     # 完整扫描（baseline 次数与时限，约 46 h）
    python tools/run_fulltest.py --levels 0 --repeat 1 --timeout 2    # 冒烟
    python tools/run_fulltest.py --jobs 2 --seed 20261125
    python tools/run_fulltest.py --dry-run           # 只打印计划
"""

from __future__ import annotations

import argparse
from typing import List, Optional, Sequence

import eval_common as ec


def _parse_levels(text: str) -> Optional[List[int]]:
    levels = [int(x) for x in text.split(",") if x.strip()]
    return levels or None


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="PackUnequalCircleInSquare 全量评测（docs/testinfo.md）")
    parser.add_argument("--problem", default=ec.DEFAULT_PROBLEM, help="问题目录名")
    parser.add_argument("--exe", default=None, help="可执行文件名（不含扩展名），默认取注册表")
    parser.add_argument("--repeat", type=int, default=0,
                        help="每个算例的重复次数；0（默认）用 baseline 的值")
    parser.add_argument("--timeout", type=int, default=0,
                        help="统一覆盖时限（秒）；0（默认）用 baseline 的值")
    parser.add_argument("--jobs", type=int, default=1,
                        help="分片并行数（默认 1；>1 时按预计耗时切分，每片独立 exe 副本与 run.log）")
    parser.add_argument("--seed", type=int, default=0, help="基准种子；0 表示随机（会打印）")
    parser.add_argument("--gate", action="store_true",
                        help="开启官方门限（某等级未达标则跳过后续等级）；默认关闭做完整扫描")
    parser.add_argument("--levels", default="", help="只跑指定等级，如 0,1")
    parser.add_argument("--skip-build", action="store_true", help="跳过编译")
    parser.add_argument("--dry-run", action="store_true", help="只打印测试计划")
    args = parser.parse_args(argv)

    folder = ec.run_fulltest(problem=args.problem, exe=args.exe, repeat=args.repeat,
                             timeout=args.timeout, jobs=args.jobs, seed=args.seed,
                             gate=args.gate, levels=_parse_levels(args.levels),
                             skip_build=args.skip_build, dry_run=args.dry_run)
    return 0 if (folder is not None or args.dry_run) else 1


if __name__ == "__main__":
    raise SystemExit(main())
