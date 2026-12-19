# alg1 P1 自适应接触阈值：原始日志归档

本目录归档 2026-12-19 执行的 alg1 P1 自适应接触阈值实验原始产物，避免 `.gitignore` 中的 `Results/` 被清理后丢失证据。文件内容按字节保留，来源为 `Results/p1-contact-tol/`；其中 `run.log`、`stage0/snapshots/*.snap`、Stage-0 扫描脚本和分析脚本均已迁入本目录。

## 实验

- 计划：[alg1-p1-contact-tol-plan.md](../alg1-p1-contact-tol-plan.md)
- 结果与决策：[alg1-p1-contact-tol-results.md](../alg1-p1-contact-tol-results.md)
- 代码基线：`master` 的 `1a434d4`，实验期工作区打开 P1 开关（`useSumtLbfgs=true`、`useSumtAdjacency=true`、`useSumtLbfgsWarmStart=true`、`sumtLbfgsIter=400`、`useAdaptiveContactTol=true`，`contactTol=1e-6`）；各归档目录的 `version.txt` 记录具体变体参数。
- 所有求解运行使用 `--jobs 2`；超时除 `stage3-tail` 显式覆盖为 `10s` 外，均取 `PackUnequalCircleInSquare/Data/0.Baseline.txt` 默认值；基准种子与重复次数见每组 `version.txt` 与下表。
- 日志列：`实例名`、派生种子、`found`、`ms`（最好解出现时间，不是完整求解时间）、`circleNumDiff`。当前模板未把 `overlapLen` 写入日志，可行性只能按已记录列/npbench 口径审计。

### 变体定义（同一 P1 SUMT 主体，只改接触阈值）

| 变体 | 移动接触阈值设置 |
| --- | --- |
| `fixed`（`T_fixed`） | `useAdaptiveContactTol=false`，固定 `contactTol=1e-6` |
| `cur`（`T_cur`） | `useAdaptiveContactTol=true; contactTolMax=1e-2; contactVoidTarget=2.0; contactVoidBand=0.25` |
| `max1e5` | `useAdaptiveContactTol=true; contactTolMax=1e-5` |
| `max1e4` | `useAdaptiveContactTol=true; contactTolMax=1e-4` |
| `max1e3` | `useAdaptiveContactTol=true; contactTolMax=1e-3` |
| `size9`（探索性） | `contactTolMax=1e-3`；`chooseContactTolerance` 对 `n>9` 提前走固定 `contactTol=1e-6` 分支 |

其他参数保持 `1a434d4` 的默认值（`contactTolFactor=10`、`contactTolMaxTries=5` 等）。

### 实验分组

| 阶段/分组 | 实例面板 | 重复 | seed | 超时 | jobs | 每版本行数 |
| --- | --- | ---: | ---: | --- | ---: | ---: |
| stage 1 核心筛选 | `n7s,n7i,n8s,n8i,n9s,n9i`（实际 6 个） | 5 | 20261217 | baseline | 2 | 30 |
| stage 2 完整 L1 | level 1 全部 18 个实例 | 10 | 20261217 | baseline | 2 | 180 |
| validation 独立验证 | `n7s,n7i,n8s,n8i,n9s,n9i,n10s,n10i,n11s,n11i`（10 个） | 5 | 90095350 | baseline | 2 | 50 |
| stage3 L0 回归 | `n5s,n5i,n6s,n6i`（4 个） | 5 | 108749336 | baseline | 2 | 20 |
| stage3 大 n 尾部 | `n50s,n50i,n80s,n100s,n100i`（5 个） | 3 | 108749336 | 10s | 2 | 15 |
| stage3 边界 | `n16,n31,n32,n40,n41` 的 i/s（10 个） | 3 | 20261217 | baseline | 2 | 30 |

## 归档目录

