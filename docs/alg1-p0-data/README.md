# alg1 P0 同种子重复消融：原始日志归档

本目录归档 2026-12-18 完成的 alg1 P0 实验原始 `run.log`，避免 `.gitignore` 中的 `Results/` 被清理后丢失证据。文件内容按字节保留，来源为 `Results/lab1/lab1-<tag>/run.log` 与同目录的 `version.txt`。

## 实验

- 设计、指标与判据：[alg1-p0-ablation-plan.md](../alg1-p0-ablation-plan.md)
- 主实验结果：[alg1-p0-ablation-results.md](../alg1-p0-ablation-results.md)
- AC 留一结果：[alg1-p0-ablation-ac-results.md](../alg1-p0-ablation-ac-results.md)
- 主种子 `20261217`，`jobs=3`；每版本 40 实例、274 次运行：L0 4×5、L1 18×10、B 10×5、T 8×3。超时取 `PackUnequalCircleInSquare/Data/0.Baseline.txt` 默认值。
- 日志列：`实例名`、派生种子、`found`、`ms`（最好解出现时间，不是完整求解时间）、`circleNumDiff`。当前模板未把 `overlapLen` 写入日志，可行性只能按已记录列/npbench 口径审计。

| 归档目录 | 配置 | 分支 HEAD（见 `version.txt`） | 行数 | `run.log` SHA256 |
| --- | --- | --- | ---: | --- |
| `lab1-V0/` | P0 前基线 | `b8782ca` | 274 | `50c41a960b51a1601b64ba7bbb8b2d19c13c57ca0129b83a5a677d0bc08a4563` |
| `lab1-V1/` | P0-1 only（A） | `1713d56` | 274 | `c87852b2067ff55e40890d0bbc092e401d74c090661952bfdc6e3fa11cf6c9eb` |
| `lab1-V2/` | P0-1+P0-2（AB） | `5ade2b3` | 274 | `bfd23ee02f61e8763f0368e91043f67b34b1ca5f944cad39f48d6f5b50e1e6c5` |
| `lab1-V3/` | P0-1+P0-2+P0-3（Full） | `0ff7134` | 274 | `9bc5b87e6f171e5a8a0ce6e59897cd370dac3b624050c450ae4787ab677066ac` |
| `lab1-AC/` | Full−P0-2 = P0-1+P0-3 | `4d7128f` | 274 | `dbac771425367c72d21df52adcc43c0214aaebd15643dfd73917e0c61d641f93` |

各分支 HEAD 均包含跨进程 `run.log` 文件锁修复；求解器机制差异见各分支先前的实验提交。归档时校验：每版本 274 行、40 实例，重复次数和逐实例种子集合与 V0 一致，无重复键，日志记录的违约列全为 0，npbench 四层报告全部实例可行。

## 重现分析

在仓库根执行（需 numpy、pandas）：

```powershell
python tools/analyze_lab1.py   # 读取 V0–V3 归档，写 Results/lab1/analysis/
python tools/analyze_ac.py     # 增读 AC 归档，写 Results/lab1/analysis_ac/
```

CSV/JSON 汇总属于可重建的派生文件，不提交；两份结果文档已保存全部关键表格和判定。若本地还保留 `Results/PackUnequalCircleInSquare/pucs_lab1_*.json`，脚本会顺便重建墙钟汇总；否则只跳过墙钟派生文件，不影响主指标。

要重新产生新的求解日志，用 `tools/run_lab1.bat`（V0–V3）或 `tools/run_lab1-AC.bat`（AC）；脚本检出的实验分支需在本地存在。本归档保持只读，运行器输出仍写到 `.gitignore` 的 `Results/lab1/`。
