# PackUnequalCircleInSquare 性能记录

本文记录 `docs/alg1.md` 所设计算法（扰动 + 台球压密 + 单调盆地跳跃）在本仓库中的实测表现，
用于版本间横向比较与调参，不作为提交内容。

## 1. 测试环境与方式

| 项 | 说明 |
| --- | --- |
| 构建 | `python tools/npbench.py build PackUnequalCircleInSquare --force`（g++ `-std=c++17`） |
| 运行 | `python tools/npbench.py run PackUnequalCircleInSquare --filter <正则> --repeat 1 --timeout <秒> --no-gate` |
| 算例 | `s` 类：半径 `sqrt(i+1)`；`i` 类：半径 `sqrt(N/(i+1))`，`i = 0..N-1` |
| 目标 | 正方形边长 `L = max(r) / s`，越小越好；对齐 `0.Baseline.txt` 中已知最优值 |
| 指标 | `relative_gap = (found - known) / known`，`score = exp(-relative_gap)` |
| 日志 | `Submission/pucs/run.log`；汇总 `Results/PackUnequalCircleInSquare/pucs-*.csv` |
| 计时说明 | `run.log` 中的 `ms` 是「最后一次刷新最优解的时刻」，不是进程总耗时 |

## 2. 测试参数（`common::Params` 默认值）

| 参数 | 取值 | 含义 |
| --- | --- | --- |
| `eta` / `geomTol` | 1e-9 / 1e-12 | 可行快照的安全余量 / 几何复核容差 |
| `shrinkBase` / `shrinkMax` / `shrinkStep` | 0.02 / 0.08 / 0.02 | 扰动前半径缩小比例 γ 及随停滞增长 |
| `alphaBase` / `alphaMax` / `alphaFailStep` | 0.2 / 0.6 / 0.02 | 位移幅度 α（单位：`a_i * s`） |
| `globalAlphaScale` / `globalPerturbProb` | 0.6 / 0.5 | 全局扰动幅度缩放 / 触发概率 |
| `kappa` | 0.05 | 初始增长率 `g = kappa * s` |
| `mixDuration` / `segDuration` | 2.0 / 8.0 | 混合段（`g=0`）与增长段的模拟时长（后者仅作上界） |
| `eventPerCircle` | 40 | 每段碰撞预算 = `40N` |
| `maxGrowthSegments` / `stallLimit` | 24 / 3 | 单次压密最多增长段数 / 连续无改进则停止 |
| `restartLimit` / `zeroEventLimit` | 30 / 64 | 连续失败触发重启 / 零时刻事件上限 |
| `compactBudgetMs` | 20000 | 单次压密墙钟上限（实际取 `min(剩余/8, 20000)`） |
| `acceptTol` / `boundTol` | 1e-6 / 1e-9 | 接受候选的相对改进阈值 / 触及理论上界的停止阈值 |

增长策略：一段结束后若**未**被堵塞且未触及尺度上界，则按 `g = kappa * s` 维持相对增长率继续增长；
只有被堵塞（多重接触迭代超限）或已达上界时才把 `g` 减半转入精细压密。

## 3. 测试内容

分两种情况。

### 快速评测

通过 `tools/run_quicktest.py` 执行（前台运行，直接在终端跑完即可）。

测试时长参照 `0.Baseline.txt`（每个算例用自己的时限，默认重复 1 次）。

| 测试分类 | 具体测试用例 | 算例数（s/i） | 单例时限 | 小计 |
| --- | --- | --- | --- | --- |
| 小数据 | $n=5,6,7$ | 6 | 10 s | 60 s |
| 中等数据 | $n = 50$ | 2 | 200 s | 400 s |
| 大规模数据 | $n = 100$ | 2 | 300 s | 600 s |
| **合计** | | **10** | | **1 060 s ≈ 18 min** |

**总时限**：`--repeat 1` 时 **1 060 s（≈ 18 min）**（含编译约 35 s）；`--repeat 5` 时约 **88 min**。

```powershell
python tools/run_quicktest.py                            # 三个分类全跑（约 18 min）
python tools/run_quicktest.py --categories small          # 只跑小数据
python tools/run_quicktest.py --timeout 2                 # 冒烟：统一覆盖 2 s
python tools/run_quicktest.py --repeat 3 --seed 9982   # 固定种子、重复 3 次
python tools/run_quicktest.py --dry-run                   # 只打印计划
```

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `--categories` | `all` | `all`，或 `small,medium,large` 的逗号组合 |
| `--repeat` | 1 | 每个算例的重复次数；`0` 表示用 baseline 的值 |
| `--timeout` | 0 | 统一覆盖时限（秒）；`0` 表示用 baseline 时限 |
| `--seed` | 0 | 基准种子；`0` 表示随机（会打印） |
| `--skip-build` / `--dry-run` | 关 | 跳过编译 / 只打印计划 |

### 更多的评测

通过 `tools/run_moretest.py` 执行（前台运行），覆盖比快速评测更宽的一档算例。

测试时长参照 `0.Baseline.txt`（每个算例用自己的时限，默认重复 1 次）。

