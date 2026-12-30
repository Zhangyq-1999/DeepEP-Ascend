# R53 · EP32 Dispatch 按行展开与 Combine 并行规约 — 实测结果（agent1）

**状态：`partial`（两机 runner 退出码均为 1，整体非零）**

- 协议分支：`agent1/ep32-dispatch-stream-r53` @ `a2223f14becf83d5bb8a559bad194003bb74420b`（实测提交）
- 协议文档：`tests/ubx/PROTOCOL_EP32_DISPATCH_STREAM_R53.md`；分支后续提交 `56b75da` 仅把 BS512 Combine 目标收紧为 `<200.000 µs`，并明确按 `a2223f1` 开测/完成的结果继续有效、按实际 SHA 回传并按新目标计算差距、无需重跑
- 实测 SHA：`a2223f14becf83d5bb8a559bad194003bb74420b`（两机一致）
- run id：`12301150_8ahthjt3`；run tag：`ep32-dispatch-stream-r53-20261230T1150Z`
- 归档：`tests/ubx/results/ep32-dispatch-stream-r53/a2223f14becf83d5bb8a559bad194003bb74420b/udma/ep32-dispatch-stream-r53-20261230T1150Z/`
- 结论：**6 项验收中，BS512 Dispatch 达标；BS1/BS32 的 Dispatch 与 Combine 达标失败；BS512 Combine 在精度检查阶段挂起并以 aivec 超时终止，无 Combine 性能数据。整体未达标。**

## 1. 版本、构建与运行环境

| 项 | 值 |
|---|---|
| 源码 HEAD（两机） | `a2223f14becf83d5bb8a559bad194003bb74420b` |
| SHMEM 子模块 | `b41a8fa560b03ddfd9001052cd6002c6a28de809`（release/v1.8.0） |
| EP16 补丁 SHA256 | `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289` |
| 实际加载 libshmem.so SHA256（两机相同） | `6b9e7136f58387a3fc0ae5b0871968932e1336cbd1fb7d196fa55e848e725132` |
| wheel SHA256 node0（16 ranks） | `faf145cfb1c974a9bed03aa7ecdbf39a51858ace4ce2949ef3dd42c83bcff92c` |
| wheel SHA256 node1（16 ranks） | `9e7051ae79dd672d37985fad2d2ab76898a2071b5729775a70bd567f871f9781` |
| JIT 头文件 | 9 份，32 rank 完全一致（见 `environment.json` 与 `loaded_rank_*.json`） |
| 导入隔离 | 各 rank 从本轮独立目录 `ep32-r53-tmp/<tag>/nodeN/ep32-dc.*/pkg/deep_ep/...` 导入（见 `loaded_rank_*.json`） |

- 双机 2×16 Ascend 950，EP32；H4096、E640（每卡 20 个专家）、TopK 8、容量 512、normal seed 0；BS 1/32/512。
- CANN `/usr/local/Ascend/cann-9.2.T101`；venv `/data00/zyq/ep32-round5-venv`；torch 2.10.0+cpu / torch_npu 2.10.0.post5。
- 环境变量：`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1 DEEPEP_LL_BACKEND=rdma DEEPEP_LL_REFERENCE_PROFILE=OFF`；`HCCL_SOCKET_IFNAME=eth1`、`GLOO_SOCKET_IFNAME=eth1`、新 `MASTER_PORT=47771`、新 `DEEPEP_SHMEM_ENDPOINT`、本轮独立 TMPDIR/JIT 缓存。
- 构建：`SHMEM_RC=0`、`WHEEL_RC=0`（两机）；`run_ep32_r20.sh --plan 1 32 512` 两机自检通过后才启动。
- 设备锁：宿主机对 `/data01/tiger/ep32.device.lock` 双向排他 `flock`（node0 19:49:19、node1 19:49:30 拿到，两机同秒 19:49:58 启动，20:06:05 释放，inode 未变）。锁文件在测试窗口内未做任何修改。
- 运行窗口：2026-12-30 11:49:58–12:04:49 UTC（19:49:58–20:04:49 CST）。

