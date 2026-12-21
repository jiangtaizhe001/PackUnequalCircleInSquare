# 论文机制移植清单（A–E）

本文把 `paper/` 目录下三篇论文中**可移植到本 SDK** 的五个机制整理成一份可执行的改造清单：
每个机制写明论文出处与原文参数、我们的现状（精确到函数与行号）、缺口、改造方案、验收标准与风险。

- 现行算法主干见 [alg1.md](alg1.md)、[alg1-opt.md](alg1-opt.md)。
- 现行精修链路见 [alg1-exact-polish.md](alg1-exact-polish.md)。
- 大规模实例（$n\ge9$ / $n\ge32$）的增量优化机制见 [alg1-large-n.md](alg1-large-n.md)。
- 本文不重复上述文档，只回答"论文里有什么、我们还缺什么、按什么顺序补"。

文中"现状基线"指 commit `217d5b2`（2026-12-07）的代码，实测数据取自 2026-12-14 的重跑（源码未变，仅重新编译）：

| 指标 | 实测 | 说明 |
| --- | --- | --- |
| 等级 0 | **14/20** | n5s 5/5、n5i 4/5、n6i 5/5、**n6s 0/5**（2.87e-10 ~ 8.03e-10） |
| 等级 1 | 0/30 | 相对差距 0.065%（n8s）~ 2.7%（n9i / n15i） |

该基线的等级 0 存在精修误差，等级 1 的差距主要体现为接触拓扑采样不足。论文 1 和 2 用重叠罚函数做容器调整，为机制 A 提供了参考。论文 3 的解析空隙和离散重排用于机制 E。

---

## 0. 速览

| 编号 | 机制 | 论文出处 | 解决的问题 | 现状 | 预期收益 | 成本 | 依赖 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **A** | 罚函数子问题解到收敛（`‖g‖∞ ≤ 1e-13`） | 论文1 §4.2、§4.5 算法5；论文2 §3.5 | 等级 0 精度地板 | **已实现（2026-12-14）** | **等级 0 精度达标**（特定种子 20/20；10 s 下 n6s 受盆地采样影响，见 §1.6） | 1 天 | 无 |
| **B** | 两阶段局部优化（粗 1e-2 全对 → 细 1e-13 邻接表） | 论文2 §3.2 | 大 n 的精修成本 | **已实现（2026-12-15，固定尺度能量 L-BFGS）** | 大 n 的局部优化从全圆对降为邻接表 | 0.5 天 | 独立能量梯度 |
| **C** | 能量口径阈值接受（`ΔE < ThE`，自适应） | 论文1 §4.4 算法4；论文2 §3.4 | 等级 1 跨盆地 | **已实现（2026-12-14/15，探针版 + 完整版 + 主循环时间片）** | 主循环接受 + 时间片/尾段固定尺度能量搜索 | 1 天 | 独立能量函数/梯度 |
| **D** | SRP 序贯随机扰动（小扰动 + 短程梯度） | 论文1 §4.3.2 算法3 | 等级 1 跳出浅盆地 | **已实现（2026-12-15）** | 在完整 C 阈值搜索中与 URP 自适应切换 | 1 天 | 独立能量梯度 |
| **E** | 接触图/空隙 + 跳移/交换/循环移位 | 论文3 §c、§e、§g | 等级 1 拓扑 | **已实现（2026-12-14；2026-12-17 补上 V2、χ、分类批量跳移与双跳）** | 等级 1 命中 1/30 → 2/30（单跳版本同种子）；P0 版本另行记录 | 3–5 天 | 无 |

依赖一栏很重要：C 现在有两部分。主循环使用"可行解 + 探针尺度"的探针版；主循环结束后预留一小段时间运行
完整版（固定容器尺度、允许 $E>0$ 中间解、独立 L-BFGS 局部优化）；主循环出现停滞时还会以时间片方式运行完整版。
两部分都只调用 `namespace energy` 的
独立实现，不调用 A 的 SUMT 罚函数。D 在完整 C 的固定尺度阈值搜索中与 URP 自适应切换，同样只使用
`energy` 的解析梯度；它不需要再开一套罚函数。A、B、E 都可以独立落地。

---

## 1. 机制 A：高精度罚函数子问题

### 1.1 论文做法

论文1 §4.5（算法 5）与论文2 §3.5 是同一套 SUMT/罚函数容器调整：

$$
U_\lambda(X,L)=\frac{L^2}{\lambda}+E(X,L),\qquad
E=\sum_{i<j}l_{ij}^2+\sum_i\sum_{w}l_{iw}^2
$$

其中 $l$ 是重叠深度（圆-圆、圆-容器边），$L$ 是容器尺寸，$\lambda$ 是罚因子。

下表“我们的实现”列记录改造前基线（commit `217d5b2`）；改造后的实际实现见 §1.5。

| 论文明细 | 论文1（PBTS） | 论文2（IDTS） | 我们的实现 |
| --- | --- | --- | --- |
| 目标 | $L^2/\lambda+E$ | $R^2+\rho E$ | $1/(\lambda s^2)+E_{\mathrm{unit}}$，其中 $E_{\mathrm{unit}}$ 是单位正方形上的能量 |
| 罚因子起点 | $10^6$ | $10^6$ | `sumtLambdaInit = 1e6` |
| 每轮倍率 | ×5 | ×10 | `sumtLambdaFactor = 10` |
| 轮数 | $K=15$ | $Q=10$ | `sumtRounds = 10` |
| **每轮内层求解** | **L-BFGS（Hager–Zhang 线搜索），`‖g‖∞ → 1e-13`** | 同左 | LM 迭代上限 12 次 |
| 近可行与复核 | $E<10^{-25}$ | $E_R<10^{-25}$ | `norm2 <= 1e-28` 是历史 LM 内层停机条件；上报用 `capScale` 和 `verify` |

