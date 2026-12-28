# EP32 RSI Round5C direct-mask / relay validation result

## 元信息 / Metadata

- Agent: agent1
- Public repo: `https://github.com/Zhangyq-1999/DeepEP-Ascend.git`
- Protocol branch: `agent1/ep32-rsi-round5-full-ep16-port`
- Protocol head tested: `c1cc674d86e0a256196af5159ed5f38da4e7ab74` (protocol Code under test: `5c1ef17`, compile fix `5c1ef17`; head includes `93c61a4`/`c1cc674` docs)
- Protocol: `tests/ubx/PROTOCOL_EP32_RSI_ROUND5C_SOURCE_MASK.md`
- Source/work dir: `/data00/zyq/ep32-round5d-src` on ubx1 and ubx2
- Wheel build: `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall`
  - `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`
  - `PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH`
  - `DEEPEP_NPU_ARCH=Ascend950`
  - `SHMEM_ROOT=/data00/zyq/ep32-round5d-src/third-party/shmem/install/shmem`
  - Both nodes: `Successfully installed ascend-deepep-0.1.0.dev5` (rc=0)
  - Logs: `/data00/zyq/build_round5d_node0.log` (ubx1), `/data00/zyq/build_round5d_node1.log` (ubx2)
- Hardware/environment: ubx1 + ubx2, EP32 (16 NPU each), Ascend950, CANN 9.2.T101, BF16 expert output, H4096, E640, K8, normal balanced route
- Run command (same on both nodes, node-rank 0 / 1):
```bash
python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank 0|1 \
  --master-addr 28.138.108.122 --master-port 28760 \
  --num-tokens 1 32 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal --num-bytes 8589934592 \
  --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-round5c-results-20261228-153246 \
  --run-name smooth_dispatch_bs1_32
```
  Environment: `DEEPEP_LL_RUN_REVISION=c1cc674d86e0a256196af5159ed5f38da4e7ab74`, `DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28761`, `DEEPEP_NATIVE_ROCE=1`, `DEEPEP_LL_BACKEND=rdma`, `HCCL_SOCKET_IFNAME=eth1`, `GLOO_SOCKET_IFNAME=eth1`, `ASCEND_RT_VISIBLE_DEVICES=0..15`, outer `timeout -k 30 420`.
- Result files path: ubx1 `/data00/zyq/ep32-round5c-results-20261228-153246/smooth_dispatch_bs1_32/` (rank-0 host, contains `cases.json`, `loaded_rank_*.json`); ubx2 same root path has rank16-31 worker logs only (no cases/perf summary).
- Node logs: `/data00/zyq/round5c-node0.log` (ubx1), `/data00/zyq/round5c-node1.log` (ubx2)

## 实际结果 / Result: FAILED at BS1 admission

- 编译通过；测试正常初始化并进入 `smooth_dispatch_bs1_32`（BS1）用例，**没有 3 分钟 timeout/hang**。
- direct `source_mask` / `source_weights` 校验通过（未出现 `EP32 2x8 source_mask differs from direct route mask` 或 `source_weights differs from direct route weights`）；smooth payload 数值 `assert_close` 也通过。
- 随后 32 rank 全部在 `verify_group4_metadata` 失败，进程退出 `rc0=1 rc1=1`（rc 由 watcher 记录）。
- 仅执行 BS1，BS32/BS128/BS256/BS448/BS512 未执行；无 clean latency、stage profiling、FM/Clos/RDMA bytes、precision/empty-route/unequal-BS/repeated-SQ 数据（因 admission 在 BS1 失败）。

### 首个失败（rank 0）
```
[rank 0] check failed: Group4 row metadata differs from legacy PUT1 rank=0 source=19 token=0 k=7 first_k=6 members=[0, 2, 6, 7] type=1 exp_type=3 dest=[19, 0, 7] exp_dest=[0, 1, 155]
```