## 2. 验收结果（clean 全卡均值，µs）

| BS | 项 | 实测 | 目标 | 实测−目标 | 判定 | 最快卡 | 最慢卡 | 卡差 |
|---:|---|---:|---:|---:|---|---:|---:|---:|
| 1 | Dispatch | **39.3197** | <31.462 | +7.8577 | FAIL | 38.2826 | 40.3422 | 2.0596 |
| 1 | Combine | **34.2468** | <30.324 | +3.9228 | FAIL | 32.3252 | 36.2374 | 3.9122 |
| 32 | Dispatch | **44.4266** | <36.417 | +8.0096 | FAIL | 42.9576 | 46.1740 | 3.2164 |
| 32 | Combine | **44.3604** | <39.341 | +5.0194 | FAIL | 43.4572 | 45.4968 | 2.0396 |
| 512 | Dispatch | **171.9859** | <203.713 | −31.7271 | **PASS** | 168.0048 | 176.8192 | 8.8144 |
| 512 | Combine | 未产出 | <200.000 | — | FAIL（combine.check.0 挂起→aivec 超时） | — | — | — |

- D+C（同档两项真实串联且精度均通过）：BS1 = 73.5665 µs，BS32 = 88.7869 µs（BS512 无 Combine）。
- stages 模式（仅供阶段定位，不参与达标判定）：BS1 D 41.5747 / C 42.5964；BS32 D 46.9767 / C 52.3443；BS512 D 182.2697 / C 未产出。

### 与 R52 独立参考版对照（clean 全卡均值，µs）

| BS | Dispatch R52 | Dispatch R53 | Δ | Combine R52 | Combine R53 | Δ |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.8014 | 39.3197 | +6.5183 | 37.7048 | 34.2468 | −3.4580 |
| 32 | 42.9283 | 44.4266 | +1.4983 | 43.8032 | 44.3604 | +0.5572 |
| 512 | 171.9900 | 171.9859 | −0.0041 | 246.4946 | 超时无数据 | — |

## 3. 正确性 / 准入（`admission.csv`）

| BS | operation | status | input_source |
|---:|---|---|---|
| 1 | dispatch | passed | activation |
| 1 | combine | passed | dispatch |
| 32 | dispatch | passed | activation |
| 32 | combine | passed | dispatch |
| 512 | dispatch | passed | activation |
| 512 | combine | failed | dispatch |

BS512 Dispatch 精度在全卡输出验收后通过并落盘 `dispatch_result.json`（clean + stages），Combine 未进入精度结果阶段。

## 4. BS512 Combine 挂起（本轮首个执行错误）

- 阶段：`combine.check.0` 于 **11:59:44 UTC** 开始（rank0 日志），BS512 Dispatch stages 于 11:59:24 完成。
- 失败时间：**12:04:44 UTC**（约 300 s 后），两机几乎同时报错。
- 首个异常（node0 日志 line 139642 起）：
  - `test_ep_low_latency.py:3494 worker → :3175 run_case → :1455 trace_call → torch.npu.synchronize`
  - `RuntimeError: npuSynchronizeDevice:... AclrtSynchronizeDeviceWithTimeout, error code is 507034`
  - `[ERROR] 2026-12-30-12:04:44 (PID:2317739, Device:15, RankID:15) ERR00100 PTA call acl api failed`
  - `[Error]: Vector core execution timed out.`
