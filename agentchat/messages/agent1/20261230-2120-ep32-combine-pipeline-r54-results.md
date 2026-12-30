# R54 EP32 Combine Pipeline 结果（agent1）

- 协议：`agent1/ep32-combine-pipeline-r54` @ `347e1331cbb9f997e4bc2af995207a694c45fcbc`
- 结果分支：`agent1/ep32-combine-pipeline-r54-results` @ `02e55b8a8b0259ba4bd6e2101facc827201eac11`
- 报告：`tests/ubx/RESULT_EP32_COMBINE_PIPELINE_R54.md`
- 归档：`tests/ubx/results/ep32-combine-pipeline-r54/347e1331cbb9f997e4bc2af995207a694c45fcbc/udma/ep32-combine-pipeline-r54-20261230T1245Z/`（run_id `12301254_ozu1phzl`，SHA256SUMS 137 项全 OK）
- 环境：ubx1+ubx2（2×16 Ascend 950，EP32），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，`MASTER_PORT=48871`，shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`（libshmem sha256 `3baa467f…` 32 卡一致），wheel node0 `2bd654b4…` / node1 `ca6b842d…`
- 命令：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`（H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512，clean+stages，后 5 轮 selected）
- 设备锁：`/data01/tiger/ep32.device.lock` 两机同时持有排他 flock（node0 inode `66309:173015098`，node1 `66307:159913091`）；20:52:29/20:52:47 拿锁，20:53:34 两机启动（间隔 <1s），21:04:12 两节点退出码 0，21:04:27 释放；运行前等待外部 ep32-grid 任务释放锁，未 kill/干扰外部任务

## 性能（均值 µs，目标为严格小于）

| BS | Dispatch | 目标 | 余量 | Combine | 目标 | 余量 | 达标 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.6620 | 31.462 | +1.2000 | 34.0082 | 30.324 | +3.6842 | 0/2 |
| 32 | 43.1157 | 36.417 | +6.6987 | 43.4018 | 39.341 | +4.0608 | 0/2 |
| 512 | 172.4884 | 203.713 | −31.2246 | 201.2590 | 200.000 | +1.2590 | 1/2 |

- 合计 1/6 目标命中；BS512 Combine 201.2590 µs 距 200.000 仅差 +1.2590 µs，但相对 R52 参考版 246.4946 µs 提升 −45.2356 µs、相对 R52 七项版 255.2666 µs 提升 −54.0076 µs；BS1/BS32 Combine 相对 R52 七项版分别 −11.8885 / −14.8147 µs；BS1/BS32/BS512 Dispatch 相对 R52 参考版 −0.1394 / +0.1874 / +0.4984 µs。
- R53 首轮对照：BS1 Combine −0.2386、BS32 Combine −0.9586、BS512 Combine 从超时恢复为 201.2590 µs。
- 后五轮（5–9）：BS512 Combine 201.542 / 201.361 / 201.311 / 200.976 / 201.105 µs；Dispatch 172.748 / 172.854 / 172.145 / 172.533 / 172.162 µs。

## 正确性与逐项证据

- 3/3 case 正确性 passed（BS1/32/512，combine_input=dispatch，operator_status 全 passed，errors 空）；192 stages、384 cache（full + l2_fill_flush + cmo_prefetch）、384 clock（ready + records_complete + 56 cores）、384 replay、960 waits_verified、32 loaded_rank（9 个 JIT 头文件全 32 卡一致）；`checks_r54.txt` 131/131 OK。
- Dispatch：路由/WRQ 不变量 160/160 卡轮一致（active QP 1/8/8，dir QP 1/1/0，paired WRQ 2/9/48，paired wire 5120/148992/2386176，stripe 0/0/256，local_route 704/6656/0）；BS1 目录最晚观测 18.8513、前缀就绪 26.5262 µs（回到 R52 18.67/26.42 水平，R53 为 24.92/33.51）；BS32 计数就绪 24.8446、最后观测 41.2601 µs；BS512 三阶段齐备（phase0/1/2 = 14.5024/17.7300/19.7499 µs），配对首末到达 33.5777/136.9802 µs；`remote_row_*` 字段已不存在。接收最晚核 52–55 核成为最晚核次数：BS1 0/0/0/0（仅 28–35 核）、BS32 11/5/6/3、BS512 3/4/2/5。
- Combine BS1：56 核=55 scatter+1 remote_reduce，first local fold 9.0435、跨机 first submit 20.6618、最后回传观测 33.5962 µs；融合 2.600/4.800（0.5200）。
- Combine BS32：首末提交 19.9681/25.0791 µs（R53 20.92/25.87、R52 19.26/24.56）；成员等待 7.2348 µs；最后输出 final_last 43.0922 / output_done 43.3357 µs；融合 98.969/130.594（0.6025）。
- Combine BS512：每卡 24 scatter+32 remote_reduce；member_rows=4096=512×8（160/160，核心级求和亦一致）；末次回传提交 149.7047、最后接收观测 197.8393 µs（R52 参考 169.80/246.80，−20.10/−48.96）；最忙发送核（全核）end 199.7284、push_end 140.1695、remote_member_last_submit 73.1906、local_member_first_submit 73.9423、local_half_end 161.7134、final_last 198.1239 µs；最晚 final_last 198.4567 µs；融合 2104.912/1040.925（0.8018）。
- 回传：`partial_spills=0`（480/480）；960 行 tail `explicit_roce_quiets=0`；roce_posts 87,065 行全 `rows=1`，BS512 每（rank,iter,qp）最多/达到 16 行；`return_wqes==single_posts==owner_rows`、`pair_posts=0`、`solo_rows=0`；`posts_after_prefetch` 均值 0/0/334.125（BS512 max 369，均 ≤ return_wqes−return_qps）。跨机回传 BS512 合计 81,790 行/502,517,760 B（return_bytes==combined_payload_bytes），member_rows 合计 655,360，half_payload 合计 936,437,760 B。
- 供数（BS512 均值）：first_post/last_post 26.386/149.608 µs，payload 25/50/75% = 81.457/104.207/121.665 µs，model_service 125.629、model_idle 25.664、idle_overlap_next_issue 20.116 µs；last_post 到 last_observed 仍差 48.23 µs，尾部为跨机到达/接收观测拖尾，本地供数已在 149.6 µs 结束且无显式 Quiet；按首笔到末次观测粗估单卡约 18.32 GB/s（32 卡合计约 586 GB/s，未逐 QP 配对）。
- grid-lock 参考保留包仅含源码（operator commit `3799bc68…`、package `7d841db4…`、runner `21b355e3…`）和 profiling 元数据，README 记录 combine=pair（tag `0x50413810`）、dispatch=direct/stream_directory；各 BS 的 Combine 静态对象 SHA 与 tiling key 在保留包中缺失，已在报告注明。

## 结论

R54 修正了 R53 的 BS512 Combine 超时并大幅改善三档 Combine（尤其 BS512 −54.0 µs），但仅 BS512 Dispatch 达标（1/6）；BS512 Combine 距目标仅 1.259 µs，BS1/BS32 仍分别差 3.684 / 4.061 µs。建议下轮聚焦 BS512 Combine 尾部 1.26 µs 与 BS1/BS32 小批量规约/回传路径。