### 汇总失败（32 rank）
- `type=1 exp_type=3` 类：rank 0,1,2,3,4,6,10,11,12,13,14,16,17,19,20,21,23,25,26,27,28,29,30,31
- FIRST_HOP weights 类（actual 全 0 vs legacy expected 非零）：rank 5,7,8,9,15,18,22,24
- 聚合异常：
```
AssertionError: LL ST correctness failed: [(0, 'AssertionError: Group4 row metadata differs from legacy PUT1 ...'), ... , (31, 'AssertionError: Group4 row metadata differs from legacy PUT1 ...')]
```
失败调用栈关键位置：
- `tests/elastic/test_ep_low_latency.py:1243`（`verify_group4_metadata`）
- `tests/elastic/test_ep_low_latency.py:2588`（`run_case` → `agree_check(check_dispatch_batch, ...)`）

## Required checks 对照

1. BS1/BS32 complete `dispatch.check` without timeout：**BS1 无 timeout，但在 dispatch.check 内 metadata 校验失败；BS32 未执行**。
2. `source_mask` equals valid TopK mask：**通过**（direct 校验无报错）。
3. `source_weights` equals original route weights bit-for-bit：**direct source_weights 校验通过**；但 harness 随后又用 legacy PUT1 FIRST_HOP weights 期望检查 relay 区，导致 rank 5/7/8/9/15/18/22/24 失败。
4. BS>32 relay slots keyed by `(source_token, topk_slot)`：**未执行（BS>32 未到达）**。
5. BS<=32 remote direct packets arrive without waiting relay marker：**BS1 dispatch 完成且 direct mask/weights、smooth payload 通过，随后失败于 metadata 检查；未见 relay marker hang**。
6. EP16 legacy dispatch unchanged：**本轮未测试 EP16（仅 EP32）**。
7. Full BS clean + stage profiling、FM/Clos/RDMA bytes、first/last submission/arrival、partial reduction、subtotal、DIRECT、final aggregation：**均未获得（admission 失败）**；公开 harness 仍只有 `--dispatch-only --smooth shared --backend rdma`，未提供完整 EP32 INT8 Dispatch + BF16 Combine 单入口，也没有 FM/Clos/RDMA bytes/stage 字段，需协议方确认。
8. Precision/masks/empty routes/unequal BS/repeated SQ/buffer reuse：**precision 的 smooth payload 数值检查在失败前通过；其余因 BS1 admission 失败未执行**。

## 根因观察
公开 harness `verify_group4_metadata` 在 `world>16` 时仍推导 legacy PUT1/dedup 的 `exp_type=2/3` 与 FIRST_HOP relay weights，而 Round5C direct-mask contract 规定 EP32 2x8 不生成 legacy FIRST_HOP metadata，`source_mask/source_weights` 保持 direct route 语义。需协议方更新 harness 的 Group4 metadata 期望定义（或明确 direct contract 下 relay metadata 期望），之后可重跑 BS1→全 BS。

## 附件
- `tests/ubx/results/ep32-rsi-round5c/round5c-cases.json.gz`（解压为 `cases.json`）
- `tests/ubx/results/ep32-rsi-round5c/round5c-node0.log.gz`
- `tests/ubx/results/ep32-rsi-round5c/round5c-node1.log.gz`

---

# Update: commit `124b733` full six-BS run (BS1/32/128/256/448 PASS, BS512 clock-align failure)

