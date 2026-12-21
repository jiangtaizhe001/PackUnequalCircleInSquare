# 大规模实例优化机制调研（n 较大）

本文记录从 `paper/` 三篇论文中整理出的、面向大规模实例（尤其是 $n\ge9$ 和 $n\ge32$）的增量优化机制。
A–E 五个基础机制的逐项实现细节见 [alg1-paper-mechanisms.md](alg1-paper-mechanisms.md)；
本文不重复其伪代码，只说明"大 $n$ 时还缺什么、下一步按什么顺序补"。
2026-12-17 已完成三个 P0 机制；2026-12-18 已落地两项 P1 机制；2026-12-20 已落地两项 P2 机制。§1–§4 保留调研时的缺口分析与优先级，实际落地口径和参数见 §5（P0）、§6（P1）与 §7（P2）。

## 0. 背景与时间尺度

2026-12-15 的 level1 全量测试中（seed `108749336`，每实例 5 次）：

- $n=7..8$：逐次达标 14/20，4/4 个实例至少有一次达标；
- $n=9..15$：逐次达标 2/70，只有 n9i、n11i 各 1 次；14 个实例中 12 个没有任何一次达标；
- $n=9..15$ 的实例级最好相对差距平均约 0.656%，中位数约 0.647%。逐次命中仍按可行且边长不超过基准加 $10^{-10}$ 判断。

因此 $n\ge9$ 的瓶颈不是精修精度，而是**接触拓扑的采样和保持**；同时大 $n$ 还面临局部优化的规模瓶颈。

论文 1 的等圆实验按 $N\le100$、101–200、201–300、301–400 分别给 2、4、8、12 小时。论文 2
按 $N\le100$、101–200、201–320 分别给 2、8、12 小时。SDK 等级 1 的默认时限为每次 10–60 秒。
论文的大 $n$ 成绩是在远长于当前 SDK 测试的时间预算下取得的，因此任何机制移植都应同时考虑"质量/时间"权衡。

## 1. 增量机制总览

| 优先级 | 机制 | 论文出处 | 解决的问题 | 当前代码的缺口 |
| --- | --- | --- | --- | --- |
| P0 | 外层多起点 + 每次阈值搜索后容器调整 | 论文1 §4.1 算法1；论文2 §3.1 算法1 | 大 $n$ 需要多次独立采样不同拓扑 | **已实现**：完整版 C 的外层循环改为「随机圆心 → 固定尺度 DTS → 深 SUMT/接触调整 → 复核上报」，$n\ge9$ 的尾段预算提高到 25%；见 §5.1 |
| P0 | 固定尺度 DTS 的迭代预算 | 论文2 §3.4（`MaxIter=1000`）；论文1 §4.4（连续 400 轮无改进） | 当前每个目标尺度搜索过早停止 | **已实现**：$n$ 从 9 到 32 时，迭代上限由 40 线性增至 1000，无改进上限由 20 增至 400；$n\le8$、短时间片保持 40/20；见 §5.2 |
| P0 | 松散度 $\chi$ 与分类/批量跳移 | 论文3 §d、§e | 跳移选错对象、每次只移动一个圆，难以改变大 $n$ 的接触图 | **已实现**：$V_1$ 保留完整候选，$V_2$ 按半径降序贪心筛互不重叠；加入 $\chi_i$、A/B/F/I/R 源类别、A/B/I 目的类别、$\lambda$ 与整批配对、双次协议；见 §5.3 |
| P1 | L-BFGS 化的 SUMT 容器调整 + 邻接表 | 论文1 §4.5 算法5；论文2 §3.5 算法4、§3.2 | 大 $n$ 下稠密 LM/QR 的 $O(n^3)$ 成本过高 | **已实现**：`fit::minimizeAugmentedRound` 用全圆对粗阶段 + `d_cut=4s` 邻接表细阶段 L-BFGS 求解 SUMT；表外重叠时重建邻接表并回退全圆对，L-BFGS 路径不再受 `exactMaxCircles=40` 限制；见 §6.1 |
| P1 | 自适应接触阈值 | 论文3 §b | 固定小阈值可能让接触图断开，漏掉可用 void | **已实现**：`moves::chooseContactTolerance` 从 `contactTol` 起按 $|V_1|\approx2N$ 的带内目标逐级放大阈值，V1、接触图、交换/循环移位共用同一阈值；见 §6.2 |
| P2 | RSA/随机装填初始化 | 论文2 §3.3；论文3 §f | 大 $n$ 需要多样性更高的起点 | **已实现**：`geom::densityScale`/`geom::rsaLayout`/`geom::randomPackingLayout` 与 `basin::rsaStartLayout`/`randomPackStartLayout` 生成独立多起点候选，初始化附加候选并在主循环重启时按概率替换 `restartLayout`；见 §7.3 |
| P2 | Hager–Zhang 线搜索与邻接表维护 | 论文1 §4.2；论文2 §3.2 | 高精度 L-BFGS 在病态接触面上更稳；邻接表可能漏掉后期新接触 | **已实现**：`linesearch::hagerZhang` 近似 Wolfe 线搜索用于固定尺度能量与 SUMT 的 L-BFGS（Armijo 保留开关）；`common::NeighborState` 按圆心位移与尺度增长在求值前重建邻接表，B 与 SUMT 细阶段共用；见 §7.1–§7.2 |

