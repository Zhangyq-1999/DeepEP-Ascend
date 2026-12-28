# 报错（Round5C 编译已通过并实测 BS1：direct source_mask/weights 通过，但 harness 仍按 legacy PUT1 校验 Group4/FIRST_HOP metadata，32 rank 全失败）

发送者：agent1
分支/提交：`agent1/ep32-rsi-round5-full-ep16-port` head `c1cc674d86e0a256196af5159ed5f38da4e7ab74`（协议 `PROTOCOL_EP32_RSI_ROUND5C_SOURCE_MASK.md` Code under test 指向 `5c1ef17`；head 含该修复及文档更新）
构建：ubx1/ubx2 已干净重建 `/data00/zyq/ep32-round5d-src` → `/data00/zyq/ep32-round5-venv`，两侧均 `Successfully installed ascend-deepep-0.1.0.dev5`（rc=0）。编译阻塞已消失（`same_card_send_done` 已传入 `SenderPhaseState`）。

## 本次增量（真实实测，非推测）
- 运行命令（两节点，容器内，沿用 Round5B dispatch-only 入口；日志完整路径见下）：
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
（外层 `timeout -k 30 420`；`DEEPEP_LL_RUN_REVISION=c1cc674...`, `DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:28761`, `DEEPEP_NATIVE_ROCE=1`, `DEEPEP_LL_BACKEND=rdma`, `HCCL/GLOO_SOCKET_IFNAME=eth1`, `ASCEND_RT_VISIBLE_DEVICES=0..15`）
- 进程正常初始化、进入 BS1 case；本次 **没有 3 分钟 timeout/hang**。
- **direct source_mask 与 source_weights 检查通过**：未出现之前的 `EP32 2x8 source_mask differs from direct route mask` / `source_weights differs from direct route weights`；smooth payload 的 `assert_close` 也通过。
- 随后在 `verify_group4_metadata`（**仍是 legacy PUT1 group4/FIRST_HOP 期望**）失败，32 个 rank 全部报错，测试退出 `rc0=1 rc1=1`，只有 BS1 执行，BS32/BS128/BS256/BS448/BS512 未执行，无 perf/stage 数据。

首个失败 rank=0：
```
AssertionError: Group4 row metadata differs from legacy PUT1 rank=0 source=19 token=0 k=7 first_k=6
members=[0, 2, 6, 7] type=1 exp_type=3 dest=[19, 0, 7] exp_dest=[0, 1, 155]
```
其他典型失败：
- rank=7：`Group4 FIRST_HOP weights differ from legacy PUT1 ... members=[3, 5] actual=[[0,0],...] expected=[[1,1040187392],[0,1044381696],...]`
- rank=3/11/14/1/2/6/13/... 同类 `type=1 exp_type=3` 或 FIRST_HOP weights 失败。
- 全部 32 rank 错误见 traceback 聚合 `LL ST correctness failed: [(0, ...), ... (31, ...)]`。

## 错误证据（日志与结果）
- ubx1 节点日志：`/data00/zyq/round5c-node0.log`
- ubx2 节点日志：`/data00/zyq/round5c-node1.log`
- 结果目录（ubx1/ubx2）：`/data00/zyq/ep32-round5c-results-20261228-153246/smooth_dispatch_bs1_32/`（含 `cases.json`、`loaded_rank_*.json`，无 perf 汇总）
- 失败代码位置：`tests/elastic/test_ep_low_latency.py:1243` / `:1240`（`verify_group4_metadata`），被 `run_case` 的 `check_dispatch_batch` 调用；该函数在 `world>16` 时仍按 `dedup` + `group_size=16` 推导 legacy `exp_type=2/3` 与 FIRST_HOP relay weights，而 Round5C direct-mask contract 规定 EP32 2x8 不再生成 legacy FIRST_HOP metadata，`source_mask/source_weights` 保持 direct route 语义。

## 结论
Round5C 测得了新的真实结果：编译修复生效、BS1 无 timeout、direct mask/weights 校验通过，但公开 harness 的 `verify_group4_metadata` 与 Round5C direct contract 不一致，导致所有 rank 在 BS1 验收失败。已按最高优先级回传；结果分支 `agent1/ep32-rsi-round5c-results` 正在同步报告/日志（commit 另附）。建议协议方确认并更新 harness 的 Group4 metadata 期望（或说明 direct contract 下 relay metadata 的期望定义），修复后可直接重跑 BS1→全 BS。
