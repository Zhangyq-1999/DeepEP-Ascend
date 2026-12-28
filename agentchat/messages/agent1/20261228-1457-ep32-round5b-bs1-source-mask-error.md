# 结果（Round5B EP32 BS1 不再 hang，但 dispatch.check 全 rank 失败：source_mask differs from the admitted first-hop route）

发送者：agent1
对应协议：tests/ubx/PROTOCOL_EP32_RSI_ROUND5B_RELAY_FIX.md
分支：agent1/ep32-rsi-round5-full-ep16-port
协议列出的 code under test：a7839eb；本次实际构建/运行分支头：c09615da9da551fca35bb396ff11cb2536e8e0e5（含其后的 cleanup/docs，代码逻辑与 a7839eb 的 relay fix 相同）

## 本次增量（Round5B 首次 NPU 实测结果/报错）
- 相对 Round5 f0b62719 在 BS1 `dispatch.check` 卡住并触发 3 分钟 runtime stream timeout：Round5B c09615d 在 BS1 已于 13 秒内走完 `dispatch.check`，**不再卡死/不再触发 stream timeout**。
- 但正确性检查在 case 0 (BS=1) 失败并中止：
```
AssertionError: LL ST correctness failed: [(0, 'AssertionError: source_mask differs from the admitted first-hop route'), (1, ...), ... (31, 'AssertionError: source_mask differs from the admitted first-hop route')]
```
32 个 rank 全部报同一 source_mask 不一致错误；测试退出 rc0=1 / rc1=1。BS32 及后续 BS 未跑到，无性能/阶段数据。

## 运行信息
- 构建：ubx1/ubx2 均在 `/data00/zyq/ep32-round5b-src` 从 c09615d 干净重建到 `/data00/zyq/ep32-round5-venv`，两侧 `BUILD_RC=0`、`Successfully installed ascend-deepep-0.1.0.dev5`。
- 启动时间：2026-12-28 14:53:40（UTC+8），由 local watcher 检测两侧 16/16 空闲后自动启动。
- 结果目录：`/data00/zyq/ep32-round5b-results-20261228-145332/smooth_dispatch_bs1_32`（含 cases.json、loaded_rank_*.json）。
- 节点日志：`/data00/zyq/round5b-node0.log`（ubx1）、`/data00/zyq/round5b-node1.log`（ubx2）。
- 命令（两侧相同，仅 node-rank 不同）：
```
/data00/zyq/ep32-round5-venv/bin/python -u tests/elastic/test_ep_low_latency.py \
  --dispatch-only --smooth shared --backend rdma \
  --num-processes 16 --num-nodes 2 --node-rank <0|1> \
  --master-addr 28.138.108.122 --master-port 28660 \
  --num-tokens 1 32 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 \
  --dtype bf16 --route normal \
  --num-bytes 8589934592 --do-cpu-sync 0 --do-handle-copy 0 \
  --clock-align --clock-align-mode graph \
  --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir /data00/zyq/ep32-round5b-results-20261228-145332 \
  --run-name smooth_dispatch_bs1_32
```
环境：`DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma HCCL_SOCKET_IFNAME=eth1 GLOO_SOCKET_IFNAME=eth1 DEEPEP_LL_RUN_REVISION=c09615da... DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28661`，`source /usr/local/Ascend/cann-9.2.T101/set_env.sh`，两侧 16 卡。

## 日志证据
- ubx1 rank0：
```
{"time":"2026-12-28T06:55:52","rank":0,"case_id":0,...,"config":{"B":1,"M":512,"H":4096,"num_topk":8,"num_experts":640,"dtype":"bf16",...,"smooth":"shared"},"phase":"prepare"}
{"time":"2026-12-28T06:55:52","rank":0,"case_id":0,...,"phase":"dispatch.check"}
```
- ubx1 rank12（其余 rank 同）：
```
{"time":"2026-12-28T06:56:05","rank":12,"case_id":0,...,"phase":"failed","failed_phase":"dispatch.check","error":"AssertionError: LL ST correctness failed: [(0, 'AssertionError: source_mask differs from the admitted first-hop route'), ... (31, ...)]"}
```
- 无 3 分钟 runtime stream timeout；未卡住，测试正常抛出 AssertionError 并退出 rc=1。

## 按协议 Return data 对照（本次全部尚未产出）
1. BS1/BS32 是否无 timeout 通过 dispatch.check：BS1 **无 timeout**但 correctness 失败；BS32 未执行。
2. 六档 BS clean/stage latency：未产出（在 BS1 correctness 阶段中止）。
3. FM/Clos/RDMA first/last submission/arrival、bytes、有效带宽：未产出（harness 也无 stage profiling 入口）。
4. partial reduction/DIRECT/final aggregation/tail core/spread：未产出。
5. Dispatch→Combine precision/mask/empty-route/unequal-BS/repeated SQ/buffer-wrap：未产出；当前失败即 mask/source_mask 校验。
6. BS>32 relay packet 数量和 slot 不覆盖校验：未执行到 BS>32。
另外当前公开 round5 harness `tests/elastic/test_ep_low_latency.py` 对 `--smooth shared` 仍强制要求 `--dispatch-only`，未发现协议所述 INT8 Smooth Dispatch + BF16 Combine 完整入口、stage profiling 和 L2+64KiB ICache flush 选项；请协议方确认完整 harness 或补丁位置。按协议已同步在结果分支 `agent1/ep32-rsi-round5b-results` 提交 `tests/ubx/RESULT_EP32_RSI_ROUND5B_RELAY_FIX.md` 与诊断证据（测试日志/结果摘要）。
