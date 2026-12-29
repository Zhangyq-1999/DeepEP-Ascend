# EP32 Remote-First R32 真机结果

## 版本与状态

- 被测公开仓提交 `7ed4aea8ad33d279b800f7c258aa61a69c5e1bc7`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- CANN 版本 `9.2.0`
- 运行编号 `ep32-remote-first-r32-20261229T113017Z`
- 运行状态 `completed`
- world size 32，H4096，E640，TopK8，BF16，Shared Smooth INT8 Dispatch

## 结果

| BS | Dispatch clean | Combine clean | 正确性 |
| ---: | ---: | ---: | --- |
| 1 | 41.404 us | 63.337 us | passed |
| 32 | 58.176 us | 81.144 us | passed |
| 512 | 171.073 us | 366.541 us | passed |

延迟取后 5 轮的 32 卡统计。汇总来自 `summary.json` 和 `r32_summary.csv`。

## 流水与缓存口径

本轮使用 `ep32-stages`，三档都生成了 Dispatch 和 Combine 的 stages 流水数据。`clean` capture 包含 L2 刷新、64 KiB ICache NOP 和有效激活预取。BS512 已完成 clean 和 stages 流程，但按中途停止指示没有再单独运行 `l2_only` 与 `icache_only`。

结果包包含 `combine_tail.csv`、`dispatch_tail.csv`、`combine_cores.csv`、`dispatch_cores.csv`、`combine_unflushed_cores.csv`、`combine_cache.csv`、`combine_cache_stages.csv` 和 `iterations.csv`。逐 rank 的 progress 与 stages 文件已压缩保存。

## 构建记录

- EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 两端安装的 `libshmem.so` SHA256 `52d8897195dc37ca594fed2f41c811ee81a347b9244c9401f413c538b208863e`
- ubx1 wheel SHA256 `bc5772fb8e689d4179eded3662d6fe1451f03b1d31db2faaa1daca499bb8842b`
- ubx2 wheel SHA256 `4066b286a442c2de39f42f057d7e41fefa5e475b12c38882baa988c2d8e41b52`

R32 远端提交的 CMake manifest 字段检查与 `build_shmem.py` 生成的七字段 manifest 不一致。为完成真机验证，只在独立 R32 checkout 放宽了字段数量硬编码，保留了具体字段和 HNS_1825 校验。公开仓源码未修改。原始 profiler 目录约 2.7 GB，继续保留在测试机，结果分支只放压缩证据。
