"""更多的评测入口（见 docs/testinfo.md）。

只做参数解析，流程在 ``eval_common.run_moretest()`` 里：

    小数据 5 <= n <= 10 / 中等数据 n=50,60,70 / 大规模数据 n=90,100，
    时限与重复次数默认取 Data/0.Baseline.txt，
    结果写入 Test/moretest_YYMMDDHHMM/{report.md,data.csv}（report 会与上次更多评测对比）。

用法::

    python tools/run_moretest.py                        # 全部分类（约 43 min）
    python tools/run_moretest.py --categories medium      # 只跑中等数据
    python tools/run_moretest.py --timeout 2              # 冒烟：统一覆盖 2 s
    python tools/run_moretest.py --repeat 3 --seed 20261125
    python tools/run_moretest.py --dry-run                # 只打印计划
"""

from __future__ import annotations

import argparse
from typing import Optional, Sequence

import eval_common as ec


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="PackUnequalCircleInSquare 更多的评测（docs/testinfo.md）")
    parser.add_argument("--problem", default=ec.DEFAULT_PROBLEM, help="问题目录名")
    parser.add_argument("--categories", default="all",
                        help="all 或 small/medium/large 的逗号组合（默认 all）")
    parser.add_argument("--repeat", type=int, default=1,
                        help="每个算例的重复次数（默认 1；0 表示用 baseline 的值）")
    parser.add_argument("--timeout", type=int, default=0,
                        help="统一覆盖时限（秒）；0 表示用 baseline 时限")
    parser.add_argument("--seed", type=int, default=0,
                        help="基准种子；0 表示随机（会打印）")
    parser.add_argument("--skip-build", action="store_true", help="跳过编译")
    parser.add_argument("--dry-run", action="store_true", help="只打印测试计划")
    args = parser.parse_args(argv)

    if args.categories.strip().lower() == "all":
        categories = list(ec.MORE_CATEGORIES)
    else:
        categories = [c.strip().lower() for c in args.categories.split(",") if c.strip()]

    folder = ec.run_moretest(problem=args.problem, categories=categories,
                             repeat=args.repeat, timeout=args.timeout, seed=args.seed,
                             skip_build=args.skip_build, dry_run=args.dry_run)
    return 0 if (folder is not None or args.dry_run) else 1


if __name__ == "__main__":
    raise SystemExit(main())