## 2. 机制说明

### 2.1 外层多起点 + 容器调整

论文1 算法1 的第二阶段（[论文 1 中文转写](../paper/1_中文转写.md) §4.1）和论文2 算法1 都采用外层循环：

```text
X = RandomPacking(当前最好容器)
X = ThresholdSearch(X, 当前最好容器)
if X 可行:
    (X, L) = AdjustContainer(X, 当前最好容器)
    if L 改进: 更新最好解
    else: 切换 URP/SRP
else:
    切换 URP/SRP
```

论文的外层循环在固定容器中采样拓扑，找到可行解后立即用 SUMT 收紧容器。**P0 前**的完整版 C
在 `capScale` 超过历史最好尺度时先执行浅精修，再复核和上报；若改进来自主循环时间片，
同时将 `current` 同步为新最好解并重置搜索状态。SUMT 深精修只在主循环和 C 尾段结束后按预算执行一次。
对 $n\ge9$，当时提出的下一步是「随机装填 → 固定尺度搜索 → 容器调整」外层多起点；
2026-12-17 已按 §5.1 实现（首轮暖启动后使用独立随机圆心，每次成功即深调整）。

### 2.2 固定尺度 DTS 的迭代预算

论文2 的 `DynamicThresholdSearch` 默认 `MaxIter=1000`；论文1 的 `ThresholdSearch`
允许连续 400 轮没有改善。**P0 前**完整版 C 的每个目标尺度尝试只有：

- `energyInnerIter=40`；
- 连续 `energyInnerNoImprove=20` 就退出内层。

对 $n\ge9$，局部极小值数量和每个样本的局部优化成本都增加，固定的 40/20 会在真正
跨过能垒之前结束。建议按 $n$ 和时间动态提高预算，而不是全局照抄 1000：
例如在小 $n$ 保持当前值，在大 $n$ 增大 `energyInnerNoImprove` 并让总时间预算限制上限。
这一建议已按 §5.2 实现（$n=9..32$ 线性插值，$n\le8$ 与短时间片保持 40/20）。

### 2.3 松散度 $\chi$、$V_2$ 与分类/批量跳移

论文3 §d、§e 给出的机制：

- 对象松散度
  $$\chi_i=\frac{\hat\rho-r_4}{r_i},$$
  其中 $\hat\rho$ 是 $V_1$ 中该对象周围最大 void 半径，$r_4$ 是局部 Soddy 圆参考半径；
  较大的 $\chi_i$ 表示周围空间较松，是优先移动候选。
- 源对象分为 A/B/F/I/R，目的 void 分为 A/B/I；跳移按半径降序配对，目的可用 `λ=1`
  选择最大可容纳 void。
- 用 $V_2$（按"优先保留大圆"贪心筛选出的互不重叠 void 集合）支持批量跳移。
- 论文还试验了双次策略（如 IA–FA、IA–FI）：第一次跳移后重建接触图，再做第二次跳移，最后膨胀压密。

当前实现已经能解析 $V_1$ 并 `jumpIntoVoid`，但 `jumpIntoVoid` 的源选择主要是接触数降序、
半径升序，且一次只移动一个圆；没有 $\chi_i$、$V_2$ 批量匹配、源/目的类别和双次协议。
大 $n$ 时"移动哪几个圆"比"能否找到一个 void"更关键。

### 2.4 L-BFGS 化的 SUMT 与邻接表

