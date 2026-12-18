# 本地测试脚本 npbench.py

面向本 SDK 的本地批量测试工具，**仅依赖 Python 3.8+ 标准库**，用于在不提交评测的情况下
复现官方 `testAll` 流程：编译 → 逐算例 × 逐次运行 → 解析 `run.log` → 按 ReadMe 评分思路汇总。

## 快速开始

```powershell
# 在 SDK 根目录执行
python tools/npbench.py list                 # 查看可测试的问题、算例数与总时间上限
python tools/npbench.py bench MaxNumber      # 编译 + 按 Data/0.Baseline.txt 跑完所有算例
python tools/npbench.py report MaxNumber     # 只解析已有日志, 不重新运行
python tools/npbench.py clean MaxNumber      # 删除 exe / 日志目录
```

`bench MaxNumber` 的实际输出：

```
level  instance  runs  feasible  found  known  gap  score   ms
-----  --------  ----  --------  -----  -----  ---  ------  --
0      0n6.txt   5     5         6      6      0    1.0000  0
1      1n8.txt   5     5         7      7      0    1.0000  0
2      2n11.txt  5     5         6.11   6.11   0    1.0000  0

算例 3 个(已测 3), 求得可行解 3 个, 总得分 3.0000 / 3 ...
```

## 命令与常用参数

| 命令 | 作用 |
| --- | --- |
| `list` | 自动发现 SDK 中所有「有 `Src/` 且有 `Data/0.Baseline.txt`」的问题 |
| `build` | 用 g++/clang++ 编译 `Src/` 下全部 `*.cpp *.cc *.c *.cxx`，产出 `<问题>/<exe>.exe` |
| `run` | 载入 baseline，逐算例逐次运行单算例模式，汇总得分并输出 JSON/CSV |
| `bench` | `build` + `run` |
| `report` | 只重新解析 `Submission/<exe>/run.log`（例如拿到官方日志后离线复盘） |
| `clean` | 清理编译产物与日志目录 |

| 参数 | 说明 |
| --- | --- |
| `--exe NAME` | 可执行文件名（决定日志目录 `Submission/NAME/run.log`），默认取注册表 |
| `--repeat N` / `--timeout S` | 覆盖 baseline 中的重复次数 / 时间上限，便于快速冒烟测试 |
| `--filter 正则` / `--levels 0,2` | 只测部分算例 / 难度等级 |
| `--seed N` | 固定基准随机种子（默认随机并打印），用于可复现实验 |
| `--jobs N` | 并行算例进程数，默认 1（见下方注意事项） |
| `--no-gate` | 关闭「某等级未达标则后续等级跳过」的门限（默认开启以复现官方行为） |
| `--score-mode practical\|readme` | 得分公式选择，默认 `practical`（见下方说明） |
| `--cxx/--std/--flags/--extra-src` | 编译器、标准、额外编译参数、额外源码目录 |
| `--dry-run` | 只打印将执行的命令行 |

输出文件：`Results/<问题>/<exe>-<时间戳>.json`（含每次运行的明细）与同名 `.csv`（按算例汇总）。

## 行为说明（与 SDK 模板一致）

- **单算例模式**：`<exe> <secTimeout> <seed> <instanceName> <bestKnown> < Data/<instanceName>`，
  其 stdout 无输出，结果只写进 `Submission/<exe>/run.log`。
- **日志列**：`算例名 \t 种子 \t 目标值 \t 用时(ms) \t 违约量...`；违约量全为 0 视为可行解。
  于是脚本的运行状态（超时/异常退出/内存超限）通过进程返回码判定，目标值与用时以日志为准。
- **门限模拟**：与官方 `testAll` 相同——某难度等级内「与已知最优持平」的次数不足
  `minOptRun` 之和时，后续等级不再测试，报告中标记为「未测试」。
- **日志清理**：每轮 `run` 前会把旧 `run.log` 备份为 `run.log.prev` 并清空，避免与历史记录混淆
  （`--keep-log` 可保留追加）。

### 两个需要留意的点

1. **得分公式**：ReadMe 写作 $f=1-e^{-t r}$，但该式在 $r=0$（与最优持平）时得 0 分，与直觉相反，
   疑为笔误。脚本默认采用常用形式 $f=e^{-t r}$（持平得 1 分，越差越接近 0），
   如需严格按字面公式输出可用 `--score-mode readme`。
2. **`--jobs > 1`**：多个进程会同时追加同一个 `run.log`。`PackUnequalCircleInSquare` 的 Tester 已用跨进程文件锁
   （Windows `LockFileEx`，POSIX `flock`）把整行格式化、定位到文件尾和写入串行化，因此该问题可以安全地
   使用 `--jobs > 1`。其他问题的通用 Tester 若未做同类保护，仍建议 `--jobs 1`，或让每个分片使用独立的
   可执行文件与日志（`run_fulltest.py --jobs` 采用后者）。

## alg1 P0 消融实验（lab1）

设计、判据和结果见 [P0 消融实验计划](../docs/alg1-p0-ablation-plan.md)、
[V0–V3 主实验结果](../docs/alg1-p0-ablation-results.md)、
[AC（Full−P0-2）留一结果](../docs/alg1-p0-ablation-ac-results.md)。
五版原始日志（V0–V3、AC）归档在 [alg1-p0-data](../docs/alg1-p0-data/README.md)，分析脚本从该只读归档读取，不依赖忽略目录中是否还留有日志。

