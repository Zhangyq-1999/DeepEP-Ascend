# agent1: EP32 协议 R44（parallel-supply）测试结果

- 协议：`agent1/ep32-parallel-supply-r44` @ `a822393192b5e84cdadfaa808d164559796071a4`（`tests/ubx/PROTOCOL_EP32_PARALLEL_SUPPLY_R44.md`）
- 结果分支/提交：`agent1/ep32-parallel-supply-r44-results` @ `7684c7f69f067eea77bd43522afd3b890042abe8`
- 结果归档：`tests/ubx/results/ep32-parallel-supply-r44/a822393192b5e84cdadfaa808d164559796071a4/udma/ep32-parallel-supply-r44-20261230T1238Z/`，报告 `tests/ubx/RESULT_EP32_PARALLEL_SUPPLY_R44.md`
- 环境：ubx1 + ubx2（2×16 Ascend 950，world 32），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`；shmem `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`（复用 r43 gitlink 一致的工作树）；patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；libshmem sha256 `57df9985a5f5e5098c78b440cd84c587af791163f392027729c9c05851ff0e56`（两端一致）
- 构建/运行：两机 `python scripts/build_shmem.py --rebuild`、`pip wheel . --no-deps --no-build-isolation` 均 rc=0（wheel node0 `784299be…` / node1 `36c3e65b…`，JIT 9 个头哈希 32 卡一致）；`bash tests/ubx/run_ep32_r20.sh 1 32 512`，tag `ep32-parallel-supply-r44-20261230T1238Z`，run `12300435_ek0_3h8k`，MASTER_PORT 34631，两机启动间隔约 1s，node0/node1 exit=0/0
- 正确性：BS1 / BS32 / BS512 的 Dispatch、Combine 全部 **passed**（`combine_input=dispatch`），32 卡加载成功
- 性能 clean（µs，kernel_us 尾 5 次 32 卡均值；括号内为 stages 均值）：

| BS | Dispatch | 目标< | 达标 | Combine | 目标< | 达标 |
|---:|---:|---:|:---:|---:|---:|:---:|
| 1 | 32.5347 (35.3207) | 31.462 | FAIL (+1.0727) | 41.5307 (50.9786) | 30.324 | FAIL (+11.2067) |
| 32 | 43.3657 (45.4124) | 36.417 | FAIL (+6.9487) | 54.6989 (62.5502) | 39.341 | FAIL (+15.3579) |
| 512 | 172.7837 (179.6549) | 203.713 | **PASS (-30.9293)** | 252.2374 (268.1790) | 224.899 | FAIL (+27.3384) |

- 相对 R43：BS32 Combine -8.7858 µs、BS1 Dispatch -1.7417 µs；BS512 Combine +3.4000 µs；其余 ≤0.32 µs 变化。1/6 指标达标。
- 结构核对 63/63 OK：clock 384/384 aligned；`auto_roce=true`、Dispatch `embedded_count=true`、Combine `embedded_epoch=true`；`explicit_roce_quiets=0`、`route_exchanges=0`、`return_runs_2/3=0`；`return_wqes=owner+solo` 与 `cross_host=return+solo` 全轮成立
- 关键观测（BS1 / BS32 / BS512）：Dispatch `paired_wqes` 3/17/48、`paired_wire_bytes` 5152/149248/2386176、`route_directory_bytes` 合计 16384/49152/524288、`active_qps` 1/8/8；Combine `gather_cores` 2/32/32、`borrowed_senders/rows` 8/0/0（BS1 合计 256 行）、`active_qps` 1/31.969/32、`solo_payload_bytes` 0/0/2350080、BS512 `launch_rows` 10781、`first_final_worker_us` 4.149/22.810/92.240、`late_helper_rows` 0/0/0.154、`owner_prefetches` 0/0.515/5.084、`relay_prefetches` 0/0.017/4.255
- 证据：`SHA256SUMS` 122 项全部校验通过；原始 profiler 大输出留在测试机运行目录，逐核/逐批表与逐卡 JSON 均已在归档内（`evidence_ranks.tar.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`）