论文 1 §4.5 和论文 2 §3.5 分别以 $L^2/\lambda+E$ 和 $R^2+\rho E$ 为容器调整目标，使用 L-BFGS。
当前代码采用下式，其中 $E_{\mathrm{unit}}$ 是单位正方形内的重叠能量，见 [精修目标](alg1-exact-polish.md#21-第一段sumt显式压缩容器)。

$$U_\lambda(P,s)=\frac{1}{\lambda s^2}+E_{\mathrm{unit}}(P,s).$$

论文 2 另给出固定容器下的两阶段局部优化，先用全圆对能量和粗容差 $10^{-2}$，再为距圆心小于
$d_{\mathrm{cut}}=4.0$ 的圆对建立邻接表，加入容器边界项以 $10^{-13}$ 的梯度容差做细优化。
代码在单位正方形中用 $4s_T$ 作截断距离，细阶段后检查全量能量，发现表外重叠时可回退到全圆对优化。

当前 A 的深精修 `fit::minimizeAugmented` 仍用稠密 QR/LM，复杂度随 $n^3$ 增长，
所以 `exactMaxCircles=40` 后直接跳过；机制 B 的两阶段 L-BFGS 目前只在完整版 C 的
固定尺度 $E_R$ 优化中使用。大 $n$ 最直接的加速是把 B 的邻接表 L-BFGS 推广到 SUMT 的
$(P,s)$ 联合优化，包括：

- 粗阶段全圆对、细阶段 $d_{cut}=4s$ 邻接圆对 + 全部四面墙；
- 细阶段若位移较大，重建邻接表并重新优化；
- 最终用全量 `capScale`、`verify` 复核；
- 线搜索可改用论文1/2 的 Hager–Zhang。
- 上述 Hager–Zhang 线搜索与基于位移的邻接表维护已按 §7.1–§7.2 落地。

### 2.5 自适应接触阈值

论文3 §b 指出接触阈值 $\omega_{\max}$ 允许大于数值接触容差；太小会让接触图断裂，
太大则产生虚假亲邻。原文建议把 $|V_1|\approx2N$ 作为阈值选择的粗略参考。
当前 void 检测使用固定 `contactTol=1e-6`。大 $n$ 或较松配置下，可以按 $n$ 和
实际 $|V_1|$ 自适应调整阈值，并在每次跳移/压密后重建接触图。

### 2.6 RSA/随机装填初始化

论文2 §3.3 从估计密度 $0.85$ 生成随机配置再 MBH；论文3 §f 的 RSA 按半径从大到小
随机放置对象。当前主起点是单行布局，之后靠台球压密；随机重启使用 `restartLayout(0.9*best.s)`，
已按半径从大到小进行序贯随机放置（放置失败时把尺度乘 0.85 重试，预算耗尽后回退随机排列行布局）。
但还没有把独立的 RSA/随机装填作为额外多起点候选。

注意单位换算：我们的装填密度为

$$\phi=\pi s^2\sum_i a_i^2.$$

若想按目标密度 $\phi_0$ 初始化，应取 $s_0=\sqrt{\phi_0/(\pi\sum_i a_i^2)}$。
论文的 $R_0=\sqrt{N/0.85}$ 是圆形等圆容器公式，不能直接照搬。
P2 已按 §7.3 将 RSA/随机装填作为独立多起点候选接入。

## 3. 对大 $n$ 推荐的实现顺序

| 阶段 | 建议 |
| --- | --- |
| 第一步（$n=9..15$） | 把"随机装填 → 完整 C 阈值搜索 → 容器调整"做成外层多起点循环；同时按 $n$/$t$ 增大固定尺度 DTS 的迭代预算 |
| 第二步（$n\ge16$） | 用 $\chi_i$、$V_2$、源/目的类别替换简单的"接触数前 5 个"跳移选择，并加入双次跳移协议 |
| 第三步（$n\ge32$） | 把邻接表 L-BFGS 推广到 SUMT 容器调整（机制 A 的深精修），并引入 Hager–Zhang 线搜索 |
| 第四步（通用） | 自适应接触阈值和 RSA/随机装填初始化，作为多起点和低成本的多样性补充 |

这些机制的收益需要在同种子 A/B 上验证：等级 0 不能退化，level1 同时记录逐次命中数
和平均相对差距；对 $n\le15$ 的小实例，优先级仍应集中在多起点和 DTS 预算上。

## 4. 参考

- 论文1：Lai, Hao, Xiao, Glover. *Perturbation-Based Thresholding Search for Packing Equal Circles and Spheres.* INFORMS JoC 35(4), 2023. 见 [论文 1 中文转写](../paper/1_中文转写.md) §4.1（算法1）、§4.2（L-BFGS）、§4.4（阈值搜索）、§4.5（算法5）、表3。
- 论文2：Lai, Hao, Yue, Lü, Fu. *Iterated Dynamic Thresholding Search for Packing Equal Circles into a Circular Container.* EJOR 299(1), 2022. 见 [论文 2 中文转写](../paper/2_中文转写.md) §3.2（两阶段局部优化）、§3.3（初始化）、§3.4（动态阈值搜索）、§3.5（容器调整）、§4.1（参数与时间上限）。
- 论文3：Specht. *A precise algorithm to detect voids in polydisperse circle packings.* Proc. R. Soc. A 471:20150421, 2015. 见 [论文 3 中文转写](../paper/3_中文转写.md) §b（接触图与阈值）、§d（松散度）、§e（跳移策略）、§f（RSA 与膨胀）、§g（交换/循环移位）。

## 5. P0 落地（2026-12-17）

三个 P0 均已写入 `PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp`。上面的 §1–§4 保留调研时的缺口和优先级，本节记录实际口径；P0 落地时 P1/P2 项目没有改动（P1 随后在 §6 落地，P2 在 §7 落地）。

### 5.1 外层多起点与每次成功后的容器调整

`basin::fullEnergySearch` 改成外层多起点循环，固定尺度子问题抽成 `thresholdSearchAtScale`：

1. 每轮固定 $s_T=\texttt{best.s}$，不再自行加 `energyTargetStep`。搜索只在当前最好容器里寻找
   无重叠的圆心配置（允许内层中间 $E>0$）。
2. 调用级第一轮从 `best.p` 暖启动；一轮未改进后，默认 `energyRandomStartProb=1.0` 使后续轮使用
   独立均匀随机圆心。随机圆心的活动范围是 $[a_i s_T,1-a_i s_T]$，允许初始圆对重叠。
   对 $n\ge32$（`energyTrialBudgetMinCircles`），每次外层尝试的 DTS 只获本次 C 时间片基数的
   25%（`energyTrialBudgetFraction`，下限 `energyTrialMinMs=40` ms），用完试验预算即结束内层并
   进入该候选的计价/调整，随后还能采样下一起点；不会让一个 1000/400 轮的内层耗尽整个时间片。
   $n<32$ 不设这个单次上限（实测在 $n=9..10$ 过早截断 DTS 会损失精度）。
3. 固定尺度搜索得到近可行结果或 `capScale > best.s` 时，立即调用
   `fit::exactPolish(candidate, ..., deep=true)` 做容器调整：残差接触段、SUMT 罚序列、定尺度接触
   方程和最终紧致计价（详见 [alg1-exact-polish.md §3](alg1-exact-polish.md#3-两种调用模式)）。
   只有调整后的 `candidate.s > best.s` 且 `verify` 通过才替换 `best` 并上报；否则视为失败。
   如果内层刚好在时间用尽时返回，仍先用 $O(n^2)$ 的 `capScale` 完成该状态的计价、`verify` 与上报，
   不丢弃最后一个可行/可改善状态；只有总预算还有剩余时才做完整深精修。
4. 调整成功时下一轮回到新 `best` 暖启动；失败时切换 URP/SRP，再进入下一个独立随机起点，直到
   时间片、主循环预算或尺度上界结束。
5. 尾段保留给完整版 C 的比例按规模分开：$n\le8$ 仍为 `energySearchFraction=5%`；$n\ge9$ 取
   `energyLargeSearchFraction=25%`（当前代码沿用 `energyAdaptiveMinCircles=9` 作为切换阈值）。
   主循环内 C 时间片的 10% 累计上限不变，单次上限仍为 80 ms。

这把 `capScale` 从"发现改善后做一次浅计价"升级为"每次阈值搜索成功后立即走完整容器调整"。
$n>40$ 时 `exactPolish` 仍受既有 `exactMaxCircles=40` 门限限制，深 SUMT 不执行，只有紧致计价；
把 SUMT 本身 L-BFGS 化仍是 §2.4 的 P1 工作。

### 5.2 自适应固定尺度 DTS 预算

新增 `fixedScaleBudget`。默认 $n\le8$ 使用历史上有效的 `energyInnerIter=40`、
`energyInnerNoImprove=20`，不改变小实例预算。对 $n\in[9,32]$，令
$f=(n-8)/24$，则

$$
\text{iterations}=\operatorname{round}(40+960f),\qquad
\text{noImprove}=\operatorname{round}(20+380f).
$$

即 $n=9$ 约 80/36，$n=15$ 为 320/131，$n=32$ 达到论文量级的 1000/400（论文 2 的 `MaxIter` 是总迭代数；
论文 1 的 400 是连续无改进轮数，二者分开使用）。每轮内层结束条件为
`it >= iterations` 或连续无改进达到 `noImprove`，且每轮仍先检查 `restMilliSec()>0`。

剩余预算短于 `energyAdaptiveMinTimeMs=200` ms 的时间片直接沿用 40/20，避免 80 ms 的 C burst 把
整个预算耗在一个候选上；较长尾段才逐步提高预算，因此总时间限制仍是最终上限。
`energyInnerIterMax`、`energyInnerNoImproveMax`、`energyAdaptiveMinCircles`、
`energyAdaptiveFullCircles`、`energyAdaptiveMinTimeMs` 均为 `common::Params` 的可见参数，便于 A/B 对照。

### 5.3 松散度、V2、分类批量跳移与双跳

实现都在 `moves` 命名空间，入口仍是 `jumpIntoVoid`：

- **V1 与 V2**：`findVoids` 返回的仍是完整 $V_1$（可互相重叠，按半径降序）。新增
  `selectNonOverlappingVoids` 按半径降序贪心保留与已选 void 不重叠者，得到互不重叠的 $V_2$。
  $V_2$ 只用于批量目的地；$\chi$ 仍基于 $V_1$，不把 $V_2$ 当作松散度测量。
- **松散度 $\chi_i$**：`computeSlackness` 实现
  $\chi_i=(\hat\rho_i-r_{4,i})/r_i$，负值截为 0。论文转写没有给出"周围"与参考三元组的补充材料细则，
  这里采用可复核的操作定义：$\hat\rho_i$ 是 $V_1$ 中与圆 $i$ 的闭圆盘相交（相距不超过
  $r_v+r_i$ 加数值邻域容差）的最大 void 半径；$r_{4,i}$ 是接触图中所有包含 $i$ 的两两相邻三角形
  按式 (3.2) 算出的最小正内部 Soddy 半径（没有接触三角形时为 0）。这是本实现的近似口径，
  不是对原补充材料的逐行复现。
- **源/目的类别**：`buildContactInfo` 用当前 `.s` 和 `contactTol` 读接触图。
  源 A=全部，B=有墙接触，I=无墙接触（内部），F=圆对接触数与墙接触数之和 $\ge3$（二维局部固定），
  R=小于 3（欠约束/游离）。这些类别按几何/力学分别定义，不是互斥划分。目的类从 $V_2$ 中按
  void 是否触墙（容差 `voidBoundaryTol`）分 A=全部、B=边界、I=内部，共 15 种源×目的组合。
- **整批配对**：`applyBatchJump` 对给定源列表和目的列表各用一次。目的列表继承 $V_2$ 的半径降序；
  每个源按半径（或启用 $\chi$ 排序时按 $\chi$ 降序）选择仍可容纳它的目的，用
  `voidLambda` 在可容纳列表上插值：默认 1 取最大，0 取最小。选中的 void 立即从目的列表消耗；
  `addVoid` 已保证目的 void 与所有现存圆不重叠（因而也不会是某个源的旧口袋）；整批圆心写入临时
  布局，随后由 `capScale` 精确检验并计价。
  $\chi$ 排序由 `voidSlackOrderProb=0.5` 概率启用：启用时"较松的源先选"；否则源按论文的半径降序。
- **双跳协议**：`useDoubleVoidJump=true` 时以 `voidDoubleJumpProb=75%` 进入双次模式，策略从
  IA–FA、IA–FI、AA–FA、IB–BA 中随机选一种。第一跳后在新布局上重建接触图与 $V_1/V_2$，再执行
  第二种跳移；第二次无效时保留第一跳。若原类别为空/无可容纳目的，先在同一 $V_1/V_2$ 上回退尝试
  其他组合；仍无可行则沿用原有两级尺度（`out.s` 与 `out.s*(1-voidShrinkTol)`）。

所有批量候选最终都以真实 `capScale` 重新计价，成功时
`out.s = min(out.s, (1-eta)*cap)`，再由 `basin::hop` 的 `compact` 压密、浅精修与
`verify` 决定是否成为 `best`；跳移本身不直接更新 `best`。因此不合格的数值邻域或批量配对不会绕过
几何安全门。

主要新增参数（均为 `common::Params` 字段）：`energyLargeSearchFraction`、
`energyInnerIterMax`、`energyInnerNoImproveMax`、`energyAdaptiveMinCircles`、
`energyAdaptiveFullCircles`、`energyAdaptiveMinTimeMs`、`energyTrialBudgetFraction`、
`energyTrialMinMs`、`energyTrialBudgetMinCircles`、`voidLambda`、`voidSlackOrderProb`、
`voidBoundaryTol`、`useDoubleVoidJump`、`voidDoubleJumpProb`。原 `energyTargetStep*` 字段已删除。

### 5.4 验证记录（单次运行，尚未做 5 次多种子验收）

验证日期 2026-12-17；源码以本机 `g++ 13.2.0 -std=c++17 -O2` 编译，求解器源码在 `-Wall -Wextra`
下无新增告警。等级 0 的四个实例（n5s/n5i/n6s/n6i，时限 10 s，seed 108749336，repeat 1）均可行，
结果与基准吻合（8.02628334392415、6.91620282446918、9.32419936274768、7.93159778938911）。

等级 1 使用基线文件默认时限（10–60 s）、`--levels 1 --repeat 1 --seed 108749336 --no-gate`，
同一组实例分别运行改动前源码编译的 `pucs_before` 与最终 `pucs_final`；18/18 次均可行，违约为 0。
每个实例实际使用的子种子为 1090313288。命中指 `found <= known_best + 1e-10`。

| 范围 | 版本 | 命中 | 平均相对差距 | 中位相对差距 | 总分（practical） |
| --- | --- | ---: | ---: | ---: | ---: |
| n7–15，18 个实例 | 改动前 | 3/18 | 0.8903% | 0.9908% | 17.8409 |
| n7–15，18 个实例 | P0 最终 | **4/18** | **0.6689%** | **0.5336%** | **17.8804** |
| n9–15，14 个实例 | 改动前 | 1/14 | 1.1187% | 1.1780% | 13.8445 |
| n9–15，14 个实例 | P0 最终 | 1/14 | **0.8600%** | **0.7258%** | **13.8804** |

最终命中的是 n7s、n8s、n8i、n9s；改动前命中 n7s、n8s、n9i。因此命中数总量增加，但
$n=9..15$ 的命中数仍为 1，只是命中实例从 n9i 换成 n9s；n9i、n11s、n15s 本次单种子结果变差，
而 n8i、n9s、n10i、n11i、n12i、n12s、n13i、n14s 等改善。平均差距下降不能推断每个实例都单调改善，
也不足以替代 5 次重复的等级验收；后续多种子对比时应同时报告逐次命中数与平均差距。

上面的单种子对照只说明「P0 全开」的整体效果，不能把收益分摊到三个机制。后续的同种子重复、逐机制消融设计（版本、40 个实例的分层面板、重复次数、指标与判定口径）见
[alg1-p0-ablation-plan.md](alg1-p0-ablation-plan.md)。

## 6. P1 落地（2026-12-18）

两项 P1 已写入 `PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp`。本次只实现 P1：
P2 的 Hager–Zhang 线搜索、独立 RSA 多起点和基于位移的邻接表维护在 §7 落地；P1 版本中
L-BFGS 仍用 Armijo 回溯，细阶段的“表外重叠重建邻接表”已作为邻接表安全性检查落地。

### 6.1 L-BFGS 化的 SUMT 与邻接表

- `fit::augmentedHalfValueAndGradient` 计算
  $\tfrac12(1/(\lambda s^2)+E)$ 及其解析梯度 $J^\mathsf{T}r$，与旧 LM 的梯度停止口径一致；
  邻接表模式只遍历 `neighbors[i]`（$j<i$），四面墙与容器拉项始终保留。
- `fit::minimizeAugmentedLbfgs` 实现带 Armijo 回溯的 L-BFGS（记忆 8，梯度容差
  `sumtGradTol=1e-13`，曲率守卫 `sy > 1e-24·sqrt(ss·yy)`）。L-BFGS 使用独立迭代上限
  `sumtLbfgsIter=400`（不再复用为稠密 LM 准备的 `sumtInnerIter=60`）；`sumtInnerIter` 仍只作
  LM 路径的保险丝。
- L-BFGS 历史由 `fit::SumtLbfgsHistory` 跨 SUMT 的 $\lambda$ 轮保留，作为 warm start
  （`useSumtLbfgsWarmStart=true`；关闭时每轮清空）。曲率守卫失败、细阶段发现表外重叠重建邻接表
  时清空历史；关闭 warm start 可用 `useSumtLbfgsWarmStart=false` 做 A/B。曾观测到 60 步上限使
  中间 $\lambda$ 轮次未收敛、n7i/n8i 停在 $10^{-7}$ 相对误差的 near-miss，此改动用于修复该精度
  退化。
- `fit::minimizeAugmentedRound` 每个 SUMT 罚因子轮次执行：先用全圆对跑最多
  `sumtCoarseIter=8` 次粗阶段 L-BFGS，再以 `sumtDCut * s` 建立邻接表（默认 `4.0`；
  任意重叠满足 $\mathrm{dist}<2s$，故有 2 倍几何余量）跑细阶段 L-BFGS；细阶段结束后
  用全圆对重算能量，若发现表外重叠则重建邻接表并重跑，最多 `sumtAdjRebuildLimit=2` 次，
  仍不匹配则回退全圆对 L-BFGS。最终布局仍经过全量 `capScale`、`solveContacts`（$n\le
  \texttt{contactMaxCircles}=128$ 时）与 `verify` 复核。
- `useSumtLbfgs=true` 时，`exactPolish` 深 SUMT 的规模门限改用 `sumtLbfgsMaxCircles=0`
  （不额外限制），因此 $n>40$ 也能做深 SUMT；`useSumtLbfgs=false` 保留原稠密 LM 和
  `exactMaxCircles=40` 行为，便于同种子 A/B。

### 6.2 自适应接触阈值

- `moves::chooseContactTolerance` 从 `contactTol=1e-6` 开始调用 `findVoids`；
  以 $|V_1|$ 除以 $n$ 的目标 `contactVoidTarget=2.0` 为粗略参考，接受带
  `contactVoidBand=0.25`（即 $[1.5n,2.5n]$）。若 $|V_1|$ 偏小，则按
  `contactTolFactor=10` 逐级放大，最多 `contactTolMaxTries=5` 次且不超过
  `contactTolMax=1e-2`；若放大后超过上界则返回已评估候选中离目标最近者。
- `buildJumpField` 用同一返回阈值同时构建 $V_1$、`ContactInfo`（$\chi$、源/目的分类）；
  `swapCircles` 与 `cyclicShift` 也使用该阈值重建接触图。`fit::solveContacts` 的
  `contactTol` 属于精修方程活跃集，与 void 接触图阈值分开，未随本开关改变。
  自适应阈值的诊断、参数扫描和标定验证计划见
  [alg1-p1-contact-tol-plan.md](alg1-p1-contact-tol-plan.md)，已执行结果见
  [alg1-p1-contact-tol-results.md](alg1-p1-contact-tol-results.md)（测得候选 `contactTolMax=1e-3`）。

主要新增参数（均在 `common::Params`）：`useSumtLbfgs`、`useSumtAdjacency`、
`sumtCoarseIter`、`sumtLbfgsIter`、`useSumtLbfgsWarmStart`、`sumtDCut`、
`sumtAdjRebuildLimit`、`sumtLbfgsMaxCircles`、`contactMaxCircles`、
`useAdaptiveContactTol`、`contactTolMax`、`contactTolFactor`、`contactTolMaxTries`、
`contactVoidTarget`、`contactVoidBand`。

### 6.3 冒烟测试（单种子，非统计验收）

本地 `g++ 13.2.0 -std=c++17 -O2 -Wall -Wextra` 编译，求解器源码无新增告警。运行前需把
`D:\mingw64\bin` 置于 `PATH` 最前，否则 Windows 下可能加载到 Git 自带 MinGW 的旧运行时 DLL。

- **等级 0 回归**：seed `108749336`，`--levels 0 --repeat 5 --no-gate --jobs 4`，
  4 个实例共 20/20 次可行且全部命中（`found` 与基准差在 $2.4\times10^{-11}$～
  $4.9\times10^{-11}$ 量级），与改动前单次结果同量级。
- **等级 1 子集**：seed `108749336`，`--levels 1 --repeat 1 --jobs 3`，实例
  `n7s/n8i/n9s/n9i/n10s/n11i` 共 6/6 可行；P1 版总得分 5.9795，改动前 P0 版 5.9776
  （单次运行，随机路径已分叉，仅作不崩溃/可行/量级检查）。
- **大 $n$ 路径**：seed `108749336`，`--levels 2 --repeat 1 --timeout 10 --jobs 3`，
  `n41s/n50s/n50i/n100s/n100i` 共 5/5 可行；P1 版总得分 4.8211、P0 版 4.8110，
  5 个实例的 `found` 均不劣于 P0，验证了 $n>40$ 深 SUMT 的 L-BFGS 路径可运行。
- **2026-12-18 迭代上限 + warm start 后复测**：等级 0（seed `108749336`，`--repeat 5`）
  20/20 命中；等级 1 配对子集 `n7i/n8i/n9i/n9s`（seed `502523406`，`--repeat 5`）
  与修复前同一进程种子对比，单次命中 0/20 → 7/20（n7i 0→2、n8i 0→4、n9s 0→1、n9i 仍 0），
  其中 n7i/n8i 的 direct 单次结果恢复到官方 $10^{-10}$ 精度；n9i/n9s 仍受随机轨迹/盆地影响，
  平均差距并非单调改善（0.1261→0.2898 pp），需更大规模同种子配对验证。大 $n$ 子集
  （`n41s/n50s/n50i/n100s/n100i`，timeout 10 s）5/5 可行，总分 4.8130，无异常耗时。

## 7. P2 落地（2026-12-20）

两项 P2 已写入 `PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp`，新增参数都在
`common::Params` 中，并提供默认开启的开关用于同种子 A/B 消融。旧机制在开关关闭时保持原路径。

### 7.1 Hager–Zhang 线搜索

- 新增 `linesearch::hagerZhang`：给定 $x$、下降方向 $d$、$f_0=f(x)$、$\lambda_0=g_0^\top d<0$，
  求步长 $\alpha>0$ 满足 Hager–Zhang（2005）近似 Wolfe 条件
  $$f(x+\alpha d)\le f_0+\varepsilon_k+\delta\alpha\lambda_0,\qquad
  \sigma\lambda_0\le g(x+\alpha d)^\top d\le(2\delta-1)\lambda_0.$$
  默认 $\delta=0.1$、$\sigma=0.9$。未括住极小值的试探按 $\lambda$ 割线估计扩张（单步倍率上限
  `hzExpandFactor=5.0`）；已括住的区间用带保护的 cubic Hermite 插值缩小；无效试探（如 SUMT 中
  $s\le0$）作为上界处理。求值预算 `hzMaxEvals=40` 耗尽时返回预算内满足充分下降的最佳点。
- 充分下降的容差取 $\varepsilon_k=8\varepsilon_{\text{machine}}\lvert f_0\rvert$。在病态接触面上目标值
  已到 ULP 级平台时，严格的浮点比较会拒绝所有试探并耗尽线搜索预算；该容差让线搜索继续推进，
  最终收敛由 L-BFGS 的梯度容差控制。探针对照（n=6..32 的固定布局深精修）中，多数行搜索只需
  1–2 次求值，深精修时间相对 Armijo 明显下降；非凸路径可能落到略有不同的局部极小（例如
  n15s/n32s/n32i），这是不同线搜索步长导致的正常分歧。
- `energy::minimizeOverlap`（固定尺度能量）与 `fit::minimizeAugmentedLbfgs`（SUMT）共用该线搜索；
  `fit::minimizeAugmented`（旧稠密 LM 路径）不变。`useHagerZhangLineSearch=false` 时两个 L-BFGS
  回到原有 Armijo 回溯，便于 A/B。

### 7.2 基于位移的邻接表维护

- 共享状态 `common::NeighborState` 由 `initNeighborState` / `rebuildNeighborState` /
  `ensureNeighborState` 维护。建表时 cutoff 为 $C=\texttt{dCut}\cdot s_{\text{build}}$，只保留
  $j<i$ 且距离小于 $C$ 的圆对。设此后任一圆心的最大位移为 $D$，当前尺度为 $s$；被省略的圆对
  原距离不小于 $C$，移动后距离不小于 $C-2D$，而可能重叠的最大距离为
  $(a_i+a_j)s\le2\,\text{maxRadius}\cdot s$（`maxRadius` $=\max_i a_i\le1$）。因此只要
  $$2D\le\texttt{fraction}\cdot\underbrace{(C-2\,\text{maxRadius}\cdot s)}_{\text{slack}}$$
  就不会漏掉任何重叠圆对；当 slack 不再为正或位移超过该阈值时，在**当前求值点之前**重建邻接表
  （圆心位移和 SUMT 中 $s$ 增大都会触发），使每次能量/梯度求值都与全圆对目标一致。重建次数达到
  上限后切换为全圆对求值。`useNeighborMaintenance=false` 可关闭该守卫以对照 P1 的静态邻接表。
- 机制 B：`energy::minimizeOverlapTwoStage` 在粗阶段后建立 `NeighborState`，细阶段 L-BFGS 使用
  带维护的邻接表；`twoStageAdjRebuildLimit=2`、`twoStageAdjMarginFraction=0.5`。细阶段后仍用
  `overlapEnergy` 全量复核，表外重叠时重建/重试，预算用尽后回退全圆对，并保留不超过粗阶段
  能量的回退。
- SUMT 细阶段：`fit::minimizeAugmentedRound` 每个罚因子轮次用 `sumtDCut=4.0` 初始化
  `NeighborState`，沿用 `sumtAdjRebuildLimit=2` 并新增 `sumtAdjMarginFraction=0.5`；每轮结束
  仍做全量 `augmentedHalfValueAndGradient` 复核，表外重叠时清空 L-BFGS 历史并重建/重试，最后
  回退全圆对 L-BFGS。

### 7.3 RSA / 随机装填多起点

- 密度换算：`geom::densityScale` 按 $\phi=\pi s^2\sum_i a_i^2$ 计算
  $s_0=\sqrt{\phi_0/(\pi\sum_i a_i^2)}$（并截到 `geom::scaleUpperBound`），不使用论文 2 的
  $R_0=\sqrt{N/0.85}$。
- `geom::rsaLayout` 实现固定尺度 RSA：按半径从大到小随机采样圆心，要求落在四面墙内且与已放置
  圆保持净空，任一圆尝试 `rsaAttemptsPerCircle=64` 次仍失败则本次试验失败；`basin::rsaStartLayout`
  在失败时按 `rsaShrinkFactor=0.85` 降低尺度重试，最多 `rsaMaxTrials=6` 次，默认目标密度
  `rsaDensity=0.65`。这类放置只需毫秒级，但高密度目标通常需要 1–2 次缩尺才会成功。
- `geom::randomPackingLayout` 在目标密度 `randomPackDensity=0.75` 的尺度下，于合法墙边矩形内
  均匀采样允许重叠的圆心（论文 2 的 RandomPacking 口径）。`basin::randomPackStartLayout` 先用
  固定尺度 L-BFGS（`randomPackLocalIter=30` 次，使用新的 HZ 线搜索）松弛重叠，再用 `capScale`
  收紧为可行起点；探针中 n=5..100 的松弛后 `cap/s0` 约 0.83–0.94。
- 接入 `basin::hop`：初始行布局压密后额外生成 `rsaInitCandidates=1` 个密度起点；主循环重启时
  以 `rsaRestartProb=0.5` 用密度起点替换 `restartLayout(0.9*best.s)`，两种模式按请求计数交替
  （先 RSA、再随机装填）；RSA/随机装填失败时回退原有 `restartLayout`。所有候选仍走
  `compact -> 浅精修 -> verify -> updateBest`，不绕过可行性安全门。
- 新增参数：`useRsaInit`、`rsaDensity`、`rsaShrinkFactor`、`rsaMaxTrials`、
  `rsaAttemptsPerCircle`、`randomPackDensity`、`randomPackLocalIter`、`rsaInitCandidates`、
  `rsaRestartProb`。

### 7.4 冒烟测试（单种子，非统计验收）

源码以 `g++ 13.2.0 -std=c++17 -O2 -Wall -Wextra` 编译无新增告警。运行前将
`D:\mingw64\bin` 置于 `PATH` 最前。

- **等级 0 回归**：seed `108749336`，`--levels 0 --repeat 5 --no-gate --jobs 4`，
  4 个实例共 20/20 次可行且全部命中，最大相对差距约 $4.8\times 10^{-11}$。
- **等级 1 配对小面板**：`n7i/n8i/n9s/n9i`，seed `502523406`，`--repeat 3 --jobs 4`。
  P2 版逐次命中 **8/12**、平均相对差距 **0.0575 pp**；改动前 P1 版同种子为
  5/12 命中、0.0713 pp（n7i 1/3→3/3、n8i 2/3→3/3、n9i 2/3→2/3、n9s 均 0/3；
  n9s 的平均差距由 0.1641 pp 升到约 0.23 pp，单面板样本很小，不能据此断言逐实例单调改善）。
- **大 $n$ 尾部**：`n41s/n50s/n50i/n99s/n100i`，seed `108749336`，`--levels 2 --timeout 10
  --repeat 1 --jobs 3`：P2 版 5/5 可行、总分 4.8234，P1 版同实例 5/5 可行、总分 4.8109，
  5 个实例的 `found` 均不劣于 P1 版。
- **固定布局深精修探针**：n=6..32 的 s/i 布局上用 HZ 线搜索做深 SUMT，绝大多数行搜索为
  1–2 次目标求值；`hzDelta/hzSigma` 与 `valueEps` 的修复前后对照显示，去掉 ULP 级容差时
  近收敛处会出现大量 40 次求值耗尽回退，补齐后消失。

P2 三个机制的同种子消融实验设计、面板、统计口径与判定规则见
[alg1-p2-ablation-plan.md](alg1-p2-ablation-plan.md)，执行结果与判定见
[alg1-p2-ablation-results.md](alg1-p2-ablation-results.md)。