| 文件 | 作用 |
| --- | --- |
| `run_lab1.bat` | 依次检出并强制重编译 `lab1-V0`、`lab1-V1`、`lab1-V2`、`lab1-V3`，按计划 K 重复跑完整 40 实例主面板（seed 20261217，`--job 3`）；日志归档到 `Results/lab1/lab1-V*/run.log` |
| `run_lab1-AC.bat` | 只跑留一版本 `lab1-AC`（保留 P0-1、P0-3，关闭 P0-2），同种子、同重复、同超时；日志归档到 `Results/lab1/lab1-AC/run.log` |
| `analyze_lab1.py` | 读 `docs/alg1-p0-data/lab1-V0..V3/run.log`，写 `Results/lab1/analysis/` 的逐次表、分层/实例汇总、配对聚类 bootstrap 与预注册主比较 |
| `analyze_ac.py` | 在上述基础上增读 AC，写 `Results/lab1/analysis_ac/` 的 AC 对比、五版 best-of-K、类型/规模带分层与 P0-2×P0-3 交互估计；不覆盖原主分析文件 |

从仓库根执行：

```cmd
rem 只检查分支、层过滤、种子与计划次数
tools\run_lab1.bat --dry-run
rem 约 6h40m（3 并发的理想墙钟）
tools\run_lab1.bat
rem 同理预演 AC
tools\run_lab1-AC.bat --dry-run
rem 约 1h40m
tools\run_lab1-AC.bat
```

- 两个批处理要求本地有对应 `lab1-*` 分支、工作区无已跟踪改动；开始前保存当前分支，结束或失败都会恢复。它们**不提交**，并会先删除自己版本的旧 `Submission/<exe>/run.log` 再重跑。每次 `npbench run` 都用 `--keep-log`，四层按 L0(5)/L1(10)/B(5)/T(3) 追加成同一份日志，逐层核对累计行数 `20/200/250/274`。运行期日志仍属 `.gitignore` 的 `Results/`，只有经验证后才归档到本目录的 docs 数据。
- `analyze_lab1.py`、`analyze_ac.py` 需要 **numpy 和 pandas**（`analyze_ac.py` 从同目录加载 `analyze_lab1.py`）；默认 `python` 缺库时用本机带这两库的解释器显式运行。输出 CSV/JSON 是派生文件、仍被 `.gitignore` 忽略，可随时由归档日志重建；两份 `docs/alg1-p0-ablation-*.md` 保存关键结果表和判定。若 `Results/PackUnequalCircleInSquare/pucs_lab1_*.json` 仍在，会附带重建墙钟表；不在时跳过墙钟派生文件，核心指标不受影响。

## 扩展到其他问题

脚本对问题只依赖三项约定：源文件在 `Src/`、算例列表在 `Data/0.Baseline.txt`、日志列位置固定。
新增问题通常**无需改代码**，脚本会自动发现并使用默认配置（`sense="min"`，目标值在第 3 列）。
若需调整，在 `PROBLEM_REGISTRY` 中登记即可：

```python
PROBLEM_REGISTRY = {
    "MaxNumber":   ProblemConfig(exe="mn", sense="max"),
    "GraphColoring": ProblemConfig(exe="gc", sense="min"),
    # ...
    "SomeNewProblem": ProblemConfig(exe="snp", sense="max", obj_col=2, time_col=3,
                                    viol_cols=[4, 5], flags=["-march=native"]),
}
```

- `sense`：目标方向，决定同一算例多次运行取哪个结果、以及是否「持平已知最优」；
- `obj_col/time_col/viol_cols`：当日志列顺序与模板不同时调整；
- `flags/std`：为该问题固定的编译选项；
- 提交源码放在别处时，用 `build --extra-src <目录>` 一并编译（该目录也会加入 `-I`）。


## 评测入口脚本

在两个入口脚本之上还有一层流程封装，规范见 `docs/testinfo.md`；流程实现在
`tools/eval_common.py`（`run_quicktest()` / `run_fulltest()`），入口脚本只做参数解析。

| 脚本 | 用途 | 运行方式 |
| --- | --- | --- |
| `run_quicktest.py` | 快速评测：n=5,6,7 / 50 / 100（10 算例，约 18 min） | 前台，直接跑完 |
| `run_moretest.py` | 更多的评测：5≤n≤10 / 50,60,70 / 90,100（22 算例，约 43 min） | 前台，直接跑完 |
| `run_fulltest.py` | 全量评测：按 `Data/0.Baseline.txt` 完整扫描（960 次，约 46 h） | 前台阻塞，后台由调用方挂 |

```powershell
python tools/run_quicktest.py                      # 三个分类全跑（约 18 min）
python tools/run_quicktest.py --categories small    # 只跑小数据
python tools/run_moretest.py --categories medium    # 更多的评测，只跑中等数据
python tools/run_fulltest.py --levels 0 --repeat 1 --timeout 2   # 冒烟

# 全量评测挂后台（关闭终端/对话不影响）
New-Item -ItemType Directory -Force logs | Out-Null
$p = Start-Process -FilePath python -ArgumentList 'tools\run_fulltest.py' `
     -WorkingDirectory (Get-Location) -WindowStyle Hidden `
     -RedirectStandardOutput 'logs\fulltest.log' -RedirectStandardError 'logs\fulltest.err' `
     -PassThru
$p.Id
```

产出统一放在 `Test/<kind>_YYMMDDHHMM/`（`kind` 为 `quicktest` 或 `fulltest`）：

| 文件 | 内容 |
| --- | --- |
| `report.md` | 测试信息、总体结果、分类/等级汇总、算例明细、与上次同类测试的对比 |
| `data.csv` | 原始数据：`level, category, instance, runs, feasible_runs, known_best, found, gap, relative_gap, score, avg_ms, errors` |

`npbench.py` 仍然是唯一负责「编译 / 跑单算例 / 解析 run.log / 评分 / 写 `Results/`」的组件，
`eval_common.py` 只补充分组、`Test/` 打包与对比渲染。
