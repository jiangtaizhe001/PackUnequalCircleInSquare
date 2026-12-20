# alg1 P1 按圆数开关与相对上限扫描：原始数据归档

本目录归档 2026-12-19 至 2026-12-20 执行的
[alg1-p1-contact-tol-size-plan.md](../alg1-p1-contact-tol-size-plan.md) 实验产物与脚本。
实验在阶段 2 触发计划的停止规则（候选未能同时改善 F 和 A），因此阶段 3/4 未执行。
结果与结论见 [alg1-p1-contact-tol-size-results.md](../alg1-p1-contact-tol-size-results.md)。

## 实验参数

- 编译器：`g++ 13.2.0`，参数 `-std=c++17 -O2 -pipe`。
- 并行度：全部使用 `--jobs 3`。
- 代码来源 SHA256：`a41f6fd166b65fdd14795fd4dcc08cc5f2dd96b26598fa5eb1778f83bdaf98a4`
  （`PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp`，含新增实验接口）。
- 阶段 1：主种子 `37192742`，派生种子 `584278514..584278518`，20 实例 × 8 配置 × 5 次 = 800 次，25 秒时限。
- 阶段 2：主种子 `37192743`，派生种子 `585278517..585278521`，18 实例 × 3 配置 × 5 次 = 270 次，25 秒时限。
- 日志新增 `overlapLen` 列：格式为 `实例 种子 目标值 ms circleNumDiff overlapLen`。

## 目录

- `scripts/`
  - `run_stage0.py`：补采快照并编译/运行回放工具；
  - `size_sweep.cpp`：阶段 0 参数校验、回放与逻辑检查工具；
  - `run_stage.py`：参数变体编译与阶段运行器（支持 `--jobs 3`，按轮次交错配置）；
  - `analyze_screening.py`：阶段 1/2 规则拼接与筛选分析；
  - `make_next_spec.py`：阶段 2/3/4 spec 生成（阶段 3/4 本次未执行）；
  - `analyze_validation.py`：阶段 3/4 分析（本次未执行）；
  - `run_pipeline.py`：阶段 1 完成后自动衔接后续阶段；
  - `stage1_spec.json`、`stage2_spec.json`：实际执行的两阶段配置。
- `stage0/`：`replay.csv`（6,640 行回放结果）、`snapshots_summary.json`、`snapshots/`（10 个补采布局共 273 个快照）。
- `stage1/37192742/`：`F,A,A2,R001,R002,R004,R008,R016` 各 `run.log`，以及 `experiment.json`、`summary.json`、`screening.json`。
- `stage2/37192743/`：`F,A,R24k008` 各 `run.log`，以及 `experiment.json`、`summary.json`、`screening.json`。
- `policy-ranking.csv`、`per-instance.csv`、`validation.csv`：阶段 1 规则排序、阶段 2 逐实例结果、阶段 3/4 未执行记录。
- `pipeline.log`、`pipeline_done.json`：流水线执行日志与停止点记录。
