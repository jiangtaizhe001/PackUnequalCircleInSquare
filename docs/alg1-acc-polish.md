# 精度优化方案 B：临界约束系统求解

> **已被取代**：本方案（只用活跃约束的残差最小化）无法把 $s$ 推大，实测只能到 $10^{-11}$ 相对误差，
> 不足以稳定通过 $10^{-10}$ 的官方门限。现行实现改为"SUMT 压缩容器 + 定尺度接触方程 Newton +
> `capScale` 兜底"，见 [alg1-exact-polish.md](alg1-exact-polish.md)。本文件保留作为历史设计记录，
> 代码中对应路径由 `Params::useSumtPolish = false` 可重新启用，仅用于 A/B 对照。

用于在搜索结束后，把 `best` 布局的残余间隙从 $10^{-8}$~$10^{-9}$ 压到浮点精度极限（$10^{-12}$ 量级），满足官方 `ErrorTolerance = 1e-10` 的达标判定。

## 1. 为什么不用单圆模式搜索

之前的单圆模式搜索（pattern search）只能到 $10^{-8}$~$10^{-9}$，原因是在接近最优时布局进入**刚性状态**：多个约束同时临界，移动任何一个圆都会让另一个约束变成新的 min，`capScale` 不增。

要增大 $s$，需要存在位移 $\delta p$ 满足所有活跃约束的线性化条件：

$$n_{ij}\cdot(\delta p_i-\delta p_j)=(a_i+a_j)\,\delta s,\qquad n_i\cdot\delta p_i=a_i\,\delta s$$

单圆移动只允许一个 $\delta p_i$ 非零，一般无解；必须**同时调整多个圆**。

## 2. 约束系统

未知向量：

$$x=(p_{1x},p_{1y},\dots,p_{nx},p_{ny},s)\in\mathbb{R}^{2n+1}$$

活跃约束（间隙小于阈值 `tol`）：

- **圆-圆**：$\|p_i-p_j\|=s\,(a_i+a_j)$
- **圆-墙**（取当前最近的墙 $w$）：$\text{wall}_i(p)=s\,a_i$

对应的残差：

$$
r_k=\begin{cases}
\|p_i-p_j\|-s\,(a_i+a_j), & \text{圆-圆}\\
\text{wall}_i(p)-s\,a_i, & \text{圆-墙}
\end{cases}
$$

雅可比：

- 圆-圆对 $p_i$ 的梯度为 $n=(p_i-p_j)/\|p_i-p_j\|$，对 $p_j$ 为 $-n$；
- 圆-墙对 $p_i$ 的梯度为该墙的内法向；
- 对 $s$ 的偏导为 $-(a_i+a_j)$ 或 $-a_i$。

## 3. 阻尼高斯-牛顿（Levenberg-Marquardt）

迭代求解：

$$(J^\top J+\lambda I)\,\Delta=-J^\top r,\qquad x\leftarrow x+\Delta$$

- 用部分主元高斯消元求解正规方程；
- 若新残差下降，接受步长并减小 $\lambda$；否则增大 $\lambda$ 重试；
- $\lambda$ 从 $10^{-8}$ 起，上限 $10^6$；
- 残差平方和小于 $10^{-30}$ 时提前结束。

**接受准则**：每次步长被接受后，用 `capScale(q, a)` 重新计算该布局的可行尺度，记录其中最大的 `cap` 与对应坐标。这样即使最小二乘目标与 `capScale` 不完全一致，也只会采用真正更优的布局。

## 4. 实现

代码位置：`PackUnequalCircleInSquare.cpp` 中的 `namespace fit`。

- `Term`：约束项（类型、圆编号、墙编号、目标系数）
- `wallGapPos` / `wallGapAt`：圆到墙的距离及梯度
- `solveLinear`：部分主元高斯消元
- `fit::refine(layout, a, tol, restMilliSec, maxIter)`：构建活跃约束集合并执行 LM

调用位置：`basin::hop()` 主循环结束后。

```cpp
if (restMilliSec() > 0) {
    common::Layout fitted = best;
    const int maxIter = (a.size() <= 32) ? 8 : 4;
    const Coord cap = fit::refine(fitted, a, 1e-6, restMilliSec, maxIter);
    if (cap > best.s * (1.0 + 1e-15)) {
        fitted.s = cap * (1.0 - 1e-15);
        if (verify(fitted, output)) {
            best = fitted;
            report(output, rMax / best.s);
        }
    }
}
```

参数：

| 参数 | 值 | 说明 |
| --- | --- | --- |
| `tol` | 1e-6 | 间隙小于该值的约束纳入方程组 |
| `maxIter` | 8（n≤32）/ 4（n>32） | LM 迭代上限 |
| 时间检查 | `restMilliSec()` | 每次迭代前检查，用完即停 |
| 安全余量 | `(1 - 1e-15)` | 防止浮点舍入导致 verify 失败 |

## 5. 与搜索模块解耦

搜索参数保持恢复后的组合：

```cpp
eta = 1e-9
TouchEps = 1e-9
eventPerCircle = 40
maxGrowthSegments = 24
stallLimit = 3
```

贴紧步骤只在搜索结束后运行，不改变搜索轨迹，也不参与 `TouchEps`/`eta` 的判定。这样避免再次出现“收紧容差 → 搜索退化”的耦合问题。

## 6. 复杂度

- 未知数 $2n+1$，正规方程规模 $(2n+1)\times(2n+1)$；
- 单次高斯消元 $O(n^3)$；
- n=8 时约 $17^3\approx5\times10^3$ 次运算/迭代，可忽略；
- n=100 时约 $201^3\approx8\times10^6$ 次运算/迭代，配合 `maxIter=4` 和剩余时间检查可以接受。

## 7. 预期与限制

- **同拓扑未贴紧**：$10^{-8}$~$10^{-9}$ 的残余间隙可压到 $10^{-12}$ 量级，达到 1e-10 门限；
- **拓扑不同**：若 `best` 的接触结构与已知最优不同，约束系统求解也无法跨盆地，结果会停在原处。此时需要多起点或更强的搜索，而不是继续贴紧。

## 8. 兜底

- 只采用 `capScale` 增大的结果；
- 输出前用 `verify()` 复核墙约束和圆对约束；
- 任何一步失败都保留原 `best`，不会降低已有结果。
