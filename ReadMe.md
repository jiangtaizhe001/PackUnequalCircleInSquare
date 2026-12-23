# PackUnequalCircleInSquare

本项目是 [NPBenchmark-SDK](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK) 的 **PackUnequalCircleInSquare（不等圆方形容器装箱）** 问题求解器实现与研究分支：在保持 SDK 接口、数据格式、测试模板和提交规范兼容的前提下，为 `PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp` 提供完整的 C++17 求解器实现、算法设计文档、大规模实例机制、消融实验脚本与最终测评记录。

## 项目简介

### 问题定义

给定 $N$ 个半径不同的圆 $r_1,\dots,r_N$，将它们无重叠地放入一个以原点为中心的方形容器内，使方形容器的边长 $L$ 最小。求解器在归一化单位正方形模型中工作：令 $r_{\max}=\max_i r_i$、$a_i=r_i/r_{\max}$，用公共尺度 $s$ 表示模拟半径 $a_i s$，最大化 $s$ 等价于最小化 $L=r_{\max}/s$，随后将圆心换算回真实坐标并通过可行性复核。该问题是一个非凸、多盆地的连续装箱优化问题，规模可达 $N=100$。

### 求解方法

求解器采用“几何压密 + 多起点盆地跳跃 + 离散拓扑重排 + 能量阈值搜索 + 高精度数值精修”的混合元启发式框架：

- **台球碰撞压密**：以事件驱动的圆-圆/圆-墙碰撞模拟在固定容器内推动半径增长，快速得到当前盆地的刚性布局，并使用运动包围盒筛选加速事件检测；
- **盆地跳跃与扰动**：在主循环中交替使用尺度缩小、随机扰动、空隙跳移、圆交换和循环移位改变接触拓扑，按能量探针阈值接受候选；
- **空隙离散算子**：基于接触图解析求三圆/两圆一墙/一圆两墙相切 void，构造 $V_1/V_2$ 候选集，按松散度 $\chi$ 与源/目的分类批量或双次跳入；
- **固定尺度能量搜索（DTS）**：在固定容器中最小化重叠能量，允许中间不可行解，以 URP/SRP 扰动、动态阈值接受和自适应迭代预算跨过局部能垒；
- **两阶段 L-BFGS 与邻接表**：粗阶段全圆对、细阶段 $d_{\mathrm{cut}}=4s$ 邻接表，并按圆心位移/尺度增长维护邻接表，超过重建上限回退全圆对；线搜索默认采用 Hager–Zhang 近似 Wolfe 方法；
- **SUMT + 接触方程精修**：用 $1/(\lambda s^2)+E$ 罚函数序列压缩容器，再由定尺度接触方程 Newton 与 `capScale` 收紧，使报告结果达到官方 $10^{-10}$ 精度门限；
- **多起点**：支持单行布局、随机重启、RSA 序贯吸附与随机装填等独立密度起点。

