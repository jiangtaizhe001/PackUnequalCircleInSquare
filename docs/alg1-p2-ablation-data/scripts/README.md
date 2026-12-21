# P2 消融实验脚本

对应计划：[alg1-p2-ablation-plan.md](../../alg1-p2-ablation-plan.md)。

## 脚本

| 文件 | 作用 |
| --- | --- |
| `run_stage0.py` | 生成带计数器的求解器副本，编译并运行 `probe_p2.cpp`；输出到 `Results/p2-ablation/stage0/` |
| `probe_p2.cpp` | HZ 线搜索、邻接表维护、RSA/随机装填三个离线探针 |
| `run_stage.py` | 从同一源码构建变体（只改 `common::Params` 中的 P2 参数），按指定 spec 运行一个阶段，保存日志/元数据/完整性检查 |
| `analyze_stage.py` | 解析一个阶段目录的日志，输出 `analysis/summary.csv`、`per_instance.csv`、配对表、bootstrap 95% CI |
| `run_pipeline.py` | 顺序执行 stage0/多个 stage spec 并可选分析 |
| `run_all_stages.py` | 端到端依次执行 stage0 → stage1 → stage2 → stage3（自动分析并选择进入 stage2 的第三变体） |
| `run_all_stages.bat` | Windows 一键入口：调用 `run_all_stages.py --jobs 3 --fresh` |
| `stage1_spec.json` | 阶段 1 筛选面板（14 实例 ×5 种子×5 变体，seed `20261224`） |
| `stage_validation_spec.json` | 独立验证面板（完整 L1 18 实例 ×5 种子×`V0/V_FULL/V_NM`，seed `20261222`） |

## 运行方式

### 一键依次执行所有阶段（重新开始）

```powershell
docs\alg1-p2-ablation-data\scripts\run_all_stages.bat
# 等价于：
python -u docs/alg1-p2-ablation-data/scripts/run_all_stages.py --jobs 3 --fresh
```

`--fresh` 只清理本次实验的 `Results/p2-ablation/`、`pucs_p2var_*.exe` 以及本实验的 stage
可执行文件/Submission 日志目录，不影响其他归档。脚本内部会：

1. 运行阶段 0 探针；
2. 运行阶段 1 筛选并分析，按 `V_X - V0` 的平均相对差距改善最大者自动选择第三变体；
3. 生成并运行阶段 2（完整 level 1，10 种子，`V0 / V_FULL / 选中变体`）并分析；
4. 依次运行阶段 3 的四个子面板：`stage3_l0`、`stage3_boundary`、`stage3_tail`、
   `stage3_baseline`（复用同一变体集合，各自分析）；
5. 写出 `Results/p2-ablation/final_summary.json`。

阶段 2 可用 `--stage2-candidate V_HZ|V_NM|V_RSA` 手动覆盖自动选择。

### 单独运行某个阶段

```powershell
# 阶段 0
python docs/alg1-p2-ablation-data/scripts/run_stage0.py

# 阶段 1（jobs=3）
python docs/alg1-p2-ablation-data/scripts/run_stage.py `
  --spec docs/alg1-p2-ablation-data/scripts/stage1_spec.json --jobs 3

# 分析
python docs/alg1-p2-ablation-data/scripts/analyze_stage.py `
  --stage-root Results/p2-ablation/stage1/20261224 --reference V0
```

运行前请把 `D:\mingw64\bin` 置于 `PATH` 最前，确保加载的是 MinGW 13.2.0 运行库。
变体按参数哈希复用 `PackUnequalCircleInSquare/pucs_p2var_<hash>.exe`；各阶段执行文件为
`pucs_<stage>_<seed>_<label>.exe`，日志由 Tester 自己的跨进程文件锁保护。

## 产物

- 构建与探针：`Results/p2-ablation/build/`、`Results/p2-ablation/stage0/`
- 逐阶段：`Results/p2-ablation/<stage>/<seed>/`
  - `experiment.json`：种子、时限、变体参数、源码/二进制哈希、开始结束时间
  - `progress.jsonl`：逐任务完成记录与错误
  - `<label>/run.log`、`<label>/version.txt`
  - `summary.json`：完整性检查（缺失/重复/额外行）
  - `analysis/`：`summary.csv`、`per_instance.csv`、`paired_<label>_vs_V0.csv`、
    `pair` 汇总 `paired_summary.json`、`summary.json`
- 阶段 2 候选确定后再新增 `stage2_spec.json`；阶段 3 的 L0/边界/大 n 复核使用同一 runner
  的独立 spec。
