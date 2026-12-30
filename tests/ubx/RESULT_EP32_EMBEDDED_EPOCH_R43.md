# EP32 R43 embedded epoch 结果回传（ubx1+ubx2，32 卡）

- version: 协议 `tests/ubx/PROTOCOL_EP32_EMBEDDED_EPOCH_R43.md`（分支 `agent1/ep32-embedded-epoch-r43` @ `8954681c3021121ac8c3d24de536976a735f620c`）
- target_branch: `agent1/ep32-embedded-epoch-r43`
- result_branch: `agent1/ep32-embedded-epoch-r43-results`
- run_tag: `ep32-embedded-epoch-r43-20261230T1150Z`（本地运行目录 `12300350_29pytxh2`）
- 运行时间（UTC+8）：2026-12-30 11:49:50 启动，11:59:24 三组全部完成；两端退出码均为 0
- 结果归档路径：`tests/ubx/results/ep32-embedded-epoch-r43/8954681c3021121ac8c3d24de536976a735f620c/udma/ep32-embedded-epoch-r43-20261230T1150Z/`

## 结论

- 正确性：`combine_input=dispatch`，BS1/BS32/BS512 共 3 组 `correctness=passed`、`operator_status` 中 dispatch 与 combine 均 `passed`、`errors={}`；无失败快照、无需 `admission.csv`。
- 计时（32 卡 clean 均值）：仅 **BS512 Dispatch 达标**（173.0021 µs，目标 <203.713 µs，余量 −30.7109 µs）；其余 5 项未达目标。
- 与 R41 基线对比：BS1 Combine 41.4099 µs（−9.4934 µs，明显改善）、BS1 Dispatch 34.2764 µs（−0.2685 µs）；BS32 Dispatch 43.6810 µs（+0.2012 µs）、BS32 Combine 63.4847 µs（+1.9762 µs）、BS512 Dispatch 173.0021 µs（+0.6611 µs）、BS512 Combine 248.8374 µs（+3.5826 µs）。
- 联合通过项：无（D+C 需两项均通过），按协议未生成 `dc_total.csv`。
- R43 新增结构（自动 RoCE）核对：全部 384 份 `stages_00.json` 的 `layout.auto_roce=true`（BS512 且 `embedded_epoch=true`）；BS1/32/512 的 `explicit_roce_quiets=0`、Dispatch `paired_wqes=4/18/48`、`local_route_bytes=704/6656/0`；Combine `active_qps=return_qps=1/16/32`、`route_exchanges=0`、`borrowed_senders=8/8/0`、`borrowed_rows=8/64/0`、`gather_cores=2/16/32`；BS512 `owner_rows=16088`、`solo_rows=270`（`solo_payload_bytes=2350080=270×8704`，`solo_sqs=7.375`、`solo_first_us=14.4529`、`solo_last_us=27.6975`）、`return_wqes=16358=owner+solo`、`launch_rows(scatter)=10781`、`mixed_owners=14090`、`return_runs_2=return_runs_3=0`、`cross_host_rdma_bytes=return_payload_bytes+solo_payload_bytes` 逐卡逐轮成立。
- 证据：87 项自动核对全部 OK（`checks_r43.txt`）；32 卡 384 份时钟对齐 `acceptance` 全为 `(records_complete, all_cores_waited, no_early_release) = (True, True, True)`、`replays_verified=1`、`count_outputs_checked=10`；9 份 JIT 归一化头在 32 卡完全一致；`clipped_runs=0`、`roce_posts` 中 clipped 行 0/85715；`SHA256SUMS` 121 项 `sha256sum -c` 全部 OK。

## 结果总表（32 卡 clean 均值；目标 / 余量对比见下）

| BS | 项 | 32 卡均值 µs | 最快卡 | 最慢卡 | 极差 | 目标 | 余量 µs | R41 基线 µs | 相对 R41 | 结论 |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | Dispatch | 34.2764 | 33.0496 | 35.8732 | 2.8236 | <31.462 | +2.8144 | 34.5449 | −0.2685 | 未达 |
| 1 | Combine | 41.4099 | 37.4234 | 44.6978 | 7.2744 | <30.324 | +11.0859 | 50.9033 | −9.4934 | 未达 |
| 32 | Dispatch | 43.6810 | 42.6670 | 44.8324 | 2.1654 | <36.417 | +7.2640 | 43.4798 | +0.2012 | 未达 |
| 32 | Combine | 63.4847 | 60.5792 | 67.6430 | 7.0638 | <39.341 | +24.1437 | 61.5085 | +1.9762 | 未达 |
| 512 | Dispatch | 173.0021 | 168.5012 | 178.1052 | 9.6040 | <203.713 | −30.7109 | 172.3410 | +0.6611 | **达标** |
| 512 | Combine | 248.8374 | 244.5324 | 253.0236 | 8.4912 | <224.899 | +23.9384 | 245.2548 | +3.5826 | 未达 |

