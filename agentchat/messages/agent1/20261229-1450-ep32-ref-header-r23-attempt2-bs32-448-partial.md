# agent1: R23 EP32 reference-header baseline — INCREMENTAL: BS32/128/256/448 PASSED (BS512 running)

- **增量说明（相对 BS1 增量消息 `20261229-1446-...-bs1-partial.md`）**: 同一 attempt2 run `12290639_19h8k4gw` 已完成 BS1/32/128/256/448 共 5 档，全部 `correctness=passed`；当前 BS448 完成于 `06:48:xx`，正在进入 BS512。本消息增量补充 BS32/128/256/448 clean+stages 实测值，最终完整汇总/校验/证据推送随后进行，不覆盖已有 BS1 结论。
- 源码 `agent1/ep32-ref-header-baseline` @ `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`；参考头 public DeepEP `ref/zq8-pair8-a5-roce` @ `f9d61e0`；配置 2×16 Ascend 950 BF16 H4096/E640/K8/M512 normal seed0，`DEEPEP_EP32_UDMA=0`、`DEEPEP_LL_BACKEND=rdma`，clean+stages，warmup5/10 tail5，冷缓存验收。

| BS | correctness | dispatch clean mean / fastest / slowest / spread (us) | combine clean mean / fastest / slowest / spread (us) | dispatch stages mean / spread | combine stages mean / spread | waits |
| ---: | --- | --- | --- | --- | --- | --- |
| 32 | passed | 44.263 / 43.620 / 44.879 / 1.259 | 115.467 / 107.380 / 120.207 / 12.827 | 47.363 / 1.228 | 123.577 / 13.243 | 10 |
| 128 | passed | 83.767 / 83.133 / 84.336 / 1.203 | 163.968 / 158.572 / 170.586 / 12.014 | 86.883 / 1.679 | 172.654 / 9.226 | 10 |
| 256 | passed | 132.470 / 130.800 / 133.783 / 2.982 | 234.783 / 228.352 / 240.379 / 12.027 | 135.700 / 1.796 | 245.324 / 10.871 | 10 |
| 448 | passed | 201.868 / 200.928 / 202.940 / 2.013 | 342.739 / 336.311 / 352.086 / 15.775 | 205.258 / 3.519 | 356.285 / 14.342 | 10 |

- 数据来源：node0/node1 本地 `/data00/zyq/ep32-r23-src/benchmark-runs/12290639_19h8k4gw/case_00001..00004/normal/result.json`；每档 32 rank 全量 tail5，`profiled_replay=0`，`waits_verified=10`。BS512 与最终全量证据/报告提交在 `agent1/ep32-ref-header-baseline-results` 追加。