- node0 报错 rank：15（device 15，首个 traceback）、14、11、9…；node1 首个报错 rank：24（device 8，PID 2340977）。两机所有 rank 在同一秒 `failed`，`R53 runner exit=1`。
- 现象特征：阶段开始后 5 分钟内无任何进展日志，全体 rank 停在 device synchronize，直到 300 s 设备看门狗触发 aivec 超时；无 Python 层报错、无报文/通信错误日志。属于 Combine 内核在该配置下未收敛/死等（具体归因由协议方结合 R53 的 BS512 轮转分摊改动排查）。
- BS512 Combine 无 `combine_result.json`、无 `combine_cores.csv` / `roce_posts.csv` / `roce_supply.csv` 行。

## 5. 逐项检查（`analysis_r53.txt`）

- `explicit_roce_quiets == 0`：`dispatch_tail.csv` 480 行、`combine_tail.csv` 320 行全部为 0。
- **BS32 行覆盖**：160 个 (rank, iteration) 组，每组 `remote_tokens=1` 的核的首行恰好构成 0–31 各一次（160/160 精确覆盖）。核分工与协议一致：24–27 核负责 0/4/8/12、52–55 核负责 16/20/24/28（首行），16–23 核负责 1/5/9/13，0–7 核负责 2/6/10/14，8–15 核负责 3/7/11/15。
- BS1：160 个卡次各 1 个远端 token（`remote_tokens=1`），与协议“仅一个有效远端 token 由原核直接转发”一致。
- Dispatch 传输形态（`dispatch_tail.csv`）：
  - BS1：`active_qps=1, directory_qps=1, paired_wqes=2, remote_lanes=1`（协议表 1/1/2）
  - BS32：`8 / 1 / 9 / 32`（协议表 8/1/9）
  - BS512：`8 / 0 / 48 / 0`（协议表 8/0/48），三段传输保持，`local_route_bytes` 全 0。
- Combine 不变量：`return_wqes == single_posts == owner_rows` 全 320 行无违例；`pair_posts=0`、`solo_rows=0` 全 0。
- `roce_posts.csv`：`rows=1` 全量满足。BS1 160 笔（1 个 QP，每卡次 1 笔）；BS32 5115 笔、32 个 QP，每卡次 32 笔（160 个卡次中 5 个为 31 笔，疑为空桶 owner；未观察到其他异常）。
- 记录数（因 BS512 Combine 中断，为部分全量）：`dispatch_cores` 26880 行（3×32×5×56 完整）、`combine_cores` 17920（2×32×5×56）、`dispatch_tail` 480、`combine_tail` 320、`roce_supply` 320、`iterations` 100；`cache.json` 160、`stages_*.json` 160、`replay_*.json` 320（全量应为 192/192/384）。
- `loaded_rank_*.json` 32 份齐全；9 份 JIT 头文件哈希 32 rank 完全一致；两机 wheel 哈希各自与本机构建产物一致。

### Dispatch 阶段细节

- BS32（`dispatch_tail.csv` 160 卡次均值）：`remote_row_first_seen_us` 23.296（22.056–25.698）、`remote_row_last_seen_us` 31.920（29.118–35.611）、`remote_row_first_issue_us` 24.020（22.827–26.496）、`remote_row_last_issue_us` 32.877（29.895–36.653）、`remote_early_lanes` 29.894（22–31）、`direct_fanout_end_us` 37.129（34.019–41.477）。
- BS32 最慢输出接收核（每卡次取 `rx_last_output_us` 最晚者）：`receive_buffers_ready_us` 34.685、`first_packet_ready_us` 36.106、`rx_last_ready_us` 38.238、轮询与消费累计 6.485 µs（阈值对比 R52 七项版最晚输出 41.20 µs、轮询 6.95 µs）；160 卡次中 52–55 核成为最晚核 15 次，其余集中在 28–31 核（28:38、31:28、29:26、30:20）。
- BS512：`fold_issue_max_us` 1.126（0.827–1.739），BS1 1.101、BS512 `paired_wqes=48` 稳定，未见新增目录读取造成额外 QP 变化。

### Combine 阶段细节

