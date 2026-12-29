# agent1: R23 EP32 reference-header baseline — ATTEMPT 1 FAILED before BS1 initialization (topology XML missing on node1)

- **增量/性质**: 首个初始化失败报告；尚无任何算子时延或精度结果（0 档通过），不是最终结果。修复环境后会保留本错误证据并补跑完整 BS1–512。
- **协议**: `tests/ubx/PROTOCOL_EP32_REF_HEADER_BASELINE.md`
- **源码分支/commit**: `agent1/ep32-ref-header-baseline` @ `ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479`
- **参考头文件**: public DeepEP `ref/zq8-pair8-a5-roce` @ `f9d61e0`（`moe_distribute_dispatch_v2_a5_roce.h`、`moe_distribute_combine_v2_a5_roce.h`）；适配方式为在 DeepEP-Ascend 分支实现对应路径并用 R20 harness `tests/ubx/run_ep32_r20.sh`、`DEEPEP_EP32_UDMA=0` 运行。
- **结果分支/commit**: `agent1/ep32-ref-header-baseline-results` @ `78949a875bace99a441b0eed990c46697e3c33d4`（证据目录 `tests/ubx/results/ep32-ref-header-baseline/ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479/mte/12290634_ki9fq2tf/`；临时报告 `tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md` 已标 ATTEMPT 1 FAILED）
- **运行**: run_id `12290634_ki9fq2tf`；node0 start `2026-12-29T06:33:53Z`，node1 start `06:33:54Z`；node1 `[R23_END] 06:34:27Z rc=1`、`WRAP_RC=1`；node0 因 node1 退出后仍挂起，由操作者仅终止本次自己的挂起进程释放 NPU（未干扰他人任务），当前两节点 16/16 空闲。

## 首个失败阶段 / 第一条异常

- **阶段**: 初始化 `create_buffer()` → `deep_ep` Runtime → `aclshmemx_init_attr`，在 BS1 kernel 编译、精度与回放之前失败。
- **node1 应用异常**:
  `tests/elastic/test_ep_low_latency.py:3078 worker -> create_buffer -> deep_ep/_runtime.py:332 -> RuntimeError: aclshmemx_init_attr failed (status=-3)`（node1 全部 rank）。
- **node1 SHMEM 日志首个异常**:
  `Parse virtual topology XML failed: cannot open XML file: /var/run/ascend-topologyd/virtualTopology.xml`
  `Generate virtual-topology rootinfo failed: virtual topology has no usable IP for phy_id=1`
  `rank[17] ParseRdmaNetAddr failed for phyId 1`
  `create entity failed, result: -3, mem_type: 1.` / `return shmem error: -3 - reserve_status failed.`
- **根因（已定位）**: node1 容器内缺少 `/var/run/ascend-topologyd/virtualTopology.xml`（host 上存在 6473 bytes 文件；node0 容器内也有同文件 6473 bytes）；导致 node1 所有 phy id rootinfo 生成失败。修复待执行：把 host 文件复制到 node1 容器 `/var/run/ascend-topologyd/` 并核对 `/etc/hccl_rootinfo.json`，随后用新端口/JIT 目录重试。

## 真实命令 / 编译参数 / 环境

- **命令**: 容器内 `bash /data00/zyq/run_r23_node.sh <0|1>` → `cd /data00/zyq/ep32-r23-src && bash tests/ubx/run_ep32_r20.sh`（无外层 torchrun）；内部 `tests/elastic/test_ep_low_latency.py --backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --node-rank <0|1> --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 --num-bytes 8589934592 --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16 --smooth shared --route normal --seed 0 --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10 --perf-tail 5 --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000 --clock-align-replays 1 --ep32-cache-lib <cache_lib> --ep32-stages`。
- **Plan**: `bash tests/ubx/run_ep32_r20.sh --plan` 两节点 rc=0，`world_size=32`, `case_count=6`。
- **构建**: shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`（fresh `python scripts/build_shmem.py` rc=0, CANN 9.2.0, Ascend950, HNS_1825, PI-on-chip=1, libshmem sha `2d3f259c...`）；deep_jit `65f51395...`；fmt `40626af8...`；两节点 clean `pip wheel . --no-build-isolation --no-deps` + `pip install --force-reinstall --no-deps` rc=0。wheel `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` size 4807177，node0 sha256 `e6e47b0b...`，node1 sha256 `f76d2976...`（独立构建 zip 时间戳差异，SHMEM 动态库哈希两机一致）。
- **环境**: 2×16 Ascend 950，H4096/E640/K8/M512 normal seed0，BF16 dispatch + shared Smooth INT8，BF16 combine + FP32 weights；CANN 9.2.T101，Python 3.11；`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=0 DEEPEP_LL_REFERENCE_PROFILE=OFF HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1`；`MASTER_PORT=33182`，SHMEM endpoint `tcp://<IP>:33183`。

## 诊断证据

结果分支证据目录 `tests/ubx/results/ep32-ref-header-baseline/ad63ddd5bdf4eb5e7c8d9e613d5bf7d01c5d1479/mte/12290634_ki9fq2tf/` 含 `run_node0.log`, `run_node1.log`, `build_node0.log`, `build_node1.log`, `plan_node0.log`, `plan_node1.log`, `extra_node0.log`（node0 kill 前进程快照与时间线）, `extra_node1.log`（node1 SHMEM 错误日志）, `r23_error_metadata.json`；临时报告在 `tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md`。已通过档位：无。下一步：修复 node1 topology 文件后重跑。
