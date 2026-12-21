# NPBenchmark-SDK

NP 难组合优化问题算法 SDK 与测试数据集.


## 问题列表

| 问题名称                         | 文件夹                                                                                                                           | 备注                          |
| -------------------------------- | -------------------------------------------------------------------------------------------------------------------------------- | ----------------------------- |
| 最大数问题                       | [MaxNumber](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/MaxNumber)                                           | 热身题, 仅用于熟悉 SDK 的使用 |
| 图着色问题                       | [GraphColoring](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/GraphColoring)                                   |                               |
| 拉丁方补全问题                   | [LatinSquareCompletion](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/LatinSquareCompletion)                   |                               |
| 中心选址问题                     | [PCenter](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/PCenter)                                               | 包含更复杂的 SDK 使用示例     |
| 单位成本集合覆盖问题             | [UnicostSetCovering](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/UnicostSetCovering)                         | 包含更复杂的 SDK 使用示例     |
| 多层几何最短路问题               | MultiLayerGeoShortestPath                                                                                                        |                               |
| 路由与波长分配问题               | [RoutingAndWavelengthAssignment](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/RoutingAndWavelengthAssignment) |                               |
| 二维网格多智能体路径规划问题     | [MultiAgentPathFinding2d](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/MultiAgentPathFinding2d)               |                               |
| 二维平面上带时间窗的车辆路由问题 | VRPTW2d                                                                                                                          |                               |
| 柔性作业车间调度问题             | [FlexibleJobshopScheduling](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/FlexibleJobshopScheduling)           |                               |
| 有向无环图任务调度问题           | TaskGraphScheduling                                                                                                              |                               |
| 矩形条带装箱问题                 | [RectStripPacking](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/RectStripPacking)                             |                               |
| 矩形多箱切割问题                 | RectMultiBoxCutting                                                                                                              |                               |
| 二维异形多箱装箱问题             | IrregularMultiBoxPacking                                                                                                         |                               |
| 不等圆方形容器装箱问题           | [PackUnequalCircleInSquare](https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK/tree/main/PackUnequalCircleInSquare)           |                               |
| 二维连接体矩形容器装箱问题       | PackBallStickModelInRect                                                                                                         |                               |
| 布尔表达式可满足性问题           | Satisfiability                                                                                                                   |                               |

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