当前默认配置经过 P2 消融实验与独立种子验证（`V_FULL`，Hager–Zhang 线搜索、位移维护邻接表、RSA/随机装填多起点三项均开启），在完整 192 个算例上全部可行，详见下文[最终测评结果](#最终测评结果)及 [P2 消融结果](docs/alg1-p2-ablation-results.md)。

### 目录结构

| 路径 | 说明 |
| --- | --- |
| `PackUnequalCircleInSquare/Src/` | 求解器实现（`PackUnequalCircleInSquare.cpp`）、SDK 头文件与测试模板 |
| `PackUnequalCircleInSquare/Data/` | 算例定义、基准最优值与等级/时限配置 |
| `docs/` | 算法设计、精修流程、大规模机制、P0/P1/P2 消融计划与结果，以及最终测评记录 `final_run.log` / `final_run.csv` |
| `docs/alg1-p2-ablation-data/scripts/` | P2 消融实验的变体构建、离线探针、阶段运行与分析脚本 |
| `tools/` | 本地编译、批量测试与结果汇总工具 `npbench.py` 及实验分析脚本，详见 [tools/ 工具介绍](#tools-工具介绍) |
| `Results/` | 本地测试生成的 JSON/CSV 日志（通常被 `.gitignore` 忽略） |
| `Build/` | SDK 提供的 Visual Studio 2019 工程配置 |
| `MaxNumber/` | SDK 自带的热身示例问题 |

### 快速开始

在仓库根目录执行（Windows 下需先把 MinGW `g++` 所在目录加入 `PATH`，例如 `D:\mingw64\bin`）：

```powershell
# 编译 PackUnequalCircleInSquare 求解器（生成 PackUnequalCircleInSquare/pucs.exe）
python tools/npbench.py build PackUnequalCircleInSquare --force

# 等级 0 本地冒烟测试
python tools/npbench.py run PackUnequalCircleInSquare --levels 0 --repeat 5 --seed 108749336 --no-gate --jobs 3

# 重跑 P2 消融实验主流程（阶段 0–3，可选）
python docs/alg1-p2-ablation-data/scripts/run_all_stages.py --jobs 3 --fresh
```

算法详细设计与实现参数见下方“PackUnequalCircleInSquare 当前求解器实现”及 [docs/](docs/) 中的各专题文档。


## 问题列表

| 问题名称                         | 文件夹                                                                                                                           | 备注                          |
| -------------------------------- | -------------------------------------------------------------------------------------------------------------------------------- | ----------------------------- |
| 最大数问题                       | [MaxNumber](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/MaxNumber)                                           | 热身题, 仅用于熟悉 SDK 的使用 |
| 不等圆方形容器装箱问题           | [PackUnequalCircleInSquare](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/PackUnequalCircleInSquare)           |                               |

## PackUnequalCircleInSquare 当前求解器实现

本仓库 `PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp` 实现了一个面向不等圆方形容器装箱的混合元启发式求解器，入口为
`solvePackUnequalCircleInSquare()`，核心逻辑位于 `szx::jtz` 命名空间。算法详细设计与实验记录见：

- [算法主流程](docs/alg1.md) 与 [搜索参数](docs/alg1-opt.md)
- [SUMT/接触方程精修](docs/alg1-exact-polish.md)
- [论文机制 A–E 移植清单](docs/alg1-paper-mechanisms.md)
- [大规模实例的 P0/P1/P2 机制](docs/alg1-large-n.md)
- [P2 消融实验计划](docs/alg1-p2-ablation-plan.md) 与 [结果](docs/alg1-p2-ablation-results.md)

### 1. 数学模型

令 $r_{\max}=\max_i r_i$、$a_i=r_i/r_{\max}$，在单位正方形 $[0,1]^2$ 中用公共尺度 $s$ 表示圆 $i$ 的模拟半径
$a_i s$，最大化 $s$ 等价于最小化容器边长 $L=r_{\max}/s$：

$$
\|p_i-p_j\|\ge(a_i+a_j)s,\qquad
a_i s\le x_i,y_i\le 1-a_i s.
$$

给定圆心布局可计算紧致尺度 $s_{\mathrm{cap}}(P)$（`geom::capScale`），对外报告前再用
`verify` 按真实半径复核墙与圆对约束；装填密度为 $\phi=\pi s^2\sum_i a_i^2$。
内部尺度阈值与搜索安全余量由 `common::Params` 统一配置，最终报告采用 `reportSink=1e-13`。

### 2. 求解主流程

主流程位于 `basin::hop`：

1. **初始化**：用单行布局 `geom::rowLayout` 构造可行起点，经浅精修后立即报告，再以
   `basin::compact` 做台球碰撞压密。
2. **盆地跳跃主循环**：每轮从当前布局缩小尺度（`shrinkLayout`），按 `useGap` 分支选择离散
   结构算子或 `randomPerturb` 随机扰动；随后由 `compact` 完成混合与增长压密，浅精修后经
   `verify` 检查，并用机制 C 的能量探针阈值（`useEnergyAcceptance`）决定是否接受为 `current`。
   连续失败达到 `restartLimit`/`gapRestartLimit` 时重启；连续失败每达到
   `energyBurstEveryFailures` 的倍数时插入一次短时完整能量搜索。
3. **完整能量阈值搜索**（`fullEnergySearch`）：固定 $s_T=\texttt{best.s}$，先在当前最好
   容器内做多起点固定尺度搜索（`thresholdSearchAtScale`），用 URP/SRP 扰动与动态阈值接受
   $\Delta E<Th_E$ 迭代；每次得到近可行或可改善的布局后立即做深容器调整（`fit::exactPolish`），
   仅当尺度严格改善且 `verify` 通过时更新并报告 `best`。
4. **收尾精修**：主循环与尾段结束后再次对 `best` 执行深 SUMT + 定尺度接触方程 + `capScale`
   精修，通过 `verify` 后报告。

### 3. 关键模块与机制

| 命名空间/函数 | 作用 |
| --- | --- |
| `geom` | 行布局、RSA/随机装填密度起点、重启布局、尺度上界、`capScale` 与几何工具 |
| `collision` | 事件驱动的台球碰撞压密；运动包围盒加速候选圆对筛选，失败段用全圆对扫描重试 |
| `energy` | 固定容器重叠能量与解析梯度；L-BFGS（Hager–Zhang 或 Armijo）；两阶段局部优化；SRP 扰动 |
| `moves` | 解析空隙检测 $V_1$、互不重叠目的集 $V_2$、松散度 $\chi$、源/目的分类、整批/双次跳移、交换与循环移位 |
| `fit` | 残差接触解 `refine`、SUMT 罚函数序列、稠密 LM 回退、L-BFGS SUMT、接触方程 Newton、`exactPolish` |
| `linesearch` | Hager–Zhang 近似 Wolfe 线搜索，供固定尺度能量与 SUMT 的 L-BFGS 共用 |
| `basin` | `compact`、固定尺度 DTS 预算、阈值搜索、完整能量搜索与主盆地跳跃 `hop` |

主要机制：

- **台球碰撞压密**（`collision`/`basin::compact`）：以尺度增长率 $g$ 推动圆碰撞并弹性更新速度，
  分段重试与降速处理堵塞/失败，得到当前盆地的刚性布局。
- **能量阈值接受与 DTS**（机制 C，`energy`/`basin::thresholdSearchAtScale`）：固定尺度下最小化
  重叠能量 $E(P,s)$，允许 $E>0$ 的中间解，按动态阈值 $\Delta E<Th_E$ 接受；`useSrp=true` 时在
  URP 与 SRP 之间自适应切换。$n=9..32$ 的固定尺度迭代预算按 $n$ 从 40/20 线性增至 1000/400。
- **空隙离散算子**（机制 E，`moves`）：解析求三圆/两圆一墙/一圆两墙相切 void，生成 $V_1$、
  $V_2$，按源/目的分类与半径（或 $\chi$）顺序整批跳入，可启用双次跳移；另有交换、循环移位与
  网格净空回退。跳移本身不直接更新 `best`，仍需压密、精修与 `verify`。
- **两阶段局部优化与邻接表**（机制 B，`energy::minimizeOverlapTwoStage`）：$n\ge32$ 时先用全圆对
  粗优化（梯度容差 $10^{-2}$），再用 $d_{\mathrm{cut}}=4s$ 的邻接表 + 四面墙做高精度 L-BFGS
  （$10^{-13}$）；P2 起按圆心位移与尺度增长在求值前重建邻接表，超过重建上限回退全圆对。
- **SUMT + 接触方程精修**（`fit::exactPolish`）：$n\le32$ 先做残差接触爬升；深精修做
  $1/(\lambda s^2)+E$ 的 SUMT 序列（$\lambda:10^6\to10^{15}$，10 轮），默认用带邻接表维护的
  L-BFGS 求解（`useSumtLbfgs=true`），再做定尺度接触方程 Newton（$n\le128$）与 `capScale` 收紧；
  $n>40$ 的 L-BFGS 路径不再受 `exactMaxCircles` 限制。
- **Hager–Zhang 线搜索**（P2，`linesearch::hagerZhang`）：近似 Wolfe 条件 + ULP 级
  $\varepsilon_k$ 容差 + 割线扩张/立方插值收缩，用于固定尺度能量与 SUMT 的两个 L-BFGS；
  `useHagerZhangLineSearch=false` 可回退 Armijo。
- **RSA / 随机装填多起点**（P2，`geom`/`basin`）：按 $\phi_0$ 换算 $s_0=\sqrt{\phi_0/(\pi\sum a_i^2)}$，
  RSA 按半径降序拒绝重叠放置，随机装填在目标密度下采样后用 L-BFGS 松弛并以 `capScale` 收紧；
  初始化附带候选，主循环重启按概率替换 `restartLayout`。
- **自适应接触阈值**（P1 实验开关，`moves::chooseContactTolerance`）：从 `contactTol=1e-6` 起按
  $|V_1|/n$ 目标带逐级放大阈值；消融后默认 `useAdaptiveContactTol=false`，保留实现供实验使用。

### 4. 默认参数与开关

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `useVoidMoves` | `true` | 开启空隙跳移、交换与循环移位 |
| `useEnergyAcceptance` | `true` | 主循环按机制 C 能量阈值接受候选 |
| `useFullEnergySearch` | `true` | 启用完整固定尺度能量搜索与尾段预算 |
| `energySearchFraction` / `energyLargeSearchFraction` | `0.05` / `0.25` | $n\le8$ / $n\ge9$ 的尾段时间份额 |
| `useSrp` | `true` | 完整 C 中 URP/SRP 自适应切换 |
| `useTwoStageLocal` / `twoStageMinCircles` | `true` / `32` | 两阶段局部优化及其规模门槛 |
| `useSumtPolish` / `useSumtLbfgs` | `true` / `true` | 启用 SUMT 精修与 L-BFGS SUMT 路径 |
| `useSumtAdjacency` / `useSumtLbfgsWarmStart` | `true` / `true` | SUMT 细阶段邻接表与跨 $\lambda$ 记忆 |
| `useHagerZhangLineSearch` | `true` | 两个 L-BFGS 默认使用 HZ 近似 Wolfe 线搜索 |
| `useNeighborMaintenance` | `true` | 两阶段与 SUMT 细阶段按位移/尺度维护邻接表 |
| `useRsaInit` | `true` | 开启独立 RSA / 随机装填多起点候选 |
| `useAdaptiveContactTol` | `false` | P1 自适应接触阈值默认关闭 |
| `contactTol` | `1e-6` | 接触方程与 void 接触图的基础绝对容差 |
| `sumtGradTol` / `sumtLbfgsIter` | `1e-13` / `400` | SUMT L-BFGS 梯度容差与迭代上限 |
| `reportSink` | `1e-13` | 报告尺度的相对安全余量 |

> P2 消融结果（阶段 0–3 与独立验证 seed `20261222`）：三项全开的 `V_FULL` 相对基线平均
> 相对差距差约 −0.020 pp（95% CI `[−0.064, +0.022]`，命中 62→60，不显著），通过预注册
> 不劣化门槛且等级 0 保持 20/20 命中；仅开邻接表维护的 `V_NM` 在独立验证中未复现优势。
> 因此默认保留 `V_FULL` 的三项开关为 `true`，详细数据见
> [P2 消融结果](docs/alg1-p2-ablation-results.md)。

### 5. 时间控制与正确性

- 所有搜索循环、压密段、精修阶段与 L-BFGS/线搜索都检查 `restMilliSec()>0`，总时间上限是硬约束；
- 只有通过 `verify` 的可行布局才会调用 `reportNewOptima()`；`best` 仅在边长严格改善时更新；
- 内部随机性全部来自传入的 `seed` 初始化的 `common::Rng`，同一版本/种子可复现；
- 核心操作为 $O(n^2)$ 的 `capScale` 与全圆对能量；两阶段/SUMT 的邻接表在正常阶段把每次求值
  降为 $O(n+\text{邻接边})$，最坏情况仍能回退全圆对；台球压密用运动包围盒筛选减少候选圆对。

### 最终测评结果

以下为当前默认配置（P2 `V_FULL`，三项 P2 开关均为 `true`）在完整 192 个算例上的最终测评结果。
运行配置：seed `9982`、`--jobs 3`、`--no-gate`、各算例使用 `Data/0.Baseline.txt` 默认时限、
每个算例重复 5 次，共 960 次运行。原始记录见
[`docs/final_run.log`](docs/final_run.log) 与
[`docs/final_run.csv`](docs/final_run.csv)（运行时间 2026-12-23）。

- **可行性**：960/960 次运行可行（192/192 个实例均求得可行解）；
- **最佳结果相对差距**（每个实例 5 次中最好结果相对 `known_best`）：所有实例平均
  `2.2839 pp`、中位 `2.3627 pp`、最差 `3.5522 pp`；
- **单次命中**（可行且 `found <= known_best + 1e-10`）：全程 41/960 次；
- **npbench practical 得分**（按实例 5 次取优、`sum exp(-r)`）：`187.6712 / 192`。

| 等级 | 实例数 | 运行次数 | 可行 | 逐次命中 | 5 次取优命中实例 | 最佳差距均值 | 最佳差距中位 | 最佳差距最差 | 得分 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 等级 0（n=5,6） | 4 | 20 | 20/20 | 20/20（100%） | 4/4 | 0.0000 pp | 0.0000 pp | 0.0000 pp | 4.0000 / 4 |
| 等级 1（n=7..15） | 18 | 90 | 90/90 | 21/90（23.33%） | 6/18 | 0.5314 pp | 0.4808 pp | 1.4635 pp | 17.9048 / 18 |
| 等级 2（n=16..100） | 170 | 850 | 850/850 | 0/850（0%） | 0/170 | 2.5232 pp | 2.4329 pp | 3.5522 pp | 165.7664 / 170 |
| **合计** | **192** | **960** | **960/960** | **41/960** | **10/192** | **2.2839 pp** | **2.3627 pp** | **3.5522 pp** | **187.6712 / 192** |

> 说明：本次完整测评使用 `--no-gate`，因此三个等级均被执行。若按 SDK 默认等级门控运行，
> 等级 0 的 20/20 命中满足要求，但等级 1 的 21/90 低于基准表要求的 36/90 累计命中数，
> 后续等级会被跳过。相对差距定义为
> $\max(0,\text{found}-\text{known\_best})/\text{known\_best}$；表中等级差距统计以每个实例
> 5 次取优后的最好结果计算。

### 参考文献

- [1] X. Lai, J.-K. Hao, R. Xiao, and F. Glover, “Perturbation-Based Thresholding Search for Packing Equal Circles and Spheres,” INFORMS Journal on Computing, vol. 35, no. 4, pp. 725–746, 2023, doi: 10.1287/ijoc.2023.1290.
- [2] X. Lai, J.-K. Hao, D. Yue, Z. Lü, and Z.-H. Fu, “Iterated dynamic thresholding search for packing equal circles into a circular container,” European Journal of Operational Research, vol. 299, no. 1, pp. 137–153, May 2022, doi: 10.1016/j.ejor.2021.08.044.
- [3] E. Specht, “A precise algorithm to detect voids in polydisperse circle packings,” Proceedings of the Royal Society A: Mathematical, Physical and Engineering Sciences, vol. 471, no. 2182, p. 20150421, Oct. 2015, doi: 10.1098/rspa.2015.0421.
- [4] http://www.packomania.com


## tools/ 工具介绍

`tools/` 目录提供本地编译、批量测试与结果汇总工具，主要入口是 `tools/npbench.py`。该脚本仅依赖 Python 3.8+ 标准库，用于在不提交评测的情况下复现官方 `testAll` 流程：编译 → 逐算例运行 → 解析 `run.log` → 按评分规则汇总。

### npbench.py 常用命令

```powershell
# 在仓库根目录执行
python tools/npbench.py list                 # 查看可测试的问题、算例数与总时间上限
python tools/npbench.py build PackUnequalCircleInSquare --force   # 编译 Src/ 源码生成 pucs.exe
python tools/npbench.py run PackUnequalCircleInSquare --levels 0 --repeat 1 --seed 108749336 --no-gate --jobs 3
python tools/npbench.py report PackUnequalCircleInSquare        # 只解析已有 run.log，不重新运行
python tools/npbench.py bench PackUnequalCircleInSquare --force # 编译并按 Baseline 完整运行
python tools/npbench.py clean PackUnequalCircleInSquare         # 删除编译产物与日志目录
```

| 命令/参数 | 说明 |
| --- | --- |
| `list` | 自动发现具有 `Src/` 与 `Data/0.Baseline.txt` 的问题 |
| `build` | 使用 `g++`/`clang++` 编译 `Src/` 下全部 `*.cpp *.cc *.c *.cxx`，产出 `<问题>/<exe>.exe` |
| `run` / `bench` | 按 `Data/0.Baseline.txt` 逐算例、逐重复运行并输出 JSON/CSV 汇总；`bench` = `build` + `run` |
| `report` | 解析 `Submission/<exe>/run.log` 并重新生成报告（也用于归档日志复盘） |
| `clean` | 清理可执行文件、日志目录与对应提交记录 |
| `--exe NAME` | 指定可执行文件名及日志目录 `Submission/NAME/run.log`（默认 `pucs`） |
| `--repeat N` / `--timeout S` | 覆盖基准表中的重复次数或单次时限，便于快速冒烟 |
| `--filter REGEX` / `--levels 0,2` | 按实例名正则或难度等级筛选算例 |
| `--seed N` | 固定基准随机种子并打印派生种子，保证同种子可复现 |
| `--jobs N` | 并行运行的算例进程数；`PackUnequalCircleInSquare` 的 Tester 已加跨进程日志锁 |
| `--no-gate` | 关闭“某等级未达标则跳过后续等级”的官方门控模拟，跑完指定范围 |
| `--score-mode practical\|readme` | 选择得分公式：默认 `practical` 使用 $e^{-tr}$；`readme` 严格按 README 公式输出 |
| `--cxx/--std/--flags/--extra-src` | 指定编译器、标准、编译参数及额外源码/头文件目录 |
| `--dry-run` | 只打印将执行的命令行，不实际运行 |

- 运行日志写入 `PackUnequalCircleInSquare/Submission/<exe>/run.log`（每次运行前旧日志会备份为 `run.log.prev`，`--keep-log` 可保留追加）；
- 汇总结果写入 `Results/PackUnequalCircleInSquare/<exe>-<时间戳>.json` 与同名 `.csv`，包含逐实例可行次数、最好结果、差距、得分与平均耗时；
- 单算例模式为 `<exe> <secTimeout> <seed> <instanceName> <bestKnown> < Data/<instanceName>`，退出码与超时状态用于判定运行是否有效。

### 其他工具

| 文件 | 作用 |
| --- | --- |
| `tools/README.md` | `npbench.py` 与实验脚本的详细说明 |
| `tools/run_lab1.bat` / `tools/run_lab1-AC.bat` | P0 消融实验的批量运行入口（依赖本地 `lab1-*` 分支） |
| `tools/analyze_lab1.py` / `tools/analyze_ac.py` | 读取归档的 P0 日志，生成分层/配对分析表与聚类 bootstrap 结果（需要 `numpy`、`pandas`） |

> P2 消融实验脚本位于 `docs/alg1-p2-ablation-data/scripts/`，包括离线探针、变体构建、阶段运行与分析工具，常用入口见上文“快速开始”中的 `run_all_stages.py`。


## 提交要求

- 将算法**源代码**打包为**单个压缩包**提交, 满足以下要求.
  - 压缩包大小 5 MB 以内.
  - 基于最新版 SDK 开发.
  - 各级子目录内所有 `*.cpp`,  `*.cc`,  `*.h`, `*.hpp`, `*.c` 文件自动参与编译 (建议打包问题名称下 `Src` 目录或直接上传单个 `.cpp` 文件).
    - 不需要 `CMakeLists.txt`/`makefile`/`.vcxproj`/`.sln` 等项目配置文件.
    - 仅支持可直接编译所有源码的第三方库 (如 header-only 库), 依赖额外编译选项配置或静态库会导致自动编译失败.
    - 根目录将被设为附加包含目录 (`-I` 选项), 包含自行编写的头文件时使用从根目录出发的相对路径.
    - 禁止使用文件 I/O, 目录操作, 多进程, 网络通信, 键鼠控制, 系统设置及其他操作系统 API/ABI.
      - 禁止包含 `fstream`, `filesystem`, `Windows.h` 等头文件以及使用其中的函数或定义同名函数.
        - 包含上述头文件的文件亦不允许被包含 (模板文件除外), 例如 SDK 中的 `Util.h`.
        - 平台不强制禁止使用多线程, 但测试使用了占用所有 CPU 核心的线程池, 一个 `solveXxx()` 函数内开多个线程只会算得更慢.
  - 在指定的入口函数实现算法, 并调用 SDK 模板文件提供的接口进行超时判断和最优解记录等操作.
    - 确保所有代码中仅有唯一的 `main()` 函数.
    - 在 `solveXxx()` 中实现求解算法.
    - 必须使用 `restMilliSec() > 0` 判断是否超时, 任意个测试用例超时直接提前终止后续算例的测试, 判定为无效提交.
    - 使用传入 `solveXxx()` 函数的随机种子 `seed` 初始化随机数发生器.
    - 使用传入 `solveXxx()` 函数的函数对象 `reportNewOptima()` 向判题程序报告找到的最优解.
  - 一般规范性要求.
    - 可重入 (可在同一线程内反复调用而不会出现数据初始化错误或内存泄漏).
    - 可并发 (可在同一进程内的多个线程同时运行多个算法求解实例而互不干扰, 满足此要求一般不能有全局的非只读变量).
    - 可伸缩 (数据结构可以根据算例规模动态申请内存, 而非根据预先指定的编译期常量进行内存分配).
    - 易兼容 (禁止定义与 C++ 标准库或常见系统 API 同名的函数/类型/变量/常量).
    - 跨平台 (仅依赖 C++ 标准中的特性).


## 评分规则

设算例集为 $I$.
某解题者某次提交了算法 A.
算例 $i \in I$ 上所有解题者求得的最优解目标函数值为 $b(i)$.
算例 $i \in I$ 上算法 A 求得的最优解目标函数值为 $o(i)$.
若 $b(i)$ 为 0, 则修正目标函数值 $b(i) = b(i) + 1, o(i) = o(i) + 1$ 以避免除零错误.
则算例 $i \in I$ 上算法 A 与所有解题者的最优解目标函数值绝对差距为 $g(i) = |o(i) - b(i)|$, 相对差距为 $r(i) = g(i) / b(i)$.
另设衰减参数 $t = 1$, $e$ 为自然对数.
则算法 A 在算例 $i \in I$ 上得分为 $f(i) = 1 - e^{-t \cdot r(i)}$.
算法 A 在所有算例上的总得分为 $f = \sum_{i \in I} f(i)$.

排行榜上排序时, 若两个算法总得分持平, 则比较总计算时间, 越短排名越靠前.
若总计算时间差距在 $10 |I|$ 秒内, 则提交时间越早排名越靠前.


## 温馨提示

- SDK 使用.
  - 本地测试.
    - 在 `SDK 根目录/问题名称/Submission/` 目录下创建与编译生成的可执行文件同名目录, SDK 会在该目录内生成 `run.log` 文件, 记录有每次运行的情况 (同测评系统中 "我的提交" 页面的运行日志).
      - 例: SDK 根目录为 `NPBenchmark-SDK/`, 问题为 `PCenter`, 生成的可执行文件为 `NPBenchmark-SDK/PCenter/pcp.exe`, 则可在 `NPBenchmark-SDK/PCenter/Submission/pcp/run.log` 找到运行日志.
    - 修改 `SDK 根目录/问题名称/Data/0.Baseline.txt` 文件可以控制测试哪些算例, 每个算例重复测试多少次, 以及每个算例的求解时间上限.
      - 该文件各列分别表示: 难度等级, 算例名称, 重复测试次数, 进入难度等级要求的与最优持平的最少测试次数, 求解时间上限, 已知最优目标函数值.
      - 删除某行将在批量测试中跳过对应算例.
- 平台使用.
  - 测评系统会进行安全检查, 其中一项检查基于关键字匹配, 而标准库和系统 API 使用了 `open` 和 `remove` 等常见词, 易产生误判.
    - 正常情况应避免在用户代码中定义与标准库和系统 API 同名的函数或类型.
- 学术诚信要求.
  - 所有提交的代码均有完整记录, 严禁使用作弊手段刷榜.
    - 禁止查表输出预先算出的最优解或作为初始解.
    - 禁止查表使用预先算出的最优目标函数值.
    - 禁止针对每个/个别测试用例分别使用针对性策略或参数设置.
      - 针对一类测试用例的具备泛化性的特征 (规模大小, 图的稠密度, 图直径等) 采用不同策略不受限制.