| 归档目录 | 变体 | 分组 | 行数 | `run.log` SHA256 |
| --- | --- | --- | ---: | --- |
| `stage1-fixed/` | fixed | stage1-core6 | 30 | `516a0c3d9af3555c4f974e64c30751e90e3c73ba3a03cd10dc67a08c1126ced2` |
| `stage1-cur/` | cur | stage1-core6 | 30 | `d75f3c92fd3021db2b633410cff5502b9af8ded44ceb8ba5fa251d9daf14a718` |
| `stage1-max1e5/` | max1e5 | stage1-core6 | 30 | `eed1d48e53c89a90590278b68187799fb74d0a66ee9415741dcc1b766c4d5f99` |
| `stage1-max1e4/` | max1e4 | stage1-core6 | 30 | `9bd38fddeb7647e318b765994b4f99d1356f882b3c90155fa36cbd1b189ed1ef` |
| `stage1-max1e3/` | max1e3 | stage1-core6 | 30 | `3aceb5e96f78f56d0a8d276316800f5341b9fae09d0a840d2650afc075fb74ab` |
| `stage2-fixed/` | fixed | stage2-full-L1 | 180 | `79e6f65e0c581d81426f86c57d6265c9a78f56fc0ba1bb4a72ff150dbab499e9` |
| `stage2-max1e3/` | max1e3 | stage2-full-L1 | 180 | `5a7985bb91faf0eea242e934bde0df65ec2bb4e324332881fa3dfc81d96b6f67` |
| `validation-fixed/` | fixed | validation-10inst | 50 | `91ec5db7074d65478c212c258aae03335046b3e470cc739297e6096b476ef7a4` |
| `validation-max1e3/` | max1e3 | validation-10inst | 50 | `1c2d1fe8c0c5efa42d0934a5c23f3f46127f21cc9a5b1d14a04fbeb2a1c9a68d` |
| `validation-size9/` | size9 | validation-10inst | 50 | `afd5224aad9c4abae25520c9ffd53eac34d6ad0d4d44819a5e42a098387960e6` |
| `stage3-l0-fixed/` | fixed | stage3-L0 | 20 | `7b652fa8affd57891ce311b6c4f03df5fbf8b84732fe1898172dd2da58824c59` |
| `stage3-l0-max1e3/` | max1e3 | stage3-L0 | 20 | `798d84d5432f7f12e8b77d792e49d2c7323eff552bf05c2af439fa8f7cd1974c` |
| `stage3-l0-size9/` | size9 | stage3-L0 | 20 | `fd5e6bf0a956f2ac6f78d23351be8d10ea724fff433a4bf8370d61f619fe3b6e` |
| `stage3-tail-fixed/` | fixed | stage3-tail | 15 | `5bc875a073d7d31ccca67c09ada1609b2d7bf13c70cda0ef988e25050d4396a7` |
| `stage3-tail-max1e3/` | max1e3 | stage3-tail | 15 | `91b70c8e81ede4db3f484d9380bee1811e7d85682a95ccb0102bf62f02aaf552` |
| `stage3-boundary-fixed/` | fixed | stage3-boundary | 30 | `6cb1e001329158a0d3f51d8ffad28c9b681305dea2c06a9a913d69b64be460fc` |
| `stage3-boundary-max1e3/` | max1e3 | stage3-boundary | 30 | `7e0df294d5b97ec368673852dc3c8a9ed33ec17ac95b32bd27fc354526a5ba05` |

每个归档目录包含 `run.log` 与 `version.txt`。归档校验（已执行）：各日志行数与上表一致；同一分组内各变体的 `(实例, 派生种子)` 集合完全一致，无重复键；日志记录的违约列全为 0；stage 1 每组 6 实例、stage 2 每组 18 实例、validation 每组 10 实例、stage3 L0 4 实例 / tail 5 实例 / boundary 10 实例。

## Stage 0 原始快照与脚本

`stage0/snapshots/` 保存 11 个代表实例的 557 个跳移前布局快照（`n7s/n8i/n9s/n9i/n10s/n11i/n13s/n15i/n16s` 各 60 个，`n32i` 13 个，`n50s` 4 个；`n100i` 在 4 s 快照采集中未进入跳移）。快照由临时插桩的 `chooseContactTolerance` 导出，文件为重复的三行格式：

```text
S <n> <lay.s> <sGeo>
A <a_0> ... <a_{n-1}>
P <p_0x> <p_0y> ... <p_{n-1}x> <p_{n-1}y>
```

采集设置：基线 `1a434d4` + P1 开关打开 + `contactTolMax=1e-2`，seed `20261217`，每实例 4 s 超时，临时可执行文件名 `pucs_dump.exe`。具体插桩代码见 `scripts/dump_snippet.txt`，采集脚本见 `scripts/collect_snapshots.py`。`stage0/sweep.csv`（约 1.65 MB 的离线扫描派生表）与各阶段 JSON/CSV 汇总属于可重建派生文件，未迁入；可由 `scripts/sweep.cpp` 从快照重算。

## 重现分析

在仓库根执行（`analyze_exp.py` 仅用标准库，基线文件为 `PackUnequalCircleInSquare/Data/0.Baseline.txt`）：

```powershell
python docs/alg1-p1-contact-tol-data/scripts/analyze_exp.py `
  docs/alg1-p1-contact-tol-data/stage2-fixed/run.log `
  docs/alg1-p1-contact-tol-data/stage2-max1e3/run.log
```

Stage 0 离线扫描：

```powershell
g++ -std=c++17 -O2 -I PackUnequalCircleInSquare/Src `
  docs/alg1-p1-contact-tol-data/scripts/sweep.cpp -o sweep
./sweep sweep.csv docs/alg1-p1-contact-tol-data/stage0/snapshots/*.snap
```

`sweep.cpp` 会从当前源码调用 `moves::findVoids`/`buildContactInfo`，并在内部固定 Stage-0 的 `contactTolMax=1e-2` 设置。要复跑求解实验，从 `1a434d4` 的工作树（打开 P1 开关）按上表修改 `common::Params` 或 `chooseContactTolerance` 的 `size9` 分支，分别编译为对应变体可执行文件，再运行：

```powershell
python tools/npbench.py run PackUnequalCircleInSquare --exe <variant> --levels 1 `
  --repeat 10 --seed 20261217 --no-gate --jobs 2
```

本归档保持只读；新生成的日志仍写到 `.gitignore` 的 `Results/`。