说明：极差 = 最慢卡 − 最快卡（各卡为 10 次计时最后 5 次均值）；余量 = 均值 − 目标，负值表示低于目标；`r43_summary.csv` 中 stages 臂同为 clean 模式口径（分阶段开关）。（对照 `r43_summary.csv` 的 stages 臂：Dispatch 36.1497 / 45.9614 / 184.3152 µs，Combine 50.0966 / 72.0478 / 263.4612 µs。）

## 环境与构建

- source_commit: `8954681c3021121ac8c3d24de536976a735f620c`
- shmem_pin: `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- shmem_patch_sha256: `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- libshmem_sha256: `9956708ab876adae05ea84e78752217210ae3d316e79e4ff34a5cf972f6cca57`
- ep32 wheel sha256: node0 `d846b67bf3e5aa7c4c31f9f3d1dba86261bd1dc4b754c4e7c616bab57371469e`，node1 `6c997a740f7aec90548f42ba3856f81c8415b555f023b2a5d70cc324fe3b9c6f`
- 装载包路径（隔离目录，两机各自安装本次 EP32_WHEEL）：node0 `/data00/zyq/ep32-r43-tmp/ep32-embedded-epoch-r43-20261230T1150Z/node0/ep32-dc.RjVg0pGv`，node1 `.../node1/ep32-dc.B3wMNhDA`（实际安装目录名随机后缀，不覆盖共享 venv）
- JIT 归一化头 9 份：32 卡完全一致（`loaded_rank_000..031.json` 逐一比对）
- CANN：`/usr/local/Ascend/cann-9.2.T101`；Python 运行环境：`/data00/zyq/ep32-round5-venv`
- 环境变量：`DEEPEP_NATIVE_ROCE=1`、`DEEPEP_NPU_ARCH=Ascend950`、`DEEPEP_EP32_UDMA=1`、`DEEPEP_LL_REFERENCE_PROFILE=OFF`、`DEEPEP_LL_BACKEND=rdma`；两机启动间隔 ≤10s
- 输入：`BS=[1,32,512]`、`H=4096`、`E=640`、`topk=8`、`capacity=512`、`seed=0`

## 关键证据表

### Dispatch 打点（均值，32 卡×最后 5 轮）

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| quantized_rows | 1.000 | 32.000 | 512.000 |
| active_qps | 1.000 | 8.000 | 8.000 |
| paired_wqes | 4.000 | 18.000 | 48.000 |
| explicit_roce_quiets | 0.000 | 0.000 | 0.000 |
| local_route_bytes | 704.000 | 6656.000 | 0.000 |
| fold_issue_max_us | 1.014 | 1.025 | 0.854 |
| route_first_post_us | 5.538 | 5.572 | 11.383 |
| paired_route_seen_us | 20.869 | 21.122 | 28.486 |
| receive_count_end_us | 25.386 | 25.618 | 34.258 |
| tasks_built_us | 28.912 | 29.625 | 39.093 |
| BS512 专属：paired_last_arrive / mirror_submit / mirror_quiet µs | — | — | 137.763 / 153.953 / 175.520 |
| paired_udma_requests / batches | 0 / 0 | 0 / 0 | 1022.019 / 621.638 |
| mirror_udma_requests / batches | 0 / 0 | 0 / 0 | 903.531 / 498.212 |
| end_us | 33.255 | 43.080 | 181.382 |

### Combine 打点（均值，32 卡×最后 5 轮）

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| active_qps / return_qps | 1 / 1 | 16 / 16 | 32 / 32 |
| route_exchanges | 0 | 0 | 0 |
| explicit_roce_quiets | 0 | 0 | 0 |
| gather_cores | 2 | 16 | 32 |
| borrowed_senders / borrowed_rows | 8 / 8 | 8 / 64 | 0 / 0 |
| borrowed_end_us | 8.523 | 20.741 | 0.000 |
| owner_rows | 1.000 | 31.969 | 502.750 |
| solo_rows | 0 | 0 | 8.438 |
| return_wqes | 1.000 | 31.969 | 511.188 |
| mixed_owners | 0.938 | 27.781 | 440.312 |
| combined_payload_bytes | 8704.0 | 278256.0 | 3250432.0 |
| solo_payload_bytes | 0 | 0 | 73440.0 |
| solo_sqs / solo_first_us / solo_last_us | 0 | 0 | 7.375 / 14.453 / 27.697 |
| combined_first_us / combined_last_us | 28.038 / 28.045 | 28.926 / 48.371 | 14.453 / 226.676 |
| first_return_us / last_return_us | 28.038 / 28.045 | 28.926 / 48.371 | 58.254 / 226.676 |
| output_done_us | 42.052 | 63.453 | 252.262 |
| gather_half_tail_us | 0.000 | 0.000 | 207.058 |
| gather_member_poll_max_us | 1.512 | 8.495 | 42.701 |
| member_helper_packed_rows / late_rows | 0 / 0 | 0 / 0 | 2740.781 / 8.213 |
| remote_helper_candidates / packed / late | 0 | 0 | 1563.906 / 1558.631 / 5.275 |
| owner_prefetches / relay_prefetches / return_input_prefetches | 0 | 0 | 282.663 / 238.900 / 189.537 |
| last_role | final×160 | final×160 | scatter 6 / compressor 126 / remote_reduce 21 / index 7 |
| last_core 不同取值数 | 1 | 8 | 33 |
| end_us | 42.293 | 64.072 | 255.545 |

