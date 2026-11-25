---
title: 不等圆方形容器装箱问题
date: 2026-08-16
tags:
- NP问题
- 计算几何
- 装箱
---



# 问题概述

给定若干半径不同的圆 (最小的为单位圆), 将其无重叠地放置于一个以 (0, 0) 为中心的方形容器内 (包络正方形), 使该方形容器的边长最小.


# 问题详情

## 问题背景

不等圆方形容器装箱问题在众多领域中有广泛的应用, 可以用来对各种各样的组合优化问题进行建模.
方形容器内的不等圆装配问题主要研究使用大方形装小圆的问题.
例如, 光纤电缆的制造安装与建筑材料运输等众多应用场景都可以建模为圆形装箱问题.
不规则多边形装箱问题也可以通过使用多个圆覆盖多边形得到的代理图形加速嵌入深度判断.
在理论上, 圆形装箱问题是经典的非线性连续优化问题, 其求解算法往往还涉及物理系统模拟.
高效的圆形装箱问题求解算法具有极其重要的理论与应用价值.


## 参考文献

- [1] X. Lai, J.-K. Hao, R. Xiao, and F. Glover, “Perturbation-Based Thresholding Search for Packing Equal Circles and Spheres,” INFORMS Journal on Computing, vol. 35, no. 4, pp. 725–746, 2023, doi: 10.1287/ijoc.2023.1290.
- [2] X. Lai, J.-K. Hao, D. Yue, Z. Lü, and Z.-H. Fu, “Iterated dynamic thresholding search for packing equal circles into a circular container,” European Journal of Operational Research, vol. 299, no. 1, pp. 137–153, May 2022, doi: 10.1016/j.ejor.2021.08.044.
- [3] E. Specht, “A precise algorithm to detect voids in polydisperse circle packings,” Proceedings of the Royal Society A: Mathematical, Physical and Engineering Sciences, vol. 471, no. 2182, p. 20150421, Oct. 2015, doi: 10.1098/rspa.2015.0421.
- [4] http://www.packomania.com


## SDK

### 下载地址

https://gitlink.org.cn/hust-smart-lab/NPBenchmark-SDK

### 目录结构

- `NPBenchmark-SDK/`: NPBenchmark 测试平台所有问题 SDK 根目录, 也是判题系统测评模块的根目录.
  - `Build/`: 所有问题 SDK 的项目配置文件目录.
    - `VisualStudio2019/`: 所有问题 SDK 的 Visual Studio 2019 的项目配置文件目录.
      - `PackUnequalCircleInSquare/`: 不等圆方形容器装箱问题的 SDK 的 Visual Studio 2019 的项目配置文件目录.
  - `PackUnequalCircleInSquare/`: 不等圆方形容器装箱问题的数据, SDK 代码, 和**算法可执行文件运行的工作目录**.
    - `ReadMe.md`: 本文件.
    - `Data/`: 测试用例与已知最优解等数据文件目录.
    - `Src/`: 源代码模板. 打包压缩时直接选中该目录或其中全部文件进行压缩.
        - `Main.cpp`: (**无需理解本文件内容**) (**提交后将被模板文件覆盖**) 程序入口 (`main()` 函数).
        - `Util.h`: (**无需理解本文件内容**) (**提交后将被模板文件覆盖**) 批量测试的常用工具函数库, 算法不应包含此头文件.
        - `PackUnequalCircleInSquareTester.cpp`: (**无需理解本文件内容**) (**提交后将被模板文件覆盖**) 数据文件解析, 结果检查, 批量测试.
        - `PackUnequalCircleInSquare.h`: (**重点理解本文件内容**) (**提交后将被模板文件覆盖**) 不等圆方形容器装箱算法的关键数据结构与接口定义.
        - `PackUnequalCircleInSquare.cpp`: (**重点理解本文件内容**) 解题者编写不等圆方形容器装箱算法的入口, 提供示例求解算法代码.
          - 解题者可自行修改此文件, 但必须实现 `solvePackUnequalCircleInSquare()` 函数, 否则将导致编译错误, 测试无法通过.
          - 若未新增其他代码文件, 可不用打包压缩, 直接提交该文件.
        - `SvgDrawer.h`: (**可删除的非必要文件**) 基于 Web 技术的计算结果可视化工具库.
        - 解题者可自行添加的文件和目录.
    - `Submission/`: 解题者提交文件的存储目录.
        - `用户名-年月日时分秒/`: 解题者 `用户名` 于 `年月日时分秒` 提交的压缩包解压后的目录. 自动编译时将被添加为附加包含目录 (`-I` 选项).
          - `用户名-年月日时分秒.exe`: 解题者 `用户名` 于 `年月日时分秒` 提交的压缩包中的源代码编译出的可执行文件.
          - `用户名-年月日时分秒.log`: 解题者 `用户名` 于 `年月日时分秒` 提交的压缩包中的源代码编译出的可执行文件的测试结果.


<details style="border: 1px solid #aaa; border-radius: 4px;">
<summary>旧版 SDK 提交要求 (使用最新版 SDK 可跳过本节内容)</summary>

## 旧版 SDK 提交要求 (使用最新版 SDK 可跳过本节内容)

### 命令行参数

程序应支持两个命令行参数, 依次为运行时间上限 (单位为秒) 和随机种子 (int).
算例文件已重定向至标准输入 `stdin`/`cin`, 标准输出 `stdout`/`cout` 已重定向至解文件 (如需打印调试信息, 请使用标准错误输出 `stderr`/`cerr`).
例如, 在控制台运行以下命令表示调用可执行文件 `pucs.exe` 在限时 600 秒, 随机种子为 12345 的情况下求解路径为 `../data/n50s.txt` 的算例, 解文件输出至 `sln.n50s.txt`:
```
pucs.exe 600 123456 <../data/n50s.txt >sln.n50s.txt
```

- 运行时间上限.
  - 超出运行时间上限后测试程序会强行终止算法, 请确保在此之前已输出解 (最好还能自行正常退出).
- 随机种子设置.
  - 使用 C 语言随机数生成器请用 `srand`.
  - 使用 C++ 随机数生成器 (如 `mt19937`) 请在构造时传参或调用 `seed()` 方法设置.


### 输入的算例文件格式

第一行给出空白字符分隔的 1 个整数和 2 个实数, 分别表示圆数 N, 重叠计算容差 E, 和最优方形容器边长参考值 R.
第二行给出空白字符分隔的 N 个实数 (数值精度在 `double` 表示范围内), 分别表示每个圆的半径.

例如, 以下算例文件表示需放置 2 个圆, 容差为 $10^{-15}$, 参考容器边长为 4.13.
```
2 1E-15 4.13
1 1.414213562373095
```


### 输出的解文件格式

输出 N 行实数表示 N 个圆相对正方形容器中心 (0, 0) 的位置, 第 i 行表示第 i 个圆的圆心坐标.
每行 2 个由空白字符分隔的实数, 分别为第 i 个圆的圆心横坐标和圆心纵坐标.

例如, 以下解文件表示 2 个半径为 1 的圆圆心坐标分别为 (0, -1) 和 (0, 1), 可计算出包络正方形容器边长为 2:
```
0 -1
0 1

```
</details>