| 测试分类 | 具体测试用例 | 算例数（s/i） | 单例时限 | 小计 |
| --- | --- | --- | --- | --- |
| 小数据 | $5 \le n \le 10$ | 12 | 10 s（n=5..7）/ 20 s（n=8..10） | 180 s |
| 中等数据 | $n = 50,60,70$ | 6 | 200 s | 1 200 s |
| 大规模数据 | $n = 90,100$ | 4 | 300 s | 1 200 s |
| **合计** | | **22** | | **2 580 s ≈ 43 min** |

**总时限**：`--repeat 1` 时 **2 580 s（≈ 43 min）**；`--repeat 5` 时约 **3.6 h**。

```powershell
python tools/run_moretest.py                             # 三个分类全跑（约 43 min）
python tools/run_moretest.py --categories medium          # 只跑中等数据
python tools/run_moretest.py --timeout 2                 # 冒烟：统一覆盖 2 s
python tools/run_moretest.py --repeat 3 --seed 9982     # 固定种子、重复 3 次
python tools/run_moretest.py --dry-run                   # 只打印计划
```

参数与 `run_quicktest.py` 完全一致：

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `--categories` | `all` | `all`，或 `small,medium,large` 的逗号组合 |
| `--repeat` | 1 | 每个算例的重复次数；`0` 表示用 baseline 的值 |
| `--timeout` | 0 | 统一覆盖时限（秒）；`0` 表示用 baseline 时限 |
| `--seed` | 0 | 基准种子；`0` 表示随机（会打印） |
| `--skip-build` / `--dry-run` | 关 | 跳过编译 / 只打印计划 |

### 全量评测

通过 `tools/run_fulltest.py` 执行，按 `0.Baseline.txt` 完整扫描（重复次数与时限都取 baseline，
默认关闭门限；加 `--gate` 可复现官方「某等级未达标则跳过后续等级」的行为）。

**总时限**：192 个算例 × 5 次 = **960 次求解，167 100 s ≈ 46.4 h**。
参考：`--repeat 1` ≈ 9.3 h；`--jobs 2`（双分片并行）≈ **23 h**；`--repeat 1 --jobs 2` ≈ 4.6 h。

脚本本身是**前台阻塞**的：后台运行由调用方负责，关闭终端/对话不影响。

```powershell
# 1) 后台启动（先建 logs 目录），记录 PID 便于停止
New-Item -ItemType Directory -Force logs | Out-Null
$p = Start-Process -FilePath python -ArgumentList 'tools\run_fulltest.py' `
     -WorkingDirectory (Get-Location) -WindowStyle Hidden `
     -RedirectStandardOutput 'logs\fulltest.log' -RedirectStandardError 'logs\fulltest.err' `
     -PassThru
$p.Id

# 2) 查看进度（npbench 每完成一个算例就往 run.log 追加一行）
Get-Content logs\fulltest.log -Tail 20
(Get-Content 'PackUnequalCircleInSquare\Submission\pucs\run.log').Count   # 已完成次数

# 3) 需要停止时
Stop-Process -Id <上面的 PID> -Force
```

| 参数 | 默认 | 说明 |
| --- | --- | --- |
| `--repeat` | 0 | `0` 表示用 baseline 的重复次数 |
| `--timeout` | 0 | `0` 表示用 baseline 时限 |
| `--jobs` | 1 | 分片并行数（>1 时按预计耗时切分，每片用独立 `<exe>_wK.exe` 副本，各写各的 `run.log`） |
| `--gate` | 关 | 开启官方门限 |
| `--levels` | 空 | 只跑指定等级，如 `0,1`（冒烟用） |
| `--skip-build` / `--dry-run` | 关 | 跳过编译 / 只打印计划 |

> `--jobs K` 采用**分片并行**：按各算例预计耗时（时限 × 次数）做 LPT 均衡切分，为第 k 片生成
> `<exe>_wK.exe` 副本并写独立的 `Submission/<exe>_wK/run.log`，避免多个进程并发追加同一日志丢行；
> 分片时 `--gate` 会被自动关闭（等级门限需要全局统计），最终仍只产出一份 `Test/fulltest_*/`。

### 报告内容

文件命名规范：一次测试在 `Test/` 目录下新建文件夹，文件夹命名为 `quicktest_YYMMDDHHMM` 或
`fulltest_YYMMDDHHMM` 的格式（脚本自动按启动时刻生成）。

内含**两个文件**：

| 文件 | 内容 |
| --- | --- |
| `report.md` | 报告：测试信息、总体结果（可行数 / 平均与最差相对差距 / 总得分）、分类（或难度等级）汇总、算例明细、**与上次同类测试的对比** |
| `data.csv` | 原始数据存档，列：`level, category, instance, runs, feasible_runs, known_best, found, gap, relative_gap, score, avg_ms, errors` |

报告需要对比之前的测试内容：脚本自动读取 `Test/` 下**最近一次同类**测试的 `data.csv`，
在 `report.md` 第 5 节给出平均/最差相对差距与总得分的变化，以及逐算例的相对差距差值
（算例较多时只列改善最多与变差最多的各 15 例，完整数据以 `data.csv` 为准）。

三个入口脚本（`run_quicktest.py` / `run_moretest.py` / `run_fulltest.py`）只做参数解析，
编译、运行、日志解析与评分都复用 `tools/npbench.py`；
分组、`Test/` 打包、对比与报告渲染集中在 `tools/eval_common.py`（`run_quicktest()` /
`run_fulltest()`）中。