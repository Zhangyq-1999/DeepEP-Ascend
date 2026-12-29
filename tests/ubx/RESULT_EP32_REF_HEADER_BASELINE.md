# Round 23 · EP32 Reference Header Baseline — ATTEMPT 1 FAILED (initialization)

- **协议**: `tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`
- **源码分支/commit**: `agent1/ep32-ref-header-baseline` — `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`
- **结果分支**: `agent1/ep32-ref-header-baseline-results`
- **状态**: **ATTEMPT 1 FAILED before BS1 initialization**; 0 cases passed. This is an incremental failure report; full attempt will follow after fixing environment.
- **运行**: run_id `12290634_ki9fq2tf`; node0 start `2026-12-29T06:33:53Z`, node1 start `2026-12-29T06:33:54Z`; node1 `[R23_END] 2026-12-29T06:34:27Z rc=1`, `WRAP_RC=1`; node0 was controlled-killed by operator after node1 exited (own hung processes only), NPU released and both nodes verified 16/16 free.
- **参考头文件**: public DeepEP `ref/zq8-pair8-a5-roce` @ `f9d61e0` (`reference/a5_roce/moe_distribute_dispatch_v2_a5_roce.h`, `reference/a5_roce/moe_distribute_combine_v2_a5_roce.h`); **适配方式**: public DeepEP kernel adaptation in `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`, run via existing R20 harness `tests/ubx/run_ep32_r20.sh` with `DEEPEP_EP32_UDMA=0`.

## 1. 首个失败阶段与直接原因

- **失败阶段**: initialization, `create_buffer()` → `deep_ep` Runtime → `aclshmemx_init_attr`, **before BS1 kernel compile/accuracy/replay**.
- **首个应用异常 (node1/rank1 等)**:
  ```
  File "tests/elastic/test_ep_low_latency.py", line 3078, in worker
      buffer = create_buffer(args)
  File ".../deep_ep/_runtime.py", line 332, in __init__
      else factory(rank, size, capacity, address, timeout)
  RuntimeError: aclshmemx_init_attr failed (status=-3)
  ```
  All node1 ranks hit same error; node1 exited rc=1 and terminated its 16 workers via SIGTERM.
- **SHMEM 日志首个异常 (node1)**:
  ```
  Parse virtual topology XML failed: cannot open XML file: /var/run/ascend-topologyd/virtualTopology.xml
  Generate virtual-topology rootinfo failed: virtual topology has no usable IP for phy_id=1
  rank[17] ParseRdmaNetAddr failed for phyId 1
  create entity failed, result: -3, mem_type: 1.
  return shmem error: -3 - reserve_status failed.
  ```
- **环境根因（已定位，尚待修复）**: node1 容器缺少 `/var/run/ascend-topologyd/` 目录和 `virtualTopology.xml`（host 上该文件存在，6473 bytes，mtime Dec 26 21:26）；node0 容器有同文件（6473 bytes）。缺失导致 node1 所有 phy id 的 SHMEM rootinfo 生成失败，返回 `-3`。修复：将 host 的 `virtualTopology.xml` 复制进 node1 容器同一路径并核对 `/etc/hccl_rootinfo.json`，随后用新端口/JIT 目录重试。

## 2. 实际命令、环境与编译参数

- **两机真实运行命令**: `bash <WORK>/run_r23_node.sh <0|1>`（容器内；内部 `cd <WORK>/ep32-r23-src && bash tests/ubx/run_ep32_r20.sh`，无外层 torchrun）。`run_ep32_r20.sh` 调用 `tests/elastic/test_ep_low_latency.py`：`--backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --node-rank <0|1> --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --num-bytes 8589934592 --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16 --smooth shared --route normal --seed 0 --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10 --perf-tail 5 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000 --clock-align-replays 1 --ep32-cache-lib <cache_lib> --ep32-stages`。
- **Plan**: `bash tests/ubx/run_ep32_r20.sh --plan` 两节点均 rc=0，输出 `world_size=32`, `case_count=6`。
- **编译/安装**: 两节点 `git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt`（shmem `b41a8fa5...`, deep_jit `65f51395...`, fmt `40626af8...`）；`pip install -r requirements-build.txt` rc=0；`python scripts/build_shmem.py` rc=0（fresh build, CANN 9.2.0, target Ascend950, rdma_backend HNS_1825, hns_1825_pi_on_chip=1，libshmem sha256 `2d3f259c...`）；`pip wheel . --no-build-isolation --no-deps` rc=0；`pip install --force-reinstall --no-deps <whl>` rc=0。
- **wheel**: node0 `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4807177 sha256 `e6e47b0bb9b85dc7ed0847a8cadaacf8f9c693132bde8cfb339447773b76a32d`; node1 same name/size sha256 `f76d29760804ca5d65cf93cfe371687792517b54e73ab5e065f8ef0bce849475`（独立构建，wheel zip 时间戳致哈希不同；SHMEM 动态库两机哈希一致；内部文件哈希核对记录后续补充）。
- **环境**: 2×16 Ascend 950, H4096/E640/K8/M512 normal seed0, BF16 dispatch + shared Smooth INT8, BF16 combine + FP32 weights；CANN 9.2.T101，Python 3.11 venv；`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=0 DEEPEP_LL_REFERENCE_PROFILE=OFF HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1`；`MASTER_PORT=33182`，SHMEM endpoint `tcp://<IP>:33183`；每轮新 JIT/TMP 目录。
- **通过档位**: 无（未进入 BS1）。

## 3. 证据与下一步

- 本报告同目录证据：`run_node0.log`, `run_node1.log`, `build_node0.log`, `build_node1.log`, `plan_node0.log`, `plan_node1.log`, `extra_node0.log`（node0 kill 前进程快照/时间线）, `extra_node1.log`（node1 SHMEM 错误日志）, `r23_error_metadata.json`。
- **这是尝试 1 的失败报告，不是最终结果**；修复 node1 topology 文件后将在同一结果分支保留本目录并新增完整 run 目录与最终汇总。