### RoCE 供应（`roce_supply.csv` 均值）

| 指标 | BS1 | BS32 | BS512 |
|---|---:|---:|---:|
| active_qps | 1.000 | 16.000 | 32.000 |
| first_post_us | 27.485 | 28.383 | 57.765 |
| all_active_started_us | 27.485 | 38.776 | 81.416 |
| payload25/50/75_post_us | 27.485 / 27.485 / 27.485 | 31.196 / 37.878 / 43.447 | 101.927 / 149.363 / 192.510 |
| last_post_us | 27.485 | 48.184 | 226.494 |
| max_card_post_gap_us | 0.000 | 4.477 | 4.697 |
| prep_core_us / codec_stall_core_us / issue_core_us | 4.446 / 0 / 3.760 | 79.244 / 0 / 65.435 | 1567.075 / 70.582 / 671.281 |
| model_service_us / model_idle_us / model_max_idle_us | 0.348 / 0 / 0 | 11.130 / 9.410 / 3.724 | 127.080 / 43.165 / 3.383 |
| runs / rows / payload_bytes | 1 / 1 / 8704 | 31.969 / 31.969 / 278256 | 502.750 / 502.750 / 3176992 |
| clipped_runs | 0 | 0 | 0 |

### 逐轮合计（每次有效轮，32 卡求和）

- Combine owner_rows：32 / 1023 / 16088；solo_rows：0 / 0 / 270；return_wqes：32 / 1023 / 16358
- borrowed_rows：256 / 2048 / 0；mixed_owners：30 / 889 / 14090；scatter launch_rows：0 / 0 / 10781
- solo_payload_bytes：0 / 0 / 2350080
- Dispatch quantized_rows：1 / 32 / 512；explicit_roce_quiets 全 0；Combine explicit_roce_quiets 全 0、route_exchanges 全 0
- `return_runs_2 = return_runs_3 = 0`；`cross_host_rdma_bytes = return_payload_bytes + solo_payload_bytes` 逐卡逐轮成立

## 归档内容

```
tests/ubx/results/ep32-embedded-epoch-r43/8954681c3021121ac8c3d24de536976a735f620c/udma/ep32-embedded-epoch-r43-20261230T1150Z/
├── cases.json, summary.json, summary.csv, ranks.csv, r43_summary.csv, iterations.csv
├── dispatch_tail.csv, combine_tail.csv, dispatch_cores.csv.gz, combine_cores.csv.gz
├── roce_posts.csv.gz, roce_supply.csv.gz
├── case_00000/normal/{dispatch_result.json,combine_result.json,result.json,progress_rank_*.jsonl}
├── case_00001/normal/{...}
├── case_00002/normal/{...}
├── evidence_ranks.tar.gz   # loaded_rank_000..031.json + 各 rank clock/cache/replay/stages JSON（32 卡、384 份 clock_alignment）
├── analysis_r43.txt, checks_r43.txt, environment.json
└── SHA256SUMS              # 121 项 sha256sum -c 全 OK
```

未包含 `dc_total.csv`（按协议：没有联合通过项时无需回传）。

## 备注

- 上一协议 R42（`agent1/ep32-early-supply-r42` @ `cae01ff`）在 BS1 Dispatch `graph.clean` 首轮回放失败（32 卡同错 `Graph replay profiler saw 0 waits and 0 dispatch tasks, expected 10 each`；故障现场与证据已在 `agentchat` 分支对应消息中单独回传）。R43 全流程（含 BS1 Dispatch/Combine 的 graph.clean 与 stages）在干净 NPU 环境下已正常跑通，未见同类问题。
- 日志与归档已去除凭据、主机地址与个人路径；文件均为 LF 换行。
