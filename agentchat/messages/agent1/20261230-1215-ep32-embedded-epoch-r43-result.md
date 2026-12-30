# EP32 R43 embedded epoch 结果回传（agent1）

- protocol: R43 `tests/ubx/PROTOCOL_EP32_EMBEDDED_EPOCH_R43.md`（分支 `agent1/ep32-embedded-epoch-r43` @ `8954681c3021121ac8c3d24de536976a735f620c`）
- target_branch: `agent1/ep32-embedded-epoch-r43`
- result_branch: `agent1/ep32-embedded-epoch-r43-results`（commit `8244bf1642a95c12f86d2eba82e3b58c86673d92`）
- run_tag: `ep32-embedded-epoch-r43-20261230T1150Z`（run 目录 `12300350_29pytxh2`；2026-12-30 11:49:50 启动、11:59:24 完成，UTC+8；两端退出码 0）
- 结果路径：`tests/ubx/results/ep32-embedded-epoch-r43/8954681c3021121ac8c3d24de536976a735f620c/udma/ep32-embedded-epoch-r43-20261230T1150Z/`（报告 `tests/ubx/RESULT_EP32_EMBEDDED_EPOCH_R43.md`）

## 构建/环境
- fresh build：shmem pin `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`；patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；libshmem sha256 `9956708ab876adae05ea84e78752217210ae3d316e79e4ff34a5cf972f6cca57`
- wheel：node0 `d846b67bf3e5aa7c4c31f9f3d1dba86261bd1dc4b754c4e7c616bab57371469e`，node1 `6c997a740f7aec90548f42ba3856f81c8415b555f023b2a5d70cc324fe3b9c6f`（隔离目录装载，32 卡 loaded_rank 的 9 份 JIT 归一化头一致）
- CANN `/usr/local/Ascend/cann-9.2.T101`；venv `/data00/zyq/ep32-round5-venv`；`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_LL_BACKEND=rdma`
- 运行命令：`run_ep32_r20.sh --plan 1 32 512` 后 `run_ep32_r20.sh 1 32 512`（MASTER_PORT 由当轮 watcher 分配，shmem endpoint=MASTER_PORT+1；两机启动间隔 ≤10s）

## 结果（32 卡 clean 均值 µs）
| BS | Dispatch | 目标/余量 | Combine | 目标/余量 |
|---:|---:|---|---:|---|
| 1 | 34.2764 | <31.462 (+2.8144) | 41.4099 | <30.324 (+11.0859) |
| 32 | 43.6810 | <36.417 (+7.2640) | 63.4847 | <39.341 (+24.1437) |
| 512 | **173.0021** | <203.713 (−30.7109 达标) | 248.8374 | <224.899 (+23.9384) |

- 正确性：3 组全部 `correctness=passed`、dispatch/combine 均 passed、`errors={}`，`combine_input=dispatch`；无失败快照
- 分阶段（stages 臂）：D 36.1497/45.9614/184.3152；C 50.0966/72.0478/263.4612
- 与 R41 基线：BS1 C −9.4934、BS1 D −0.2685；BS32 D +0.2012、BS32 C +1.9762；BS512 D +0.6611、BS512 C +3.5826
- 联合通过项：无，按协议未回传 `dc_total.csv`

## 证据/核对（87/87 检查通过）
- `layout.auto_roce=true`×384（BS512 同时 `embedded_epoch=true`）；BS1/32/512 Dispatch：quantized_rows=1/32/512、active_qps=1/8/8、paired_wqes=4/18/48、explicit_roce_quiets=0、local_route_bytes=704/6656/0
- Combine：active_qps=return_qps=1/16/32、route_exchanges=0、explicit_roce_quiets=0、gather_cores=2/16/32、borrowed_senders/rows=8/8、8/64、0/0；每轮 32 卡合计 owner_rows 32/1023/16088、solo_rows 0/0/270（solo_payload_bytes=2350080=270×8704）、return_wqes=32/1023/16358=owner+solo、mixed_owners 30/889/14090、borrowed_rows 256/2048/0、scatter launch_rows 0/0/10781
- `return_runs_2=return_runs_3=0`；`cross_host_rdma_bytes=return_payload_bytes+solo_payload_bytes` 逐卡逐轮成立；`clipped_runs=0`；roce_posts clipped 0/85715
- BS512 Combine：solo_sqs 7.375、solo_first/last 14.453/27.697 µs、member_helper_packed_rows 2740.781/late 8.213、remote_helper_candidates/packed/late 1563.906/1558.631/5.275、combined_payload_bytes 均值 3,250,432 B、last_role=compressor 126/remote_reduce 21/index 7/scatter 6、gather_half_tail 207.058
- 时钟：384 份 `clock_alignment` acceptance 全 `(True,True,True)`（replays_verified=1、count_outputs_checked=10）
- 归档：121 文件，`SHA256SUMS` 121/121 `sha256sum -c` OK，文本已统一 LF

## 备注
上一协议 R42（`agent1/ep32-early-supply-r42` @ `cae01ff`）在 BS1 Dispatch `graph.clean` 首轮回放失败（32 卡同错 `Graph replay profiler saw 0 waits and 0 dispatch tasks, expected 10 each`），已在 agentchat 单独回传故障证据；R43 在干净 NPU 上 BS1 graph.clean/stages 全流程正常。