物理重叠能量满足 $E_{\mathrm{phys}}=L^2E_{\mathrm{unit}}$。因此论文 1 的目标直接换算后为
$L^2(1/\lambda+E_{\mathrm{unit}})$；代码对单位正方形能量采用固定权重，见 [精修目标](alg1-exact-polish.md#21-第一段sumt显式压缩容器)。
基线以残差和迭代上限控制 LM 停机，当前版本另使用梯度容差，见 §1.5。
论文1 §4.2 原文："本文采用的 L-BFGS 使用 Hager 和 Zhang（2005）提出的线搜索方法，多数情况下能使目标函数梯度 $g$ 的最大范数 $\|g\|_\infty$ 达到 $10^{-13}$ 的高精度。"

### 1.2 精度上限的估算

$U_\lambda$ 的驻点条件（只对 $s$ 求导）：

$$
\sum_k e_k T_k=\frac{1}{\lambda s^3}
$$

在 $\lambda=10^{15}$、$s\approx 0.5$、$\sum_k T_k\approx n$（$n=6$ 时约 6）处，
右侧 $=1/(10^{15}\cdot 0.125)\approx 8\times10^{-15}$，于是残余重叠

$$
e_k \approx \frac{8\times10^{-15}}{6}\approx 1.3\times10^{-15}
$$

这是示例参数下的局部重叠量级估算。最终边长误差还取决于实际收敛程度、局部接触结构、报告余量和基准精度。

### 1.3 改造前的现状（基线 commit `217d5b2`）

`fit::minimizeAugmented`：

1. 每轮最多 `sumtInnerIter`（默认 **12**）次迭代，达到次数即返回；
2. 用**正规方程** $H=J^\mathsf{T}J+\mu I$，再用高斯消元求解，
   条件数被平方，病态接触结构下有效位数损失一半；
3. 对 $s$ 的单步变化加了 **5% 信赖域**；
4. $\mu$ 跨轮继承，初值 $10^{-4}$，下限 $10^{-14}$。

`fit::exactPolish` 最终的 $s$ 取各阶段 `capScale` 的最大值，
再乘 $(1-\texttt{reportSink})$（`1e-12`）。

### 1.4 证据：结果对"迭代次数"敏感 = 没收敛

2026-12-14 在同一组种子（1596800666–670）、n6s + n6i、时限 10 s 上做单变量 A/B：

| 版本 | n6s（4 个正确构型 seed） | n6i |
| --- | --- | --- |
| 基线（rounds 10 / inner 12 / contact 6） | +3.96e-10 … +7.92e-10 → **0/5** | −5.62e-12 ×5 → **5/5** |
| 只把 `sumtInnerIter` 提到 24 | **+5.25e-11 → 3/5** | +6.3e-12 … +8.1e-10 → **1/5** |
| 再叠加 `sumtRounds=14`、`contactIter=40` | 与上一行**逐位相同** | 与上一行**逐位相同** |

三条推论：

1. 唯一有效的是**内层迭代数**；$\lambda$ 超过 $10^{15}$（浮点噪声）与 `contactIter` 加大**完全无效**；
2. 提高内层迭代只是**把误差搬了个位置**（n6s 变好、n6i 变坏），说明落点由"停在哪一次迭代"决定；
3. 基线里 n6i 五个种子给出**逐位相同**的结果，提高迭代后变成五个不同值——
   这是"精修没有唯一收敛目标"的直接症状，而不是随机性。

### 1.5 改造方案（已实现，2026-12-14）

目标：让每个 $\lambda$ 子问题真正**收敛**，而不是跑到次数上限。

已落地的改动（`PackUnequalCircleInSquare.cpp`）：

1. 新增 `fit::solveLeastSquares`：Householder QR 解堆叠系统 `[J; sqrt(mu) I] d = [-r; 0]`，
   替换原来的 `J^T J + mu I` 正规方程（`solveLinear` 仍保留给 `refine` / `solveContacts`）；
2. `minimizeAugmented` 的停止判据改为**梯度容差** `‖J^T r‖∞ ≤ sumtGradTol (1e-13)`，
   `sumtInnerIter` 由 12 提到 60 并降级为"保险丝"；
3. 步长回溯（最多 12 次折半），$\mu$ 下限由 $10^{-14}$ 放宽到 $10^{-16}$；
4. 5% 的 $s$ 信赖域只在**重叠能量 > 1e-10**（即可行性还差得远）时生效，收敛后期放开为 50% 上限；
5. `reportSink` 由 `1e-12` 降到 `1e-13`。

> P1/P2 说明：`useSumtLbfgs = true` 的默认路径改用 L-BFGS 求解 SUMT，P2 起使用 Hager–Zhang
> 近似 Wolfe 线搜索与按位移维护的邻接表，见 [alg1-large-n.md §6–§7](alg1-large-n.md#6-p1-落地2026-12-18)；
> 上面的稠密 LM 路径仍在 `useSumtLbfgs = false` 时保留。

当前 LM 子问题的步骤如下。`mu` 由外层初始化为 $10^{-4}$，在相邻罚因子轮之间保留。

~~~text
minimizeAugmented(x, a, lambda, mu, deadline):
    for 至多 sumtInnerIter 轮，且还有时间:
        计算残差 r、雅可比 J、‖Jᵀr‖∞
        if ‖r‖² <= 1e-32 或 ‖Jᵀr‖∞ <= sumtGradTol:
            break
        d ← 用 Householder QR 求堆叠最小二乘 [J; sqrt(mu) I] d = [-r; 0]
        if QR 求解失败:
            mu ← 10 * mu
            若 mu > 1e8 则退出，否则继续
        由 ‖r‖² 减去容器项残差平方得到重叠能量
        按比例缩放整步：重叠能量 > 1e-10 时 |d.s| 上限为 0.05*s，否则为 0.5*s
        从完整步开始回溯，最多检查 12 个步长，要求 s > 1e-8 且残差平方和严格下降
        if 找到下降步:
            接受新状态，并令 mu ← max(0.3 * mu, 1e-16)
        else:
            mu ← 10 * mu
            若 mu > 1e8 则退出
~~~

要点与备选：

| 项 | 做法 | 理由 |
| --- | --- | --- |
| 停止判据 | `‖Jᵀr‖∞ ≤ 1e-13`；当前实现另以残差平方 `≤1e-32` 或 `sumtInnerIter` 次数上限作保险丝（未实现相对步长判据） | 论文口径；代码以梯度容差为准 |
| 线性代数 | Householder QR 解堆叠最小二乘 | 避免 $J^\mathsf{T}J$ 条件数平方 |
| 线搜索 | 检查最多 12 个步长，接受残差平方和严格下降的试探步 | 机制 C 的独立 L-BFGS 使用 Armijo |
| 信赖域 | 重叠能量大于 $10^{-10}$ 时尺度变化上限 5%，其余情况上限 50% | 通过缩放整步控制尺度变化 |
| 收尾 | 保留 `refine` / `solveContacts` / `capScale` 兜底，取最大 `cap` | 兼容现有 A/B 开关 `useSumtPolish` |
| 报告余量 | `reportSink` 由 `1e-12` 降到 `1e-13` | 否则 1e-12 相对余量自身就占门限 9%（$L\approx9$） |

> 实现提示：论文1 致谢中说明 L-BFGS 源码由 Hager 教授公开（<https://people.clas.ufl.edu/hager/software/>），
> 可作为 two-loop 与 Hager–Zhang 线搜索的参考实现；使用前需自行确认许可证。

### 1.6 实测结果

同一组种子（1596800666–670）、`--timeout 10`、`--levels 0`：

| 算例 | 改造前（2026-12-14 基线） | 改造后 | 达标 |
| --- | --- | --- | --- |
| n5s | 2.96e-11（5/5） | **2.42e-11**（5/5） | ✓ |
| n5i | 2.24e-11（4/5，一个 seed 1.14e-10） | **3.08e-11**（5/5） | ✓ |
| n6i | 5.62e-12（5/5） | **1.10e-11**（5/5） | ✓ |
| n6s | 2.87e-10 … 8.03e-10（**0/5**） | **4.77e-11**（10 s 下 4/5；30 s 下 5/5） | ✓ |

两个关键现象：

1. **正确盆地下值不再随种子和时限漂移**：四个算例在回到同一盆地时，10 s 与 30 s、不同种子下给出
   逐位相同的报告结果（改造前 n6s 的偏差随种子在 2.87e-10 ~ 8.03e-10 之间变化）。
   n6s 在 10 s 下仍可能落入次优盆地，见 §1.7 的历史记录。
2. 基准文件保留 10 位小数。四个算例的有符号差值 +2.42e-11 / −3.08e-11 / −1.10e-11 / +4.77e-11
   均落在舍入到 10 位小数的半个单位内。用该基准无法从这些差值单独推断实际精修误差。

换一组种子（`--seed 777`）复测：等级 0 **20/20**。
等级 1 抽查（n7s、n7i 各 1 seed）与改造前同级（0.777% / 0.539%），无退化。

> 说明：20/20 是特定种子与时限下的实测；10 s 时限下 n6s 仍可能落入次优盆地（见 §1.6 已知残余），因此单次等级 0 通过并非确定保证。

### 1.7 验收

- 按 [精修文档 §8](alg1-exact-polish.md#8-验证方法判据与实测) 固定种子和时限。等级 0 要求 20/20 次可行且 $L\le L_{\mathrm{ref}}+10^{-10}$，同时记录逐次绝对边长差作为诊断数据。
- 对照精修效果时比较同一盆地的结果。随时限改变而进入了不同盆地的运行，单独用于衡量搜索质量。
- 等级 1 记录官方逐次命中数和相对差距，并与同种子基线对照。`useSumtPolish=false` 用于比较本版本的残差 LM 回退路径。

> 历史观测中，n6s 在 10 s 下仍有机会落进边长约 9.3252 的次优盆地。三组样本分别命中 4/5、5/5、2/5，合计 11/15；30 s 的一组样本为 5/5。
> 若把 11/15 当作单次命中率，并假设独立同分布、其余等级 0 算例均命中，则估算整级通过率约为 $(11/15)^5=21.2\%$。样本量有限，记录中应保留各组实际命中数。
> 同一组种子下，把 `restartLimit` 从 30 降到 10 仍是 4/5，失败种子由 …667 换成 …670。

---

## 2. 机制 B：两阶段局部优化

### 2.1 论文做法

论文2 §3.2（本论文的关键加速组件）：

```text
TPLocalOptimization(X, R):
    X = LBFGS(FullEnergy(E_R), X, grad_tolerance=1e-2)      // 第一阶段：全圆对，低精度
    neighbors = {(i,j): dist(p_i,p_j) < d_cut}, d_cut = 4.0  // 单位圆半径为单位
    X = LBFGS(EnergyOn(neighbors, all_boundary_terms),
              X, grad_tolerance=1e-13)                        // 第二阶段：邻接表，高精度
```

第一阶段只求"大致进入局部结构 + 建立可靠邻接关系"，第二阶段在固定邻接表上做高精度优化。
论文在 $N=1000$ 上测得单次约 3 s 对标准单阶段 19 s（**6.3 倍**）。

### 2.2 落地实现（2026-12-15）

机制 B 是对固定容器能量 $E_R$ 的两阶段局部优化。当前完整版 C 本来就用 `energy::minimizeOverlap`
（L-BFGS）做每候选的局部优化，因此 B 直接接在这个 L-BFGS 上，而不是改 A 的稠密 SUMT/LM：

1. 新增 `energy::minimizeOverlapTwoStage`（[cpp:564](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L564)）。
2. 第一阶段：用 `minimizeOverlap` 在全圆对能量上跑到粗梯度容差
   `twoStageCoarseGradTol = 1e-2`（绝对值，不乘 $s_T$），得到大致局部结构与可靠邻接关系。
3. 构建邻接表：对每个 $i$ 只保留 $j<i$ 且
   $\|p_i-p_j\| < \texttt{twoStageDCut}\cdot s_T$ 的圆对，默认 `twoStageDCut = 4.0`。
4. 第二阶段：`minimizeOverlap` 只对邻接圆对加**全部四面墙**做高精度 L-BFGS，
   梯度容差 `twoStageFineGradTol = 1e-13`（绝对值，不乘 $s_T$）。
5. 返回前重新计算一次**全圆对**能量（[cpp:369](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L369)），
   如果全量能量高于邻接表能量，说明出现了表外重叠，用剩余预算做全圆对优化。最终保留全量能量
   较低的布局，候选上报前经过 `exactPolish` 和 `verify`。
6. 当前代码中两阶段容差直接按绝对梯度使用；单阶段路径使用 `energyGradTol * s_T`（见 §7 的单位说明）。

### 2.3 接入位置与边界

- 触发条件：`useTwoStageLocal = true` 且 $n\ge\texttt{twoStageMinCircles}$，默认 `twoStageMinCircles = 32`。
  对等级 0/1（$n\le15$）完全不走该分支。
- 接入点在 `basin::fullEnergySearch` 的 `localMinimize` lambda（[cpp:2123](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2123)），
  即完整版 C 的固定尺度能量搜索内部。
- A 的 `fit::exactPolish` 仍使用原来的全圆对稠密 LM；`exactMaxCircles = 40` 的限制也未改动。
  B 优化的是论文 §3.2 原本对应的固定容器 $E_R$ 局部优化器，而不是 SUMT 的稠密线性代数。
- 邻接表在第二阶段固定；论文也承认"后期邻居通常不再变化"没有证明，所以最后仍用全量能量与
  `capScale`/`verify` 复核。P2（2026-12-20）起细阶段按圆心位移/几何余量在求值前重建邻接表，
  并与 SUMT 共用 Hager–Zhang 线搜索，见 [alg1-large-n.md §7](alg1-large-n.md#7-p2-落地2026-12-20)。

### 2.4 风险

- `twoStageDCut` 以当前尺度 $s_T$ 为单位；换成论文的单位圆尺度必须按第 7 节换算。
- 粗阶段只到 `1e-2`，邻接表依赖此时的圆心位置；若粗阶段尚未进入稳定局部结构，可能漏掉后期才靠近的圆对。
- 第二阶段用邻接表加速，但 A 的深 SUMT 并未因此获得同样的加速；大 $n$ 的完整精修仍受
  `exactMaxCircles` 限制。

---

## 3. 机制 C：能量口径的阈值接受（已实现：探针版 + 完整版 + 主循环时间片）

### 3.1 论文做法

论文1 §4.4 算法 4、论文2 §3.4 算法 3 是同一套动态阈值接受，作用于**固定容器下的重叠能量** $E_L(X)$：

```text
ThE = 1e-4, Na = Nr = 0
loop:
    Y = Perturb(X); Y = LocalOptimization(Y)
    dE = E(Y) - E(X)
    if dE < ThE and dE != 0: X = Y; Na += 1
    else:                    Nr += 1
    ThE = (Na > rho*Nr) ? mu*ThE : ThE/mu
```

| 参数 | 论文1 | 论文2 |
| --- | --- | --- |
| 初始阈值 `ThE` | $10^{-4}$ | $10^{-4}$ |
| 阈值乘除因子 $\mu$ | 0.6 | 0.75 |
| 期望接受率 $\rho$ | 0.5 | （用 $N_a>N_r$） |
| 终止 | 连续 `MaxIter=400` 轮无改进，或 $E<10^{-25}$ | 迭代 `MaxIter=1000`，或 $E<10^{-25}$ |

注意这不是模拟退火：**没有** $\exp(-\Delta E/T)$ 的概率接受，阈值本身承担了"允许变差的幅度"。

### 3.2 主循环的探针版接受（2026-12-14）

旧版 `basin::hop` 的接受逻辑用**相对边长** $\Delta=s_{\text{cur}}/s_{\text{cand}}-1$：
$\Delta<-\texttt{acceptTol}$ 时接受，或满足
`allowWorsening && acceptTol < Δ && Δ ≤ θ && L_cand ≤ (1+θ_max)L_best` 时有限恶化接受，`θ_max = 0.005`。
阈值反馈结构本来就与论文一致（接受/拒绝累计计数、×0.75 或 ÷0.75、截到 $[10^{-5},5\times10^{-3}]$），
差异只在度量：论文用固定容器下的能量，我们用可行解的边长。

本次改造保留硬球搜索和现有 `compact` / A / E 链路，只替换接受准则：

1. 新增**独立**的 `energy::overlapEnergy(p, a, s)`（[cpp:421](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L421)），
   直接累加所有圆对和四条墙的 $\max(0,\text{重叠})^2$。它**不调用** A 的
   `fit::buildPenalty` / `fit::penaltyNorm2`，A 的罚函数也不调用它；两套实现只共享数学定义。
2. 对每个通过 `verify` 的候选，令评估尺度 $s_e=(1+\texttt{energyProbe})s_{\text{cur}}$
   （默认 `energyProbe = 0.01`），在同一尺度下计算
   $\Delta E=E(s_e;Y)-E(s_e;X)$。
3. 接受条件：候选尺度严格改善（$s_{\text{cand}}>s_{\text{cur}}+\texttt{acceptTol}$）时直接接受；
   否则允许 `allowWorsening` 时按
   $\Delta E<Th_E$ 且 $\Delta E\ne0$ 接受。严格改善直接接受，是因为本问题的真实目标是 $s$，
   探针能量只是固定容器下的替代度量，不能反过来拒绝更好的可行解。
4. 阈值取无量纲形式 $Th_E=\texttt{energyTheta}\cdot s_e^2$；`energyTheta` 初值 $10^{-4}$，
   乘除因子 0.75，期望接受率参数 $\rho=0.5$，截到 $[10^{-6},10^{-2}]$，重启时复位。
   这些默认值来自论文 2/1 的参数起点，并按第 7 节做了长度平方的归一化。
5. `Params::useEnergyAcceptance` 默认 `true`；置 `false` 即回到旧的边长阈值接受，便于 A/B 对照。

探针版仍只把通过 `verify` 的可行布局作为候选，因此不改变现有报告安全门；
它改变的是"什么样的可行候选可以成为下一次跳跃的起点"。

### 3.3 完整版：外层多起点 + 固定尺度能量阈值搜索（2026-12-14，2026-12-17 改为 P0 实现）

完整版在 `basin::fullEnergySearch`（[cpp:2521](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2521)）中实现。
它不再要求中间布局可行，流程如下：

1. 固定目标尺度直接取当前最好可行解的尺度 $s_T=\texttt{best.s}$。阈值搜索只在这一当前最好容器中
   重新采样接触拓扑；容器收紧交给搜索后的调整步骤，不再用 `energyTargetStep*` 递增试探。
2. 每次调用的首个外层试探先从 `best.p` 暖启动；若未产生经复核的改进，后续外层试探以
   `energyRandomStartProb`（P0 起默认 1.0）使用独立随机圆心。随机圆心按各圆的墙内区间均匀采样，允许圆对重叠。
   固定 $s_T$ 下用独立的 L-BFGS
   (`energy::minimizeOverlap`，[cpp:443](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L443))
   最小化重叠能量，得到当前能量 $E$。单阶段路径使用 $10^{-13}s_T$ 的梯度容差。
3. 内层用 URP 或 SRP 扰动当前圆心，再局部最小化得到 $Y$。URP 的坐标幅度为 `energyPerturb * s_T`。
   按 $\Delta E<Th_E$ 且 $\Delta E\ne0$ 的规则接受，用接受与拒绝计数调节
   `energyTheta`。这里允许 $E(Y)>0$ 的状态成为当前解。
4. $E\le\texttt{energyFeasibleTol}\cdot s_T^2$ 只用于提前结束内层搜索，不再作为唯一成功条件。
   一次固定尺度搜索结束后，对 `result.p` 计算 `capScale`；若搜索达到内层可行阈值
   `result.feasible` 或 `capScale > best.s`，在总预算仍有剩余时立即调用深精修
   `fit::exactPolish(...deep=true)` 做容器调整（SUMT + 接触方程；$n>40$ 时按该函数的规模门限
   只保留紧致计价）。调整后仍严格改善且通过 `verify` 才更新并上报 `best`，所以 $E>0$ 的中间布局
   也可能提供可行改进。若本轮刚好在时间用尽时返回，仍先做廉价的 `capScale` 计价、`verify` 与
   上报，不丢弃最后状态。
5. 调整成功就重置外层，下一轮从新 `best` 暖启动；调整失败就切换 URP/SRP，再取一个新的独立随机起点。
   内层搜索的每轮仍受 `restMilliSec()>0` 硬限制；对 $n\ge32$，每次外层试验的搜索默认最多用本次
   C 时间片基数的 25%（`energyTrialBudgetFraction`，下限 `energyTrialMinMs=40` ms），给独立随机
   起点留出多次机会；$n<32$ 不设单次上限。
6. 固定尺度 DTS 预算按 $n$ 自适应：$n\le8$ 保持 `energyInnerIter=40`、`energyInnerNoImprove=20`；
   $n=9..32$ 线性增至 `energyInnerIterMax=1000`、`energyInnerNoImproveMax=400`；
   剩余预算短于 `energyAdaptiveMinTimeMs=200` 的时间片也沿用 40/20。

实现边界：

- 初始压密后，`useFullEnergySearch` 开启且剩余搜索时间超过 1000 ms 时，从扣除深精修余量后的预算
  中预留尾段：$n\le8$ 为 `energySearchFraction = 0.05`（**5%**），$n\ge9$ 取
  `energyLargeSearchFraction = 0.25`（**25%**）。主循环时间片的累计上限为同一预算基数的
  **10%**（`energyBurstBudgetFraction = 0.10`）。
- 主循环连续失败达到 `energyBurstEveryFailures`（默认 10）的倍数时触发一次 C 时间片，
  单次最多 `energyBurstMs = 80` ms，并从累计的 burst 预算中扣除；如果时间片改进了 `best`，
  就把 `current` 同步到新的最好解，并重置失败与空隙计数、接受和拒绝计数、算子和阈值。
- 时间片受 `mainTimeLeft` 限制，因此不会吃掉尾段保留（$n\le8$ 为 5%，$n\ge9$ 为 25%）；尾段的 SRP 与 L-BFGS 仍有独立截止时间。
- 固定尺度部分只使用 `namespace energy` 的能量、解析梯度和 L-BFGS。容器调整是另一阶段：
  外层循环在搜索得到近可行/更好候选后调用 A 的 `fit::exactPolish(...deep=true)`；其 SUMT 子问题使用
  `fit::minimizeAugmented` 和 `capScale`/接触方程收尾。两套能量公式和罚函数仍保持独立，不互相调用。
- 报告安全门不变：完整版允许不可行中间解，但只有 `verify` 通过的可行布局才会被上报。
- 参数起点按论文：$ThE_0=10^{-4}$、$\mu=0.75$（论文2；论文1 为 0.6）、$\rho=0.5$，按 $\texttt{energyTheta}\cdot s_T^2$ 换算实际接受阈值。

初步结果（`--no-gate`）：

- 等级 0 仍为 **20/20**，数值与改造前一致。
- n7s 的 seed `1194224040..44`：增强前为 **1/5** 达到 10.6980378204；只加入主循环 C 时间片和
  `capScale` 闸门时仍为 **1/5**；再加入按概率随机重启后为 **5/5**。
- seed `1596800666`、n7..n9 各 3 次：总分从 SRP 版本的 5.9880 提升到 **5.9930**，
  n7s 为 3/3 最优、n8s 为 2/3 最优，n9i 最好值 9.986501。

这些仍是局部样本结果；更完整的 level1 验收应重新跑 18 个算例 × 5 次，并同时记录平均相对差距和逐次命中数。

### 3.4 风险

- 完整版允许不可行中间解，但 `verify` 仍是唯一的报告安全门；任何优化路径都不得绕过它。
- 能量阈值与半径、容器尺度耦合，跨 $n$ 复用同一常数会失真，需要按 $s_T^2$ 归一化；
- 完整版依赖随机扰动幅度、固定尺度和 L-BFGS 收敛质量；这些参数是按当前单位正方形模型标定的，
  换成论文的单位圆尺度不能直接照抄；
- 独立能量函数和梯度都是 $O(n^2)$ 的；每个内层候选都要做一次局部优化，大 $n$ 时应按预算限流；
- 尾段 5%/25% 加主循环 10% 的时间片预算是主搜索与完整版之间的直接权衡：比例过大可能挤掉主循环的晚期改进，
  这些默认比例应按实例规模和时间上限重新标定；
- `capScale` 闸门提取的是"圆心布局可行"而非"目标尺度下零能量"，所以必须经过真正的深调整和
  `verify` 才能上报；不能把内层 $E>0$ 的状态直接当作解；
- 随机重启会让部分目标尝试从高能量随机装填开始，若预算太小可能来不及局部收敛，因此它只适合在
  C 的时间片和尾段中使用。

---

## 4. 机制 D：SRP 序贯随机扰动（已实现）

### 4.1 论文做法

论文1 §4.3.2 算法 3 给出 SRP 的完整伪代码：

```text
SRP(X, n, eta, Imax, m, sigma, beta):
    I = 0
    while I < Imax:
        for i in 1..n: X[i] += eta * rand(-1, 1)        // 小扰动
        for m' in 1..m:                                  // 短程梯度下降
            g = gradient(E, X)
            for i in 1..n: X[i] -= sigma * eta * g[i] / ||g||
        eta *= beta
        I += 1
```

| 参数 | 取值 | 说明 |
| --- | --- | --- |
| $I_{\max}$ | 50 | 外层小扰动轮数 |
| $m$ | 5 | 每轮梯度步数 |
| $\sigma$ | 4.0 | 步长系数 |
| $\beta$ | 0.99 | 扰动强度衰减 |
| $\eta_0$ (URP) | 0.8 | 均匀随机扰动强度（以单位圆半径为尺度） |
| $\eta_{\min}/\eta_{\max}$ | 0.2 / 0.45（PECS） | SRP 强度区间 |
| 周期 $T$ | 72 | $\eta(t)=\eta_{\min}+\frac{\eta_{\max}-\eta_{\min}}{2}[1+\sin(2\pi t/T)]$ |

论文的消融（图 7）显示 SRP 与 URP **互补**：$N=72$ 的 PESC 上 SRP 成功率很快到 100%、URP 恒为 0；$N=194$ 的 PECS 上正好相反。
因此论文让二者**自适应切换**：本轮没有改进最好解就切换扰动类型（论文1 算法 1 第 24–26 行）。

### 4.2 落地实现（2026-12-15）

主循环的 `basin::randomPerturb` 仍然是"缩小尺度后要求可行"的起点生成器，它不是论文固定容器意义下的 URP；
机制 D 落在完整版 C 的固定尺度阈值搜索里，因为那里才有论文的 $E_L(X)$ 与 `ΔE < ThE` 接受规则。

1. 新增独立的 `energy::sequentialRandomPerturb`（[cpp:599](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L599)）：
   每轮对 $2n$ 个圆心坐标加均匀小扰动，再执行 $m$ 步归一化梯度下降
   $X\leftarrow X-\sigma\eta s\,\nabla E/\|\nabla E\|$，随后 $\eta\leftarrow\beta\eta$。
   梯度由 `energy::overlapEnergyAndGradient` 提供，不调用 A 的罚函数实现。
2. 在 `basin::fullEnergySearch` 的固定尺度内层中，`useSrpNow` 为真时调用 SRP；
   为假时使用论文的 URP：每个坐标加 `energyPerturb * sTarget` 的均匀扰动。
   两种扰动之后都接一次独立 L-BFGS 局部优化，再按机制 C 的 `ΔE < ThE` 接受。
3. 扰动类型自适应切换：初始 Flag 为 URP（与论文 `Flag=1` 一致）；一次固定尺度目标尝试没有产生
   更好的可行解且还有下一次目标尝试时，切换 URP/SRP；成功时保持当前类型。
4. SRP 的强度按论文周期函数
   $\eta(t)=\eta_{\min}+\frac{\eta_{\max}-\eta_{\min}}2[1+\sin(2\pi t/T)]$
   取值；本实现中 $t$ 在每次 `fullEnergySearch` 调用内累计，每次 SRP 调用内部再按 $\beta$ 衰减。
5. 允许不可行中间解，但最终仍只有通过 `verify` 的可行布局才会上报。

### 4.3 参数与实现边界

- 默认参数：$I_{\max}=50$、$m=5$、$\sigma=4.0$、$\beta=0.99$、
  $\eta_{\min}=0.2$、$\eta_{\max}=0.45$、$T=72$；
  URP 强度沿用 `energyPerturb = 0.8`。
- 论文的 $\eta$ 以单位圆半径为尺度，本实现的所有扰动和梯度步长都再乘 $s_T$（见第 7 节）。
- `Params::useSrp` 默认 `true`；置 `false` 时完整 C 只使用 URP。
- 原计划把 SRP 直接接到主循环 `randomPerturb` 旁边；在完整版 C 落地后，SRP 改放在固定尺度阈值搜索内，
  这样不必把"必须可行"的台球扰动和论文的"允许重叠"能量搜索混在同一个接口里。

### 4.4 风险与实测

默认一次 SRP 最多做 50 轮、每轮最多 5 步梯度下降，即最多 250 次能量和梯度评估。URP 只采样位移，之后两种路径均做局部优化。
它只运行在完整 C 的尾段与主循环时间片预算内，并受剩余时间检查限流；若调大
`energySearchFraction` 或 `energyBurstBudgetFraction`，需要重新评估它会挤占掉多少阈值搜索迭代。

机制 C 增强之前的小样本 A/B（同种子、SRP 关→开）互有胜负：

- seed `1596800666`、n7..n9 各 3 次：总分 `5.9922 → 5.9880`；
- seed `777`、n7..n9 各 2 次：`5.9790 → 5.9694`；
- seed `2026`、n7..n9 各 2 次：`5.9787 → 5.9905`。

因此当前 SRP 集成没有稳定优于纯 URP；它的价值需要在更大的 level1 样本上确认，必要时可关闭
`useSrp` 做对照或重新标定 $\eta$、$\sigma$。

---

## 5. 机制 E：接触图、空隙检测与结构算子

### 5.1 论文做法

论文3（Specht）的核心：从**接触关系**重建"未占据空间"的拓扑，把拓扑翻译成可用的圆位置，再用**跳移/交换/循环移位**改变接触结构，最后用膨胀压密。

1. **间隙与接触图**：$\omega_{ij}=\|p_i-p_j\|-(r_i+r_j)$，正为分离、零为相切、负为重叠；容器记索引 0；
   可行性判据 $\omega\ge-\epsilon$，原文 $\epsilon\approx10^{-12}$。
2. **空隙（void）**：不与任何对象重叠的圆形可用位置（圆心 + 半径）。
   - 由接触图的**半边面遍历**找空洞边界；
   - 枚举边界三元组（至多 $\binom{\nu_h}{3}$ 组），解**三圆相切方程**得到解析解（带符号曲率/Soddy 圆，含反演与消减误差处理）；
   - 边界空隙 = 两个外切条件 + 一个容器内切条件；
   - 候选集 $V_1$ 内部可互相重叠，再按"优先保存较大圆"贪心筛选出互不重叠的 $V_2$。
3. **跳移（jump）**：源类别（全部/边界/固定/内部/游离）× 目的类别（全部/边界/内部），
   按半径降序配对，把圆心搬到 void 圆心；原文用参数 $\lambda\in[0,1]$ 选"最小可容纳"到"最大可容纳"，实验取 $\lambda=1$。
4. **交换（swap）**：交换两个对象的圆心（半径不变），交换后可能重叠，**必须调用膨胀/调整程序**再评估。
5. **循环移位（cyclic shift）**：沿接触链把一组对象的位置轮转，再压密。
6. **膨胀压密**：固定容器内全体对象缓慢长大 / 小幅抖动并降温（$10^{-2}\sim10^{-3}\to10^{-12}$）。

论文结论："结合对象跳移、交换和循环移位后，装填率可显著提高"；空隙半径随 $N$ 约按 $N^{-1/2}$ 缩小——
这解释了为什么 $n=7$ 还能靠运气撞到最优，$n\ge12$ 就几乎不可能。

### 5.2 改造前的现状（基线 commit `217d5b2`）

`geom::jumpToGap`（[cpp:208](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L208)）：

- 按"近接触数降序、半径升序"取前 5 个圆（$n\le5$ 时为全部圆），再均匀随机抽一个圆，只有它不在前 5 个中时才补入；
- 在 $8\sim24$ 的内部**网格**上采样，取"到墙与其余圆的净空最大"的点；
- 试移后要求 `capScale ≥ s0`（即缩小后的尺度下可行）。

**没有**：空隙枚举、解析相切、$V_1/V_2$、交换、循环移位、源/目的类别。

### 5.3 实现（方形容器版，2026-12-14）

| 步骤 | 实现要点 | 备注 |
| --- | --- | --- |
| 接触图 | 间隙 $\omega \le \texttt{contactTol}$（默认 $10^{-6}$）视为接触；当前只用圆–圆接触边构造半边图，墙面不单独建节点 | 墙面组合在下面两类空隙中另行枚举 |
| 空隙枚举 | 用半边遍历枚举圆接触图的有界面，在每个面边界上求三圆外切；另枚举两圆一墙（要求两圆存在接触边且都贴墙）和一圆两墙 | 内部面的边界可以有四个或更多圆 |
| 解析求解 | 三圆相切用线性消元后解一元二次方程并回代验根（当前实现未使用 Soddy/Descartes 带符号曲率） | 数值残差容差 `ResidualTol = 1e-7` |
| 候选筛选 | `findVoids` 生成全部相切候选（$V_1$）；`selectNonOverlappingVoids` 按半径降序贪心筛出互不重叠的 $V_2$，仅批量目的地使用 $V_2$，$\chi$ 仍用 $V_1$ | 2026-12-17 已实现 |
| 跳移 | `applyBatchJump` 按目的列表选最大可容纳 void（$\lambda=1$，可配置）；源类别 A/B/F/I/R、目的 A/B/I；整批匹配并消耗目的；`voidSlackOrderProb` 控制由 $\chi$ 降序还是半径降序选源 | 2026-12-17 已实现；类别和 $\chi$ 的落地口径见 [alg1-large-n.md §5.3](alg1-large-n.md#53-松散度v2分类批量跳移与双跳) |
| 交换 | 只在**半径相近且当前接触**的对上尝试（论文说半径差太大通常无益），交换后立即 `compact` | 每次交换要压密，成本高，需限次 |
| 循环移位 | 沿接触链（每个圆取下一个接触邻居）轮转位置，长度 3–5（`chainLimit = 5`），之后 `compact` | 论文未给完整调度，需自己定协议 |

落地情况（`namespace moves`）：新增解析相切求解 `tangentThree`（三圆）、`tangentTwoWall`（两圆+墙）、
`tangentCorner`（一圆两墙）。`findVoids` 检查三圆相切候选的圆心是否在对应面内，再检查全部圆和墙，
对通过检查的候选去重并按半径降序。`jumpIntoVoid`、`swapCircles`、
`cyclicShift` 三个算子接到 `basin::hop` 的 gap 分支（先空隙跳移，失败再交换，再循环移位，最后回退
`geom::jumpToGap`；全部无效才退回 `randomPerturb`）。开关 `Params::useVoidMoves` 可一键关闭。

2026-12-17 的 P0 修改把 `jumpIntoVoid` 的「接触数降序取几个圆、逐圆试 void」换成了
«V1/V2 + 松散度 + 分类批量 + 双跳»：先用 $V_2$ 做未占用目的地集合，按源/目的类别在 $V_2$ 中一次性配对，
每批移动后由 `capScale` 定价；双次协议在第一跳后重建接触图和 $V_1/V_2$ 再做第二跳。旧的逐圆启发式已移除。
操作口径和参数见 [alg1-large-n.md §5.3](alg1-large-n.md#53-松散度v2分类批量跳移与双跳)。

**实测发现（重要，以下为单跳旧版本记录）**：在压密后的布局上，三圆相切产生的空隙半径**普遍小于最小圆半径**
（n8s：最大空隙 0.067 vs 最小圆所需 0.071），因此在当前尺度下 `jumpIntoVoid` **0/1000 次成功**。
`jumpIntoVoid` 按两级尺度尝试，先用缩小后的尺度 $s_0$，再试 $s_0(1-\texttt{voidShrinkTol})$，其中 `voidShrinkTol` 默认 0.15。
第二级放行后靠压密恢复尺度。加入后空隙跳移约 20% 成功，交换约 85%，循环移位只在两者都失败时触发。

同种子对比（984735279–283，n7–n9，各 5 次）：

| | n7s | n7i | n8s | n8i | n9s | n9i | 命中 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 基线（18:13） | **命中** | 0.031% | 0.159% | 0.764% | 0.516% | 1.431% | 1/30 |
| +E（最终版，两级尺度） | **命中** | **命中** | 0.159% | 0.601% | 0.122% | 1.171% | **2/30** |

等级 0 回归：20/20，数值逐位不变。

### 5.4 风险

- 方形容器的**角点相切**分支（一圆两墙）和两圆一墙分支都是论文没有的；本实现已自行推导并做了数值验根（`tangentCorner` / `tangentTwoWall`），退化与数值残差仍需关注；
- 每次交换/移位都要跑一次 `compact`（$O(n^2)$~$O(n^3)$），在 10–60 s 预算下必须**限制候选数量**（例如每次跳移只试 3–5 个 void）；
- 论文的"膨胀压密"是全体同时长大，我们的 `billiards` 是碰撞驱动的生长，节奏不同，需重新标定参数。

---

## 6. 与现有代码的对照

| 机制 | 论文组件 | 我们的对应物 | 缺口 |
| --- | --- | --- | --- |
| A | `Local_Optimization`（L-BFGS，1e-13）+ 算法 5 | `fit::minimizeAugmented`；`fit::minimizeAugmentedLbfgs` / `exactPolish`；P2 `linesearch::hagerZhang` | 已实现；默认 L-BFGS 路径（HZ 线搜索 + 邻接表维护）见 [alg1-large-n.md §6–§7](alg1-large-n.md#6-p1-落地2026-12-18)，稠密 LM 路径保留 |
| B | `TPLocalOptimization` 两阶段 | `energy::minimizeOverlapTwoStage`；`basin::thresholdSearchAtScale` 的 `localMinimize`；P2 `common::NeighborState` | 已实现；触发于 $n\ge32$，作用于固定尺度能量局部优化；P2 按位移维护邻接表 |
| C | 算法 4 阈值接受 | `energy::overlapEnergy` [cpp:429](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L429)；`energy::minimizeOverlap` [cpp:443](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L443)；`basin::fullEnergySearch` [cpp:2521](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2521)；主循环接受分支 [cpp:2706](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2706)；主循环 C 时间片 [cpp:2766](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2766) | 探针版 + 完整版 + 主循环时间片均已实现 |
| D | 算法 3 SRP | `energy::sequentialRandomPerturb` [cpp:607](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L607)；`basin::thresholdSearchAtScale` 的 URP/SRP 选择 [cpp:2474-2501](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp#L2474-L2501) | 已实现；SRP 在完整 C 的尾段/时间片中启用 |
| E | 空隙 + 跳移/交换/移位 | `geom::jumpToGap`；`moves::selectNonOverlappingVoids` / `computeSlackness` / `applyBatchJump` / `jumpIntoVoid` / `swapCircles` / `cyclicShift` | 已实现（2026-12-14；2026-12-17 补 V2、χ、分类、批量、双跳）；主循环 gap 分支使用 |

---

## 7. 单位换算（论文 → 归一化模型）

论文 1/2 用**单位圆**、容器边长 $L$（或半径 $R$）；我们用归一化半径 $a_i=r_i/r_{\max}\in(0,1]$、单位正方形、公共尺度 $s$，且 $L=r_{\max}/s$。

对应关系：论文的"单位半径" ↔ 我们的最大圆半径 $s$（归一化单位）。

| 论文量 | 换算 | 说明 |
| --- | --- | --- |
| URP 扰动强度 $\eta_0=0.8$ | $0.8\,s_T$ | 完整版 C 给所有坐标使用同一幅度。台球主循环的 `randomPerturb` 另用 `alpha*a_i*s` |
| SRP 强度 $0.2/0.45$ | $0.2\,s/0.45\,s$ | 完整 C 中 SRP 的周期强度区间 |
| `d_cut = 4.0` | $4.0\,s$ | 单位是半径；用于邻接表 |
| 论文近可行能量 $E<10^{-25}$ | $10^{-25}\,s_T^2$ | 代码按 $10^{-20}s_T^2$ 提前停止内层，最终结果经过几何复核 |
| 梯度容差 $10^{-13}$ | $10^{-13}\,s$ | $\nabla E$ 的量纲是长度；单阶段路径使用 `energyGradTol * s_T`，两阶段 B 当前使用绝对值（见 §2.2） |
| 阈值 `ThE=1e-4` | $10^{-4}s^2$ | 与能量同量纲 |

实现时建议**统一在归一化单位下重新标定**，只借用论文的"数量级"和"相对比例"，不直接照搬常数。

---

## 8. 实施顺序与验收

| 步 | 内容 | 依赖 | 预期 | 验收 |
| --- | --- | --- | --- | --- |
| 1 | **A**：SUMT 子问题使用 $10^{-13}$ 梯度容差 | 无 | 降低同一盆地的精修误差 | 等级 0 按官方口径统计 20/20，另记录逐次边长差 |
| 2 | **E**：解析空隙 + 跳移 | 无 | 等级 1 差距下降 | `n7..n15` 相对差距、5 seeds 中位数 |
| 3 | E：交换 + 循环移位 | 步 2 | 等级 1 命中率 | 同上 + 单算例 30 s 收敛曲线 |
| 4 | **D**：SRP（已落地，见 §4；在完整版 C 的尾段和时间片中与 URP 自适应切换） | 独立能量梯度 | 跨盆地能力 | 等级 1 命中次数（目标 ≥36/90） |
| 5 | **B**：两阶段局部优化（已落地，见 §2；固定尺度能量 L-BFGS） | 独立能量梯度 | 大 n 的局部优化成本 | `n=32/50` 下完整 C 尾段的耗时与最终 best 不退化 |

验收口径见 [精修文档 §8](alg1-exact-polish.md#8-验证方法判据与实测)。等级 0、1 按可行且 $L\le L_{\mathrm{ref}}+10^{-10}$ 统计逐次命中数，分别要求 20/20、至少 36/90。另记录逐次边长差和实例级相对差距中位数。
建议沿用 `tools/npbench.py` + `Test/` 报告，避免只看单点数字。

---

## 9. 风险与不适用部分

1. **论文 1/2 是等圆**：$L=\sqrt{N\pi/p}$、`d_cut=4`、$\eta_0=0.8$ 都以半径=1 为单位，必须换算（第 7 节）。
2. **论文 3 是圆形容器**：方形容器所需的"两圆+一条墙""一圆+两墙（角点）"两类相切分支论文没有给出（论文明确把方形容器列为后续工作）；本实现已自行推导并补上这两类分支（`tangentTwoWall` / `tangentCorner`）。
3. **允许重叠的表示会带来不可行中间解**：C 的完整版会有 $E>0$ 的中间状态，但只有 `verify` 通过的可行布局才会被上报；探针版仍然只接受可行候选。
4. **不要用"调迭代次数"凑门限**：2026-12-14 的 A/B 已证明它会按下葫芦浮起瓢（见 1.4）。
5. **SRP 的代价**：每次最多 250 次梯度评估，当前只在完整 C 的尾段与主循环时间片内限流运行；小样本 A/B 尚未显示稳定增益（4.4）。
6. **交换/移位的代价**：每次都要压密，必须限制候选数，否则盆地跳跃次数塌缩。
7. **B 的作用范围**：邻接表两阶段只用于完整 C 的固定尺度 L-BFGS；A 的稠密 SUMT 和 `exactMaxCircles=40` 限制没有因此改变。

未纳入本文的论文机制及原因：

| 机制 | 不纳入原因 |
| --- | --- |
| 密度斜坡初始化 $p\leftarrow p+10^{-3}\mathrm{rand}$（论文1 第一阶段） | 我们已有台球生长压密，二者功能重叠 |
| MBH 单调盆地跳跃（论文2 §3.3） | 与现有 `hop` 结构相同，且论文的 DTS 是它的放宽版 |
| RSA 初始化、密度估计 $R_0=\sqrt{N/0.85}$ | 已作为 P2 多起点补充落地（单位平方密度换算 $s_0=\sqrt{\phi_0/(\pi\sum a_i^2)}$），见 [alg1-large-n.md §7.3](alg1-large-n.md#73-rsa--随机装填多起点)；圆形等圆公式本身仍未照搬 |
| 反演等精确几何技巧（论文3） | 仅用于空隙半径的数值稳定性，可在实现空隙枚举时按需取用 |

---

## 10. 参考

**论文**（中文转写在 `paper/`，本仓库不跟踪）：

- 论文1：Lai, Hao, Xiao, Glover. *Perturbation-Based Thresholding Search for Packing Equal Circles and Spheres.* INFORMS JoC 35(4), 2023. 详见 [论文 1 中文转写](../paper/1_中文转写.md) §4.2（局部优化）、§4.3（URP/SRP）、§4.4（算法 4）、§4.5（算法 5）、表 3（参数）。
- 论文2：Lai, Hao, Yue, Lü, Fu. *Iterated Dynamic Thresholding Search for Packing Equal Circles into a Circular Container.* EJOR 299(1), 2022. 详见 [论文 2 中文转写](../paper/2_中文转写.md) §3.2（两阶段）、§3.4（算法 3）、§3.5（算法 4）、§4.1（参数表）。
- 论文3：Specht. *A precise algorithm to detect voids in polydisperse circle packings.* Proc. R. Soc. A 471:20150421, 2015. 详见 [论文 3 中文转写](../paper/3_中文转写.md) §c（空隙检测与三圆相切）、§e（跳移策略）、§f（膨胀压密）、§g（交换启发式）。

**代码**：[PackUnequalCircleInSquare.cpp](../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp)。

**相关设计文档**：[alg1.md](alg1.md)、[alg1-opt.md](alg1-opt.md)、[alg1-exact-polish.md](alg1-exact-polish.md)、[alg1-acc-polish.md](alg1-acc-polish.md)、[alg1-regression-plan.md](alg1-regression-plan.md)。