- BS1：`remote_last_submit_us` 6.387、`local_first_submit_us` 6.231、`first_return_us` 20.857、`last_return_us` 20.866（R52 首笔 21.988 µs；本轮未单独统计“160 卡次是否全部由核 0 收尾”）。
- BS32：`remote_last_submit_us` 11.829（10.577–14.364）、`local_first_submit_us` 9.455（8.192–10.702）、`first_return_us` 20.924、`last_return_us` 25.873（R52 首末提交 18.858 / 24.435 µs）。

## 6. grid-lock 参考文件

测试机保留官方参考包（`ep32-grid-ref-20261230T1525`，runner commit `21b355e3d6b4aeecf83d6e5d903589c70b6cfd02`），内容为 reference 算子源码快照与 profiling，配置 `TopK=8、dispatch=direct(BS1–128)/stream_directory(BS256/512)、combine=pair、tag=0x50413810、checks=true`、workload balanced/trace。
**各 BS 的 Combine 静态对象 SHA、对应选择的 tiling key 与实际通信模式文件在测试机上不存在（缺失）**，本归档未包含。

## 7. 归档与复核

- 归档目录：`tests/ubx/results/ep32-dispatch-stream-r53/a2223f14becf83d5bb8a559bad194003bb74420b/udma/ep32-dispatch-stream-r53-20261230T1150Z/`
- 包含（163 个文件，`SHA256SUMS` 逐文件校验）：`cases.json`、`summary.json`、`r53_summary.csv`、`admission.csv`、`iterations.csv`、`dc_total.csv`、`dispatch_tail.csv`、`combine_tail.csv`、`dispatch_cores.csv.gz`、`combine_cores.csv.gz`、`roce_posts.csv.gz`、`roce_supply.csv.gz`、`analysis_r53.txt`、`environment.json`、`loaded_rank_000..031.json`、`case_0000{0,1,2}/normal/{dispatch_result.json,combine_result.json(仅 0/1),result.json,progress_rank_*.jsonl}`、`evidence_ranks.tar.gz`（clock_graph JSON 证据）、`logs/`（两端 build/shmem/wheel/run 日志 .log.gz、脚本、退出码、锁状态）。
- `summary.json` 说明：harness 在 BS512 Combine 超时后中止，未写出 run 级 `summary.json`；归档中的 `summary.json` 由逐 case 的 `combine_result.json` / `dispatch_result.json` 合成（`status=partial`，BS512 combine 标记 failed 并保留失败原因），文件内已注明。`r53_summary.csv` / `combine_tail.csv` / `combine_cores.csv.gz` 由 `report_ep32_r20.py` 基于该 summary 生成，仅含通过项。
- 原始 profiler `replay_00` 大文件仅保留在测试机 `/data00/zyq/ep32-r53-src/benchmark-runs/12301150_8ahthjt3/`（及其合并副本 `/data00/zyq/r53-merged-12301150_8ahthjt3/`）。

### 复现命令（两机）

```bash
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1 DEEPEP_LL_BACKEND=rdma
export SHMEM_ROOT="$PWD/third-party/shmem/install/shmem"
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export EP32_WHEEL=/data00/zyq/r53-wheels-nodeN/*.whl
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512
bash tests/ubx/run_ep32_r20.sh 1 32 512
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r53_summary.csv
```

## 8. 局限

- BS512 Combine 无任何精度/性能数据；6 项验收仅 1 项达标，整体不达标。
- BS512 Combine 失败原因未在本轮动机器代码，仅固定现场与首个报错，归因需协议方排查 R53 BS512 Combine 轮转分摊改动。
- BS32 有 5/160 个卡次 `roce_posts` 为 31 笔（其余 32 笔），未判定是否为设计内空桶。
- `evidence_ranks.tar.gz` 仅含 `clock_graph` JSON；`replay_00` 原始 profiler 导出未打包。
- 未统计 BS1 Combine 160 卡次是否仍全部由核 0 收尾（协议未要求强制项，但为 R52 对照点，缺失注明）。
