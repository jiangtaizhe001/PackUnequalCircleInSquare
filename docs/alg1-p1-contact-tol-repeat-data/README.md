# alg1 P1 接触阈值补充实验：原始数据归档

本目录归档 2026-12-20 执行的
[alg1-p1-contact-tol-repeat-plan.md](../alg1-p1-contact-tol-repeat-plan.md) 标定与同面板复筛产物。
复筛未达到晋级条件，基准时限正式验证与小规模回归未执行。结果与结论见
[alg1-p1-contact-tol-repeat-results.md](../alg1-p1-contact-tol-repeat-results.md)。

## 参数与种子

- 编译器 `g++ 13.2.0`，参数 `-std=c++17 -O2 -pipe`，全程 `--jobs 3`。
- 代码来源 SHA256：`a41f6fd166b65fdd14795fd4dcc08cc5f2dd96b26598fa5eb1778f83bdaf98a4`。
- 冻结种子表 `seeds.json`：
  - 标定：主种子 `37192811` → `653278721..653278725`；
  - 复筛：主种子 `37192812` → `654278724..654278728`；`37192813` → `655278727..655278731`；
  - 正式验证/回归种子表也已冻结但未使用。
- 标定：8 实例 × F/A × 5 种子 × 5 轮 = 400 次，25 秒，墙钟 3,389.49 s。
- 复筛：18 实例 × F/A/R × 5 种子 × 2 组 × 2 轮 = 1,080 次，25 秒，两组墙钟 4,505.73 s / 4,506.31 s。
- 全部运行退出 0、可行、无缺失日志。

## 目录内容

- `scripts/`
  - `repeat_runner.py`：复跑运行器（每轮独立 exe/日志、打乱顺序、结构化 `runs.csv`）；
  - `analyze_calibration.py`：同种子重复性、方差分解、五次取优重复性分析；
  - `analyze_screening_repeat.py`：同面板复筛分析、按圆数整簇 bootstrap、晋级判定；
  - `repeat_pipeline.py`：标定完成后自动计算复筛轮数并运行复筛的流水线；
  - `calibration_spec.json`、`screening_screen1_spec.json`、`screening_screen2_spec.json`、`screening_rounds.json`。
- `calibration/37192811/`：`runs.csv`、`experiment.json`、`round_1..round_5/`（任务清单、逐次 progress、各配置原始 `run.log`、轮次 meta），`analysis/`（`noise-summary.csv`、`same-seed-detail.csv`、`paired-AF-by-seed.csv`、`best5-by-group-and-round.csv`、`comparison.csv`、`calibration.json`）。
- `screening/37192812/`、`screening/37192813/`：同结构的两组复筛原始记录。
- `screening/analysis/`：`best5-by-group-and-round.csv`、`comparison.csv`、`screening.json`。
- 顶层汇总：`noise-summary.csv`、`best5-by-group-and-round.csv`、`comparison.csv`、`runs.csv`（1,480 条）、`validation.csv`。
- `pipeline.log`、`calibration_runner.log`、`pipeline_done.json`：执行日志与最终判定。
