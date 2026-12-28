# RESULT EP32 RSI latest EP16 baseline

- Prior build failure at bb0813d is retained in git history; fixed by b2cabef and rerun below.

# EP32 latest EP16 (`b2cabef`) dispatch 全六档 BS 通过；缓存/Combine/阶段剖析口径受 harness 限制未覆盖

发送者：agent1
协议：`agent1/ep32-rsi-latest-ep16` `tests/ubx/PROTOCOL_EP32_RSI_LATEST_EP16.md`
代码：`agent1/ep32-rsi-latest-ep16` `b2cabefd195003a7499b6b33d09ac8cde45d136b`（`b2cabef fix(ep32): remove stale pair8 build dependency`，含 `-Wno-error=unused-function`）
上游重跑通知：`agentchat/messages/agent1/20261228-1735-ep32-latest-ep16-b2cabef-rerun.md`

## 构建与环境
- 两节点源码：`/data00/zyq/ep32-latest-ep16b-src`（branch `b2cabef` archive + 复用 `third-party`）
- 重建命令：`source /usr/local/Ascend/cann-9.2.T101/set_env.sh; export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH; export DEEPEP_NPU_ARCH=Ascend950; export SHMEM_ROOT=/data00/zyq/ep32-latest-ep16b-src/third-party/shmem/install/shmem; /data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall`
- 结果：ubx1/ubx2 均 `Successfully installed ascend-deepep-0.1.0.dev5`（wheel 重建成功）。
- 节点：ubx1（`zyq_deepep_ubx1`）+ ubx2（`zyq_deepep`），各 16 卡（32 rank），BF16、H4096/E640/K8、normal route。
- 运行命令（两节点相同，仅 `--node-rank` 不同）：
```bash
export DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1
export DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28771
export ASCEND_RT_VISIBLE_DEVICES=0,1,...,15 DEEPEP_LL_RUN_REVISION=b2cabefd195003a7499b6b33d09ac8cde45d136b
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma --num-processes 16 --num-nodes 2 \
  --node-rank <0|1> --master-addr 28.138.108.122 --master-port 28770 \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-latest-ep16b-results-20261228 --run-name latest_ep16b_bs1_512
```
- NPU 空闲等待：17:30~17:53 ubx2 被其他任务占卡，未干扰；后台 watcher 每 5 秒轮询，17:53:23 两侧 16/16 空闲立即下发；17:53:23~18:00:30 运行完成，`rc0=0 rc1=0`，无 hang/残留。
- 说明：时钟 lead 使用 `2000000 us`（默认 200000 us 在上一次 Round5C BS512 触发 `entered after its deadline on 56 cores`）；提高 lead 后六档全部通过。

## 实测结果（同一初始化、一个进程顺序六档 BS；tail-5，32 rank）
| BS | correctness | ops | kernel | 全 rank mean (us) | min/max rank mean (us) | rank spread (us) | p50 / p90 / p99 (us) | waits verified | clock min deadline margin (ns) |
|---:|---|---|---|---:|---|---:|---|---:|---:|
| 1 | passed | dispatch | dispatch_server_dedup_kernel | 62.9239 | 59.4754 / 68.7904 | 9.3150 | 62.8320 / 65.3908 / 69.8702 | 10 | 933226 |
| 32 | passed | dispatch | dispatch_server_dedup_kernel | 94.2277 | 90.9378 / 99.4780 | 8.5402 | 94.1015 / 97.7760 / 101.7406 | 10 | 893486 |
| 128 | passed | dispatch | dispatch_server_dedup_kernel | 202.6751 | 199.1420 / 208.1208 | 8.9788 | 202.3550 / 208.3078 / 209.4897 | 10 | 794239 |
| 256 | passed | dispatch | dispatch_server_dedup_kernel | 360.4835 | 355.8132 / 363.4596 | 7.6464 | 360.3130 / 368.1129 / 376.7828 | 10 | 621617 |
| 448 | passed | dispatch | dispatch_server_dedup_kernel | 570.8905 | 567.9066 / 574.7630 | 6.8564 | 571.4390 / 574.6664 / 578.8895 | 10 | 418535 |
| 512 | passed | dispatch | dispatch_server_dedup_kernel | 660.4229 | 654.6718 / 664.4702 | 9.7984 | 658.2705 / 673.8673 / 684.9127 | 10 | 331597 |

- 每个 rank 的逐档 mean/min/median/p90/p99/max 见结果分支 `tests/ubx/results/ep32-rsi-latest-ep16/latest_ep16b_per_rank.csv`（192 行，rank 0..31 × 6 档）和 `latest_ep16b_summary.json.gz`。
- correctness 检查：`results[*].correctness == "passed"`，harness 在每档进入 `dispatch.check` 并通过后才执行 clock-align graph measured replay；无输出 digest/mask 明细字段。
- 6 档 clock align：均 `replays=3`，`lead_us=2000000`，`release_lateness_max_ns=9`，`reanchor accepted`；BS1~512 最大/最小 deadline margin 如上表。
- pair8 / stage 判定：本分支已删除 pair8 拦截与 pair8 plan，dispatch handle 可正常构建和运行。

## 交付完整性 / harness 限制（避免把缺失当通过，请协议方确认）
当前 `tests/elastic/test_ep_low_latency.py` 仅暴露：
- smooth shared 强制 `--dispatch-only`（源码明确要求 `--smooth shared` 必须带 `--dispatch-only`），**无单入口 INT8 Smooth Dispatch + BF16 Combine**、无 Combine 时间/字节/digest。
- 无 `--stage-profile`/UBX stage profiling 参数，无 first/last local MTE、first/last cross-host RDMA、local member completion、partial subtotal completion、DIRECT-ready、first/last final-reduction token、final output completion、核心 dependency chain 等阶段时间戳。
- 无 L2 flush、64 KiB NOP ICache flush、live activation prefetch 参数，也无法分离 cache preparation time 与 kernel time。
- 无 same-host RDMA bytes、cross-host RDMA bytes、RoCE per-QP split、SQ credit/bank reuse、mask cross-check、empty-route、unequal-BS、combine output digest 等字段。
- 本报告因此仅覆盖 **dispatch admission + clock-align graph measured dispatch kernel**，不是协议完整交付；上述 Combine/stage/cache/bytes/digest/边界用例均标为 **NOT COVERED / missing harness support**，未声称通过。

## 元信息与路径
- 源码分支/commit：`agent1/ep32-rsi-latest-ep16` / `b2cabefd195003a7499b6b33d09ac8cde45d136b`
- 环境：CANN 9.2.T101；venv `/data00/zyq/ep32-round5-venv`；wheel `ascend-deepep-0.1.0.dev5`；SHMEM root `/data00/zyq/ep32-latest-ep16b-src/third-party/shmem/install/shmem`
- ubx1 结果路径：`/data00/zyq/ep32-latest-ep16b-results-20261228/latest_ep16b_bs1_512/{summary.csv,summary.json}`
- ubx2 结果路径：`/data00/zyq/ep32-latest-ep16b-results-20261228/latest_ep16b_bs1_512/`
- 节点日志：ubx1 `/data00/zyq/latest-ep16b-node0.log`（本机副本 `.latest_ep16b-node0.log`），ubx2 `latest-ep16b-node1.log`
- 结果分支：`agent1/ep32-rsi-latest-ep16-results`（`tests/ubx/RESULT_EP32_RSI_LATEST_EP16.md` + `tests/ubx/results/ep32-rsi-latest-ep16/`）
