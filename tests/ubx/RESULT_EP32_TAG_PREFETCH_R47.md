# EP32 tag-prefetch 协议 R47 结果

- 协议：`agent1/ep32-tag-prefetch-r47` @ `25ba4eaa155713455c7b25832a8be043f6405828`（`tests/ubx/PROTOCOL_EP32_TAG_PREFETCH_R47.md`）
- 结果分支：`agent1/ep32-tag-prefetch-r47-results`
- 环境：ubx1 + ubx2，2×16 Ascend 950，world_size=32；容器 `zyq_deepep_ubx1` / `zyq_deepep`
- 运行：tag `ep32-tag-prefetch-r47-20261230T0755Z`，run `12300755_q6xais1l`，MASTER_PORT 41771；两机 runner 退出码均为 0；单次初始化按 BS1 → BS32 → BS512 顺序跑完 clean + stages
- 配置：H4096，E640，TopK8，容量 512，normal seed 0；Dispatch BF16 输入、Shared Smooth INT8；Combine BF16；真实 Dispatch handle 串联（`combine_input=dispatch`）
- 运行门禁：测试期间同时持有 ubx1/ubx2 宿主机 `/data01/tiger/ep32.device.lock` 排他 flock（inode 173015098 / 159913091）。

## 结论摘要

- 正确性：BS1 / BS32 / BS512 的 Dispatch、Combine 均 **passed**，`errors` 均为空；`status=completed`，`world_size=32`，3 个 case 全部完成。
- 性能：6 个 clean 指标中 **1/6 达标**，仅 BS512 Dispatch 通过。
- 相对 R46：R47 的 Combine 三档全部回退，BS1 +0.75 µs、BS32 +3.46 µs、BS512 **+25.33 µs**；Dispatch BS1 +0.23 µs、BS32 -0.29 µs、BS512 -0.55 µs。
- 本轮 tag-prefetch/短任务规约/帧内通知/RoCE 描述符提前构造等改动没有带来 Combine 收益，BS512 Combine 的严重回退需要在后续版本复查。

## Clean 耗时（µs，32 卡 kernel_us 尾 5 次均值）

| BS | 算子 | 均值 | 最快 | 最慢 | 极差 | stages 均值 | 目标 (<) | 与目标差 | 达标 | R46 均值 | ΔR46 | 正确性 |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|:---:|
| 1 | Dispatch | 32.5798 | 31.4790 | 33.5860 | 2.1070 | 34.5057 | 31.462 | +1.1178 | FAIL | 32.3482 | +0.2316 | passed |
| 1 | Combine | 44.2291 | 40.1464 | 48.0214 | 7.8750 | 51.1422 | 30.324 | +13.9051 | FAIL | 43.4789 | +0.7502 | passed |
| 32 | Dispatch | 42.1315 | 40.8548 | 43.3088 | 2.4540 | 45.0451 | 36.417 | +5.7144 | FAIL | 42.4218 | -0.2903 | passed |
| 32 | Combine | 57.8768 | 56.3726 | 59.9560 | 3.5834 | 66.0616 | 39.341 | +18.5358 | FAIL | 54.4124 | +3.4644 | passed |
| 512 | Dispatch | 172.0152 | 166.9848 | 176.2960 | 9.3112 | 182.0323 | 203.713 | -31.6978 | **PASS** | 172.5686 | -0.5534 | passed |
| 512 | Combine | 265.7153 | 262.0580 | 269.8532 | 7.7952 | 294.4493 | 224.899 | +40.8163 | FAIL | 240.3878 | **+25.3275** | passed |

D+C 合计：BS1 76.8089（R46 75.8271，+0.9818）；BS32 100.0083（R46 96.8341，+3.1742）；BS512 437.7305（R46 412.9564，+24.7741）。

## 环境与一致性

- 源码 HEAD `25ba4eaa155713455c7b25832a8be043f6405828`；`implementation=ndr-hns1825`，`core_protocol=36`，`combine_host_protocol=0`，`transport=rdma`，`rdma_compiled=true`。
- 两机 runner 退出码均为 0；`summary.json` 中 3 个 case 均 `correctness=passed`、`operator_status={dispatch: passed, combine: passed}`、`errors={}`。
- 9 份启动/JIT 头文件哈希见 `environment.json` 的 `ep32_headers`；两机 `loaded_rank_000..031.json` 共 32 份随归档提交。
- 原始 profiler 大输出、逐核 `stages_00.json` 与完整 evidence 证据包体量较大，保留在测试机运行目录；本次结果分支先提交关键数据快照。

## 归档

路径：`tests/ubx/results/ep32-tag-prefetch-r47/25ba4eaa155713455c7b25832a8be043f6405828/udma/ep32-tag-prefetch-r47-20261230T0755Z/`

内容：
- 汇总：`r47_summary.csv`、`iterations.csv`、`summary.json`、`cases.json`、`summary.csv`、`ranks.csv`、`environment.json`、`checks_r47.txt`
- 原始结果：`case_00000..2/normal/{result,dispatch_result,combine_result}.json` 与 `progress_rank_000..031.jsonl`
- 加载记录：`loaded_rank_000..031.json`
- 日志：`logs/`（两机构建/轮子/shmem/runner 日志、退出码、启动脚本；机器地址已脱敏）
- 校验：`SHA256SUMS`