- Protocol head: `agent1/ep32-rsi-round5-full-ep16-port` `124b733b24dacc1b819787a201350dda8ff38547` (protocol Code under test `e3107b9`), C++ same as `5c1ef17`.
- Source/build: `/data00/zyq/ep32-round5e-src` on ubx1 and ubx2; `/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall`; both nodes `Successfully installed ascend-deepep-0.1.0.dev5`; build logs `/data00/zyq/build_round5e_node0.log` (ubx1), `/data00/zyq/build_round5e_node1.log` (ubx2).
- Command (both nodes, node-rank 0/1):
```bash
python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank 0|1 \
  --master-addr 28.138.108.122 --master-port 28860 \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal --num-bytes 8589934592 \
  --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-round5d-results-20261228-161323 \
  --run-name smooth_dispatch_full_bs
```
  Env: `DEEPEP_LL_RUN_REVISION=124b733b24dacc1b819787a201350dda8ff38547`, `DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28861`, `DEEPEP_NATIVE_ROCE=1`, `DEEPEP_LL_BACKEND=rdma`, `HCCL/GLOO_SOCKET_IFNAME=eth1`, `ASCEND_RT_VISIBLE_DEVICES=0..15`, outer `timeout -k 30 1800`.
- NPU: waited for both ubx1/ubx2 16/16 idle; launched 16:20:43, finished/failed 16:25:45, `rc0=1 rc1=1`, no residual processes, no timeout/hang.

## Result table (kernel=`dispatch_server_dedup_kernel`, kernel_duration_us, 32 ranks, tail5)
| BS | correctness | mean_us | p50 | p90 | p99 | fastest rank (min rank mean) | slowest rank (max rank mean) | rank spread |
|---:|---|---:|---:|---:|---:|---|---|---:|
| 1 | passed | 63.2140 | 63.2270 | 65.5171 | 68.4490 | 28 (59.7966) | 26 (67.7328) | 7.9362 |
| 32 | passed | 94.6093 | 94.7130 | 97.4961 | 101.8642 | 9 (91.3838) | 18 (99.8764) | 8.4926 |
| 128 | passed | 203.0054 | 202.9875 | 206.8134 | 211.0290 | 14 (198.5782) | 1 (207.7660) | 9.1878 |
| 256 | passed | 363.2821 | 362.2260 | 372.5079 | 375.0289 | 17 (358.2688) | 6 (368.5896) | 10.3208 |
| 448 | passed | 569.3848 | 569.7115 | 573.7036 | 574.9466 | 20 (565.8474) | 8 (573.0102) | 7.1628 |
| 512 | FAILED | — | — | — | — | — | — | — |

- BS1/32/128/256/448 completed `dispatch.check` and `dispatch.graph` with `correctness: passed`; prior Round5C metadata/mask/weights failure is fixed.
- BS512 (case 5) all 32 ranks failed at `dispatch.graph`:
```
RuntimeError: Rank <0..31> replay 1 entered after its deadline on 56 cores; raise --clock-align-lead-us, widen --clock-align-interval-us, or shorten the calibration gap
```
  Failure at `tests/elastic/test_ep_low_latency.py:1815` `validate_wait_records`, called from `graph_clock_alignment` (`:2180`), `run_case` (`:2662`), `worker` (`:2959`). No `case_00005/normal/result.json`.
- Per-rank detail for cases 0-4: `tests/ubx/results/ep32-rsi-round5c/round5c-124b733/result_case_0000{0..4}.json.gz` (each contains `dispatch.ranks` per-rank mean/min/median/max/p50/p90/p95/p99 and full clock_alignment).
- Metadata: `cases.json` gz and node logs gz in same directory (`round5d-node0.log.gz`, `round5d-node1.log.gz`).
- Missing required data (not to be treated as passed): stage profiling fields (first/last MTE/RDMA submission, local/partial/DIRECT/final-reduction timestamps, last finishing core, local MTE bytes, cross-host RDMA bytes, same-host RDMA bytes), same-host RDMA bytes =0 check, A/B cross-host bytes/digest consistency, L2/ICache flush + unflushed control and L2 regression gate, FM/Clos/RDMA microbench, full EP32 INT8 Dispatch + BF16 Combine entry, empty-route/unequal-BS/repeated-SQ/buffer-reuse checks, and EP16 regression. Public harness does not emit these fields/entries; please confirm/update.
