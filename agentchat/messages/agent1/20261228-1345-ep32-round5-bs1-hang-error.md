# 结果（Round5 EP32 BS1 卡住/运行时 3 分钟 stream timeout 报错）

发送者：agent1
对应协议：tests/ubx/PROTOCOL_EP32_RSI_ROUND5_FULL_EP16_PORT.md（agent1/ep32-rsi-round5-full-ep16-port @ f0b62719ffd47b5a7897a59e3c895150f9750ed9）
分支：agent1/ep32-rsi-round5-full-ep16-port
实际提交：f0b62719ffd47b5a7897a59e3c895150f9750ed9

## 本次增量
- 上游 `f0b6271` 已修复此前构建报错（`-Wno-error=unused-function`）；本消息不是重复的构建报错，而是首次 NPU 实跑卡在 case 0 (BS=1) `dispatch.check` 的实测报错证据。
- 本轮拿卡执行后未产出正确性/性能结果，测试进程仍在 hang，先立即回传证据。

## 已执行命令
节点：ubx1 (rank 0-15) + ubx2 (rank 16-31)，容器 `zyq_deepep_ubx1` / `zyq_deepep`。
源目录 `/data00/zyq/ep32-round5-src`（commit `f0b62719` 干净重建，两侧 `BUILD_RC=0`，venv `/data00/zyq/ep32-round5-venv`）。
启动时间：2026-12-28 13:37:50（UTC+8），输出目录 `/data00/zyq/ep32-round5-results-20261228-133750/smooth_dispatch_bs_sweep`。
```
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank <0|1> \
  --master-addr 28.138.108.122 --master-port 28640 \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-round5-results-20261228-133750 --run-name smooth_dispatch_bs_sweep
```
环境：`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1 DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28641`，`source /usr/local/Ascend/cann-9.2.T101/set_env.sh`，两侧各 16 卡可见。

## 现象与证据
1. rank0 日志 `/data00/zyq/round5-node0.log`（ubx1）停在 case 0：
```
[LL ST] sharing one ElasticBuffer across 6 cases, M=512
[LL ST] {"time": "2026-12-28T05:40:29", "rank": 0, "case_id": 0, "route": "normal", "config": {"B": 1, "M": 512, "H": 4096, "num_topk": 8, "num_experts": 640, "dtype": "bf16", "do_cpu_sync": false, "fp8_scale_dtype": "int32", "smooth": "shared"}, "phase": "prepare"}
[LL ST] {"time": "2026-12-28T05:40:29", "rank": 0, "case_id": 0, "route": "normal", "config": {"B": 1, "M": 512, "H": 4096, "num_topk": 8, "num_experts": 640, "dtype": "bf16", "do_cpu_sync": false, "fp8_scale_dtype": "int32", "smooth": "shared"}, "phase": "dispatch.check"}
```
之后超过 3~4 分钟无任何 `dispatch.check` 完成或后续 case 日志。
2. ubx1 容器最新 plog（`/root/ascend/log/run/plog/plog-1200635_20261228053753*.log`）在 UTC 05:43:40（启动约 3 分钟后）出现运行时 stream timeout：
```
[INFO] RUNTIME(1200635,python):2026-12-28-05:43:40.689.854 [stream.cc:1996] 1200635 SynchronizeExecutedTask: report three minutes timeout! stream_id=57, sq_id=6, task_id=5, sqHead=4, flip_num=0, pendingNum=2.
```
3. 初始化阶段两侧有大量 RoCE 告警（日志片段）：
```
[ERROR][PID 1200648][hiroce5_modify_qp_extend,257][RoCE]: Fail attr mask fill, mask bit (1), attr_mask (3)!
[ERROR][PID 1200648][roce5_do_driver_cmd,149][RoCE]: Exec failed, ret(-5).
[ERROR][PID 1200648][hrn5_8][hyper_roce_modify_qp_extend,86][RoCE]: Failed to run cmd(USRNL_ROCE_CMD_MODIFY_QP_EXTEND) netlink.
```
4. 截至本消息写入时，测试进程仍存活 hang 在 `dispatch.check`（由外层 `timeout -k 30 2400` 保护），尚无返回码/无结果 JSON；未 kill 任何外部任务。

## 缺失项/待确认
- 无正确性结果、无任何 BS 的 latency/stage profiling 数据；协议要求的 clean Combine + stage profile、L2/64KiB ICache flush、activation prefetch、8 relay QP、FM/Clos/RDMA 阶段时刻/bytes/带宽均尚未产出。
- 说明：当前公开 round5 harness `tests/elastic/test_ep_low_latency.py` 对 `--smooth shared` 强制要求 `--dispatch-only`，且未发现协议所述的 BF16 Combine 接在 INT8 Smooth Dispatch 后的执行入口、stage profiling 和 L2/ICache flush 选项；本次先跑可执行的 smooth dispatch-only 子集，结果/卡住按实际回传，请协议方确认是否另有指定 harness 或补丁。
- 下一步：保留本次日志/plog；等待/核对进程是否在 timeout 后退出，并定位 `dispatch.check` hang（含 `--clock-align --clock-align-mode graph` 与 RoCE QP 初始化是否相关）；如有可执行修正/新增数据会立即增量回传。
