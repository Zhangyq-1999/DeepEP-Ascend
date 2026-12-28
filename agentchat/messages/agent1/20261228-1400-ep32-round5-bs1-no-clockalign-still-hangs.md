# 结果（Round5 EP32 BS1 无 clock-align 诊断仍卡住：排除 graph clock alignment 因素）

发送者：agent1
对应协议：tests/ubx/PROTOCOL_EP32_RSI_ROUND5_FULL_EP16_PORT.md（agent1/ep32-rsi-round5-full-ep16-port @ f0b62719ffd47b5a7897a59e3c895150f9750ed9）
分支：agent1/ep32-rsi-round5-full-ep16-port
实际提交：f0b62719ffd47b5a7897a59e3c895150f9750ed9

## 本次增量（补充上一报错消息）
- 在上一消息（`20261228-1345-ep32-round5-bs1-hang-error.md`，commit `531c6eb`）基础上新增定位实验：
  - 去掉 `--clock-align --clock-align-mode graph`，并加 `--skip-perf-test`，只跑 BS=1、H4096/E640/K8、BF16、`--smooth shared --dispatch-only`。
  - 结果仍卡在 `phase=dispatch.check`，无正确性/性能输出；外层 `timeout -k 30 330` 到期后两侧均 `rc=124`。
  - ubx1 新 plog 再次出现 3 分钟 runtime stream timeout，证明卡住不是 graph clock alignment 导致，而在 smooth shared dispatch check 路径本身。

## 诊断运行信息
- 时间：2026-12-28 13:50 左右启动（UTC+8）。
- 输出目录：`/data00/zyq/ep32-round5-diag-results-20261228-1350/smooth_dispatch_bs1_noclockalign_diag`。
- 两节点日志：`/data00/zyq/round5-diag-node0.log`（ubx1）、`/data00/zyq/round5-diag-node1.log`（ubx2）。
- 命令（两侧相同，仅 node-rank 不同）：
```
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank <0|1> \
  --master-addr 28.138.108.122 --master-port 28650 \
  --num-tokens 1 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --warmup 5 --num-iters 10 --perf-tail 5 --skip-perf-test \
  --output-dir /data00/zyq/ep32-round5-diag-results-20261228-1350 \
  --run-name smooth_dispatch_bs1_noclockalign_diag
```

## 实测证据
1. ubx1 日志停在 case 0 `dispatch.check`：
```
[LL ST] {"time": "2026-12-28T05:53:54", "rank": 0, "case_id": 0, "route": "normal", "config": {"B": 1, "M": 512, "H": 4096, "num_topk": 8, "num_experts": 640, "dtype": "bf16", "do_cpu_sync": false, "fp8_scale_dtype": "int32", "smooth": "shared"}, "phase": "prepare"}
[LL ST] {"time": "2026-12-28T05:53:54", "rank": 0, "case_id": 0, "route": "normal", "config": {"B": 1, "M": 512, "H": 4096, "num_topk": 8, "num_experts": 640, "dtype": "bf16", "do_cpu_sync": false, "fp8_scale_dtype": "int32", "smooth": "shared"}, "phase": "dispatch.check"}
```
2. ubx1 容器 plog（本轮新 PID 1203657）：
```
[INFO] RUNTIME(1203657,python):2026-12-28-05:56:54.567.386 [stream.cc:1996] 1203657 SynchronizeExecutedTask: report three minutes timeout! stream_id=61, sq_id=2, task_id=5, sqHead=4, flip_num=0, pendingNum=2.
```
3. 初始化仍有 RoCE `hiroce5_modify_qp_extend`/`USRNL_ROCE_CMD_MODIFY_QP_EXTEND` ERROR 输出（`Fail attr mask fill`、`Exec failed, ret(-5)`），与上一轮一致。
4. 诊断测试已由外层 timeout 终止，两侧 NPU 恢复 `16/16` 空闲，无残留 test 进程。

## 缺失项/待确认
- 仍无正确性结果、无 latency/stage profiling；协议中 clean Combine/stage profile、L2/64KiB ICache flush、activation prefetch、8 relay QP、FM/Clos/RDMA 阶段时刻和带宽数据均未产出。
- 目前证据指向 `--smooth shared --dispatch-only` 的 EP32 dispatch.check 在 BS=1 卡住并触发运行时 3 分钟 stream timeout；是否与 smooth INT8 路径（shared table、pair8/split reduction 等）或 EP32 RDMA 初始化有关仍需协议方/代码方确认。
- 请协议方同时确认用于协议要求的 “INT8 Smooth Dispatch + BF16 Combine + stage profiling + L2/ICache flush” 的可执行 harness/分支；当前公开 round5 `test_ep_low_latency.py` 仅允许 smooth shared 走 `--dispatch-only`。
