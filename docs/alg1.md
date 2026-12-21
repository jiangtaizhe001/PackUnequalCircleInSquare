# 随机扰动与台球碰撞压密的盆地跳跃算法

输入 $N\ge 1$ 个固定半径 $r_i>0$，输出每个圆的圆心和正方形边长 $L$。外层从当前可行布局出发，先缩小圆，再扰动或重排圆心，最后通过事件驱动的台球碰撞压密。阈值接受决定下一次跳跃的起点，历史最好布局只在复核通过且边长严格改善时更新。

第一篇综述引用了 Graham 和 Lubachevsky 的台球模拟及 Gensane 的扰动变体。第二篇提供了「扰动、局部优化、接受」的单调盆地跳跃框架。第三篇讨论了异径圆的共同缩放以及抖动、压密和回退。本方案据此推导了正方形异径圆的碰撞事件和速度更新规则，并指定了搜索与回退逻辑。文献入口见 [论文 1：相关工作](../paper/1.md#10-相关工作中提到的其他算法)、[论文 2：MBH 初始化](../paper/2.md#4-初始化mbh-单调盆地跳跃)、[论文 3：压密与重排](../paper/3.md#9-rsa-初始化与膨胀压密)；事件驱动模拟的背景见 [Lubachevsky, 1991](https://doi.org/10.1016/0021-9991(91)90222-7)。

## 1. 等价模型与可行性检查

固定容器为单位正方形 $[0,1]^2$。令 $r_{\max}=\max_i r_i$、$a_i=r_i/r_{\max}$，用共同尺度 $s>0$ 表示模拟中的半径 $a_i s$。单位正方形中的圆心记作 $p_i=(x_i,y_i)$。

$$
\begin{aligned}
\max\quad &s \\
\text{满足}\quad &\|p_i-p_j\|\ge(a_i+a_j)s &&(i<j),\\
&a_i s\le x_i,y_i\le 1-a_i s &&(1\le i\le N).
\end{aligned}
$$

恢复到原尺寸后，边长为 $L=r_{\max}/s$，半径为 $r_i$。接口以正方形中心为原点，报告圆心 $L(p_i-(1/2,1/2))$。固定半径下，最大化 $s$ 等价于最小化边长 $L$，装填密度为 $\pi s^2\sum_i a_i^2$。

给定圆心 $P$，固定坐标时可容纳的最大共同尺度为

$$
s_{\mathrm{cap}}(P)=
\min\!\left\{
\min_{i<j}\frac{\|p_i-p_j\|}{a_i+a_j},
\min_i\frac{\min(x_i,1-x_i,y_i,1-y_i)}{a_i}
\right\}.
$$

圆对项在 $N=1$ 时视为 $+\infty$。搜索快照用 $\min(s,(1-\eta)s_{\mathrm{cap}}(P))$ 做保守修正，默认 $\eta=10^{-9}$。默认精修路径按 $(1-\texttt{reportSink})s_{\mathrm{cap}}(P)$ 计价，`reportSink` 默认为 $10^{-13}$。对外报告多圆布局前，`verify` 用原尺寸逐项检查四墙和圆对约束。

面积和最大圆给出尺度上界 $s_{\max}=\min(1/2,1/\sqrt{\pi\sum_i a_i^2})$。$N=1$ 直接返回 $L=2r_1$，圆心放在正方形中心。

## 2. 初始化与随机扰动

初始布局可以用一行圆构造。设 $s=0.95/(2\sum_i a_i)$，将圆沿 $y=1/2$ 线依次放置，横向把剩余长度均分到两端和圆间的 $N+1$ 个间隔。这个构造对任意正半径都提供可行起点。重启时使用按半径从大到小的序贯随机放置（`geom::restartLayout`）：在约 $0.9$ 倍当前最好尺度下逐个圆随机采样位置并检查净空，放置失败时把尺度乘 $0.85$ 重试，预算耗尽后回退为随机排列的行布局；随后进入碰撞压密。P2 另加入独立的多起点密度候选（$s_0=\sqrt{\phi_0/(\pi\sum a_i^2)}$）：`geom::rsaLayout`/`basin::rsaStartLayout` 在目标密度下做序贯随机放置，`geom::randomPackingLayout`/`basin::randomPackStartLayout` 在目标密度下均匀采样允许重叠的圆心再经固定尺度 L-BFGS 松弛并用 `capScale` 收紧；初始压密后额外尝试 `rsaInitCandidates=1` 个候选，主循环重启时以 `rsaRestartProb=0.5` 用密度候选替换 `restartLayout`，失败时回退原有重启，详见 [alg1-large-n.md §7](alg1-large-n.md#7-p2-落地2026-12-20)。

对当前可行布局 $(P,s)$ 生成一次跳跃的起点：

1. 选共同缩小比例 $\gamma$，设 $s_0=(1-\gamma)s$。所有圆等比例缩小，半径比例保持不变。
2. 选一部分圆，对每个圆采样随机单位方向 $u_i$，令 $p_i'=p_i+\alpha a_i s\,u_i$。默认以 0.5 的概率扰动所有圆，全局位移幅度再乘 0.6。
3. 用固定坐标上界检验 $s_0\le(1-\eta)s_{\mathrm{cap}}(P')$。每次失败后将幅度减半并重采样位移方向，最多尝试 8 次。耗尽尝试或剩余时间后，保留缩小尺度和原圆心。

扰动强度取决于相对尺度和连续未改进次数。短期停滞时可先增大 $\alpha$ 或 $\gamma$，长期停滞时从新布局重启。重启与扰动只改变搜索起点，历史最好布局单独保存。

## 3. 事件驱动的台球碰撞

设当前圆 $i$ 的速度为 $v_i$，共同尺度的增长速率为 $g\ge0$。每个模拟段内固定 $g$，在两次碰撞之间自由推进：

$$
p_i(t)=p_i+t v_i,\qquad s(t)=s+t g.
$$

固定正方形的四条墙承担边界约束。打乱接触结构时可短暂设 $g=0$，压密时取 $g>0$。开始新段时重新采样随机速度方向，并把速度调到同一参考量级。半径决定几何尺寸，模拟中各圆的碰撞质量统一设为 1。

### 圆与圆

定义 $d=p_i-p_j$、$w=v_i-v_j$、$R=(a_i+a_j)s$、$G=(a_i+a_j)g$。碰撞时中心距离等于两圆半径之和，因此候选事件时间满足

$$
(\|w\|^2-G^2)t^2+2(d\cdot w-RG)t+\|d\|^2-R^2=0.
$$

以碰撞位置计算法向 $n=(d+tw)/\|d+tw\|$，相对接触速度是 $u=n\cdot w-G$。只保留 $u<0$ 的非负实根，并取其中最早的根。碰撞时按等质量规则更新两圆速度：

$$
v_i\leftarrow v_i-u n,\qquad v_j\leftarrow v_j+u n.
$$

更新后，接触间隙的变化率从 $u$ 变成 $-u$。二次项接近零时按线性方程处理。持续接触或切向擦过时，仅在间隙闭合速度低于数值阈值时施加冲量。初始已接触且正在闭合的圆对应进入零时刻事件批次。

### 圆与墙

令 $b$ 是圆心到某条墙的距离，$n$ 是墙的向内单位法向。圆边与墙的间隙为 $h=b-a_i s$，变化率为 $u=n\cdot v_i-a_i g$。若 $u<0$，并且该接触时刻在本段内，则在 $t=-h/u$ 处理碰撞：

$$
v_i\leftarrow v_i-2u n.
$$

这个更新同时考虑圆心速度与半径增长。圆碰到角落时，两条墙作为同一时刻的两个接触处理。

### 事件循环与回退

每个模拟段重新采样单位速度。默认用运动包围盒筛出可能碰撞的圆对，再与四条墙的事件一起取最早时刻。预测窗口受本段剩余模拟时间、尺度上界和运动包围盒步长限制。窗口内没有事件时推进到窗口末端，随后重建包围盒。筛选见 [alg1-opt.md §3](alg1-opt.md#3-用运动包围盒筛选碰撞)。

推进后检查候选圆对和墙面间隙。发生碰撞时，按顺序反复处理仍在闭合的近接触。多重接触迭代超限、连续零时刻事件超限或检测到超容差穿透时，用全量 `capScale` 收紧最近一次通过局部检查的快照并返回失败状态。正常结束时也做全量 `capScale` 检查。仅在返回快照时加入安全余量，段内沿碰撞轨迹推进。

~~~text
Billiards(P, s, g, duration, maxEvents, deadline):
    v ← 随机单位速度方向
    safe ← 起始布局
    while 模拟时间、碰撞次数和阶段时间均有剩余:
        horizon ← 本段剩余模拟时间，按尺度上界和包围盒步长裁剪
        if horizon <= 0:
            break
        更新候选圆对，查找窗口内最早的闭合事件
        dt ← 有事件时取事件时间，否则取 horizon
        将圆心推进 dt，同时令 s ← s + g * dt
        if 连续零时刻事件超限:
            返回用全量 capScale 收紧的 safe，状态为堵塞
        检查候选圆对与墙面间隙，有事件时迭代处理仍在闭合的接触
        if 发现超容差穿透或接触批次堵塞:
            返回用全量 capScale 收紧的 safe 及失败状态
        safe ← 当前局部检查通过的布局
        若本步有碰撞事件，增加碰撞计数
    用全量 capScale 复核段末并收紧返回快照
~~~

## 4. 从一次扰动映射到一个局部布局

`compact` 从当前起点做若干正增长模拟段。初始压密、重启和普通随机扰动允许先做一次 $g=0$ 的混合。解析空隙跳移、交换、循环移位或网格跳移成功时直接进入增长段。增长速率初始为 `g = kappa * start.s`。增长段未正常结束时，只要还有预算，就从该段返回的快照用全圆对扫描重试一次。采用尺度更高的快照，并以重试状态判断是否需要降速。正常结束且提高尺度的段保持 $g$。段失败或尺度未提高时，若压密仍继续，则将 $g$ 减半。

~~~text
Compact(start, deadline, mix):
    state ← start
    localBest ← start
    if mix 且还有预算:
        state ← Billiards(start, g=0, 混合段预算, deadline) 返回的快照
        localBest ← 起点与混合快照中尺度更高的布局

    g ← kappa * start.s
    stalls ← 0
    while 还有增长段预算、阶段时间且 localBest 未接近上界:
        candidate, status ← Billiards(state, g, 增长段预算, deadline)
        if 段失败且还有阶段时间:
            retry, status ← 用全圆对扫描从 candidate 快照重试一次
            candidate ← candidate 与 retry 中尺度更高的布局
        improved ← candidate.s > state.s
        if improved:
            state ← candidate
        if state.s > localBest.s:
            localBest ← state
            stalls ← 0
        else:
            stalls ← stalls + 1
            if stalls 达到门槛:
                break
        if 段失败或本段未提高 state.s:
            g ← g / 2
    return localBest
~~~

浅精修由调用方在候选比较前执行。默认路径在 $N\le32$ 时用残差接触解改善圆心，再按 `capScale` 计价；$N>32$ 时浅精修直接用 `capScale`。从 P0 起，深精修既用于搜索收尾，也由完整版 C 在每次固定尺度阈值搜索成功后立即调用作为容器调整（$N\le40$；见下节和 [alg1-exact-polish.md §3](alg1-exact-polish.md#3-两种调用模式)）。

## 5. 盆地跳跃主循环

下面的流程用于说明 `basin::hop` 的控制逻辑。单圆由入口直接报告边长 $2r_1$ 和圆心 $(0,0)$。多圆实例先报告复核通过的初始布局，有搜索预算时做初始混合、压密和浅精修。

~~~text
best, current ← 复核并报告初始行布局
在预算内用初始压密与浅精修更新 current，严格改善时更新并报告 best
划分主搜索、尾段机制 C 和深精修的截止时间
重置搜索状态：failures、gapIdle、接受与拒绝计数、阈值和 useGap

while 主搜索还有预算且 best 未接近尺度上界:
    if failures 达到 restartLimit 或 gapIdle 达到 gapRestartLimit:
        # 以 rsaRestartProb 选择密度多起点（RSA/随机装填交替），失败或未选中时用 restartLayout
        start ← DensityStart() 或 restartLayout(0.9 * best.s)
        candidate ← Compact(start, 主搜索截止时间, mix=true)，随后浅精修
        current ← 首个复核通过的 candidate、start，或 best
        若 current 改进 best，则更新并报告
        重置搜索状态
        continue

    start ← ShrinkLayout(current, failures)
    if useGap:
        依次尝试解析空隙跳移、交换、循环移位、网格净空跳移
        # useVoidMoves=false 时只尝试网格净空跳移
    jumped ← 结构算子是否成功
    if 未跳移成功:
        start ← RandomPerturb(current, start, failures)
    candidate ← Compact(start, 主搜索截止时间, mix=未跳移成功)，随后浅精修

    if candidate 经 verify 通过:
        按当前规则判断是否替换 current，并更新接受计数、拒绝计数和阈值
        if candidate 严格改善 best:
            更新并报告 best
            failures, gapIdle ← 0
            useGap ← jumped
            continue

    failures ← failures + 1
    if jumped:
        gapIdle ← gapIdle + 1
    切换 useGap
    if 达到机制 C 时间片触发条件且还有预算:
        运行固定尺度能量搜索
        if best 改善:
            current ← best
            重置搜索状态

若预留了机制 C 尾段且还有预算，运行固定尺度能量搜索
若还有全局剩余时间，深精修 best，严格改善且经 verify 通过时报告
~~~

### 候选接受和失败计数

默认 `useEnergyAcceptance = true`。用 $s_e=(1+\texttt{energyProbe})s_{\mathrm{cur}}$ 评估同一尺度下的能量差 $\Delta E=E(s_e;Y)-E(s_e;X)$。当 $s_Y>s_{\mathrm{cur}}+\texttt{acceptTol}$ 时接受；也允许在 `allowWorsening` 开启、$\Delta E<Th_E$ 且 $\Delta E\ne0$ 时接受。关闭 `useEnergyAcceptance` 后改用相对边长阈值，仍可通过 `allowWorsening` 接受有限恶化。阈值更新分别见 [机制 C §3.2](alg1-paper-mechanisms.md#32-主循环的探针版接受2026-12-14) 和 [alg1-opt.md §2](alg1-opt.md#2-台球压密与动态阈值)。

常规跳跃的 `failures` 记录连续未刷新历史最好解的次数。候选即使被接受为 `current`，只要没有改善 `best`，本轮仍计入失败。`gapIdle` 只累计其中结构移动成功的轮次。由于 `gapIdle` 只在 `failures` 递增的轮次中递增且两者总是一起重置，默认 `restartLimit = gapRestartLimit = 30` 时它不会先达到门槛，`gapRestartLimit` 实际等同禁用。另在重启和机制 C 时间片取得改进时重置搜索状态。停止尺度为 $s_{\max}(1-\texttt{boundTol})$。

### 固定尺度能量搜索和收尾预算

初始化及主搜索使用扣除 `timeMarginMs`（默认 100 ms）后的时间。初始压密后，若 `useFullEnergySearch` 开启且剩余搜索时间超过 1000 ms，从该预算划出尾段：$n\le8$ 为 5%，$n\ge9$ 为 25%（`energyLargeSearchFraction`）；同时给主循环内的 C 时间片设置同一预算基数的 10% 累计上限。主循环连续失败数每达到 10 的倍数，在时间片总额和主阶段剩余时间允许时触发一次，每次上限 80 ms。尾段使用扣除深精修余量后剩余的时间，搜索收尾的深精修使用全局剩余时间。

完整版 C 是一个外层多起点循环，固定尺度 $s_T$ 取当前最好尺度 `best.s`。每轮先尝试从 `best.p` 暖启动；该轮未改进后，下一次用随机圆心（各圆心在四墙留出半径的合法矩形内均匀采样）作为独立起点。内层 `thresholdSearchAtScale` 在 $s_T$ 下最小化重叠能量，允许 $E>0$ 的中间布局。每次固定尺度阈值搜索结束后，若得到近可行布局或 `capScale` 超过 `best.s`，立即执行深精修 `fit::exactPolish(...deep=true)`（SUMT + 接触方程，受规模门限限制）作为容器调整；只有调整后的尺度严格改善且 `verify` 通过才更新 `best` 并上报。调整失败后切换 URP/SRP，再进入下一独立起点；改进后回到新 `best` 做一次暖启动。外层循环不再自行递增目标尺度，容器收紧完全由调整步骤产生。

完整版 C 在 URP 与 SRP 之间切换。SRP 每轮小幅扰动后做数步归一化梯度下降，再衰减扰动强度。一次外层尝试未能改善且搜索会继续时切换扰动类型，`useSrp = false` 时仅用 URP。

当 `useTwoStageLocal` 开启且 $N\ge32$ 时，完整版 C 先用全圆对能量做粗优化，再用 $d_{\mathrm{cut}}=4s_T$ 的邻接表和四面墙做细优化。两阶段分别使用绝对梯度容差 $10^{-2}$、$10^{-13}$。P2 起固定尺度能量与 SUMT 的 L-BFGS 默认使用 Hager–Zhang 近似 Wolfe 线搜索（`linesearch::hagerZhang`，`useHagerZhangLineSearch=true`；关闭时回到 Armijo），两阶段与 SUMT 细阶段还共享 `common::NeighborState`：当圆心位移或 SUMT 尺度增长使 $d_{\mathrm{cut}}$ 几何余量耗尽前，在当前求值点重建邻接表，重建次数达上限后回退全圆对；细阶段后的全量能量复核仍然保留。细节与参数见 [alg1-large-n.md §7](alg1-large-n.md#7-p2-落地2026-12-20)。

完整版 C 的外层循环与 DTS 迭代预算已经按大规模实例调整：

- 每次调用的第一轮从当前 `best.p` 暖启动；未改进后，默认 `energyRandomStartProb=1` 使后续起点全部为独立随机圆心。
- 每次成功（内层达到 `energyFeasibleTol` 或 `capScale` 提高）后立即进行深 SUMT/接触调整；即使本轮刚好耗尽时间，也先做一次廉价的 `capScale` 计价与复核，不丢弃最后状态；只有总预算还有剩余时才做深调整。不成功则切换 URP/SRP，继续下一起点。旧的 `energyTargetStep*` 字段已删除。
- 固定尺度内层上限按 $n$ 从 `energyInnerIter=40` 线性增至 `energyInnerIterMax=1000`，连续无改进上限从 `energyInnerNoImprove=20` 增至 `energyInnerNoImproveMax=400`（$n=9$ 为 80/36，$n=15$ 为 320/131，$n=32$ 到顶）。$n\le8$ 或剩余时间不足 `energyAdaptiveMinTimeMs=200` 的短时间片仍用 40/20；内层每轮都检查 `restMilliSec()>0`，总时间仍是硬上限。
- 尾段 C 预算对小实例仍为 5%，$n\ge9$ 提高到 `energyLargeSearchFraction=25%`；主循环内 C 时间片的上限仍为 10%。这是为了给外层多起点足够样本，同时保留主盆地跳跃的时间。
- 对 $n\ge32$（`energyTrialBudgetMinCircles`），每次外层尝试的 DTS 搜索默认最多使用本次 C 时间片基数的 25%（`energyTrialBudgetFraction`，下限 `energyTrialMinMs=40` ms；分数设为 0 可关闭）。超过后仍会完成该候选的计价/调整，然后进入下一个独立起点，避免一次长达 1000/400 轮的内层耗尽整个时间片而只剩一个随机起点。$n<32$ 不设单次试验上限，保持中小规模原有的完整内层预算；A/B 实测显示过早截断 $n=9..10$ 的 DTS 会损失精度。

## 6. 默认搜索参数与验证

| 参数 | 默认值 |
| --- | --- |
| 扰动前缩小比例 $\gamma$ | 从 0.02 起，每次失败增加 0.02，上限 0.08 |
| 位移幅度 $\alpha$ | 从 0.2 起，每次失败增加 0.02，上限 0.6；全局扰动再乘 0.6 |
| 初始增长速率 | $g=0.05s_{\mathrm{start}}$，初始速度模长为 1 |
| 模拟段预算 | 混合段模拟时间 2，增长段模拟时间 8；每段上限 $40N$ 次碰撞，至多 24 个增长段 |
| 压密停滞与重启门槛 | 连续 3 段无改进时结束压密；`restartLimit` 和 `gapRestartLimit` 均为 30（`gapIdle ≤ failures`，后者实际不会先触发） |
| 完整版 C 固定尺度预算 | $n\le8$：40 次/连续 20 次无改进；$n=9..32$ 线性增至 1000/400；短于 200 ms 的时间片沿用 40/20 |
| 完整版 C 时间份额 | 小实例尾段 5%；$n\ge9$ 尾段 25%；主循环时间片另以 10% 为累计上限 |
| 完整版 C 单次外层试验 | 仅 $n\ge32$：搜索阶段最多用本次 C 时间片基数的 25%，下限 40 ms；用完仍会计价/调整该候选；$n<32$ 不限 |
| 空隙跳移 | $V_2$ 贪心筛选；源 A/B/F/I/R、目的 A/B/I；默认 $\lambda=1$（最大可容纳 void）；`voidSlackOrderProb=0.5`；双跳概率 75% |
| P2 线搜索与邻接表 | HZ 近似 Wolfe：`hzDelta=0.1`、`hzSigma=0.9`、`hzExpandFactor=5`、`hzMaxEvals=40`；邻接表按位移维护，`*AdjRebuildLimit=2`、`*AdjMarginFraction=0.5`、`useNeighborMaintenance=true` |
| P2 密度多起点 | `useRsaInit=true`、`rsaDensity=0.65`、`rsaShrinkFactor=0.85`、`rsaMaxTrials=6`、`rsaAttemptsPerCircle=64`、`randomPackDensity=0.75`、`randomPackLocalIter=30`、`rsaInitCandidates=1`、`rsaRestartProb=0.5` |

- 用静止圆随半径增长而相碰、$g=0$ 的迎面碰撞、增长圆撞墙、同时碰到两条墙等例子核对事件时间与碰撞后的间隙变化率。
- 用单圆和双圆检查尺寸换算。双圆半径设为 $r_1,r_2$，分别放在相对角时可达到精确边长 $\max\{2\max_i r_i,(1+1/\sqrt{2})(r_1+r_2)\}$。这来自圆心最大间距 $\sqrt{2}(L-r_1-r_2)$。
- 对照实验固定种子和时间预算，记录每次边长、可行性和运行时间。等级验收及基准误差的计算见 [alg1-exact-polish.md §8](alg1-exact-polish.md#8-验证方法判据与实测)。

## 7. C++ 模块设计

对外提供一个函数 `solvePackUnequalCircleInSquare(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed)`。

| 模块 | 拆成独立函数的部分 | 留在主流程里的部分 |
| --- | --- | --- |
| 几何 | 初始布局构造、最大可行尺度计算和可行性检查。它们在初始化、扰动和输出复核中会反复用到。 | 简单的单位换算留在入口，距离和间隙的计算留在使用它们的几何函数里。 |
| 碰撞模拟 | 圆与圆、圆与墙的碰撞时间各用一个计算函数。查找下一事件和处理同一时刻的接触批次各用一个私有方法。 | 推进圆心和尺度、检查段预算、保存和恢复可行快照都留在单段循环里。 |
| 盆地跳跃 | `shrinkLayout` 和 `randomPerturb` 生成可行扰动，`compact` 串联混合段与增长段。两者各自有循环，可以独立检查。 | 接受或拒绝候选、更新历史最好布局、统计停滞和触发重启都留在同一个搜索函数内。 |

定义一个名字空间为jtz，各模块作为 `jtz` 内的子命名空间（当前实现包含 `common`、`geom`、`linesearch`、`energy`、`moves`、`fit`、`collision`、`basin`），模块之间不得通过 `using namespace` 指令引入所有内容。上表列出主流程的三个模块，`common` 共享类型与参数（含 P2 的 `NeighborState`），`linesearch` 提供两个 L-BFGS 共用的 Hager–Zhang 线搜索，`energy` / `moves` / `fit` 分别承载机制 B–E 与精修。

禁止包含文件I/O、目录操作、多进程、网络通信、系统设置及其他操作系统API/ABI相关头文件，包含自行编写的头文件必须使用从根目录出发的相对路径。
