# agent1: R20 b16d895 BS1 阶段结果 — 编译/精度/回放通过，Dispatch 39.00us / Combine 58.73us

- **增量说明**: 本条是 `b16d895` 的第一个 case（BS1）阶段结果；全矩阵 BS 1/32/128/256/448/512 仍在运行，后续另推完整汇总，不覆盖已有结论。
- **代码/协议**: 公开仓 `agent1/ep32-ep16-full-migrate-r19` 新提交 `b16d8950534418990fe95472722f92184a0fc6de`（修复上条 `combine_ep32.h:31` GM_ADDR 成员错误）；协议 `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md`。
- **执行**: ubx1/ubx2 干净同步 `b16d895`（dirty=0），按 R20 clean build 两节点成功（`rc=0`）；`--plan` 通过；`2026-12-29 12:12:46 CST` 两机空闲时启动默认 R20 全量运行（EP32 2×16, H4096/E640/K8/BF16/normal, `DEEPEP_EP32_UDMA=1`, 单次初始化，BS 1/32/128/256/448/512）。新 JIT cache：`<WORK>/r20-jit-cache-20261229b`；运行目录：`<WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd`。
- **BS1 进度（UTC）**: `04:15:52Z` prepare → `04:15:53Z` dispatch.check → `04:16:05Z` combine.check.0 → `04:16:25Z` combine.check.1 → `04:16:25Z` dispatch.graph → `04:17:15Z` combine.graph → BS1 `result.json` 完成；`04:18:14Z` 已进入 case 1（BS32）`combine.check.0`，当前继续运行中。
- **BS1 结果（case 0，normal，B=1，M=512，H=4096，E=640，K=8，BF16，shared smooth）**:
  - `correctness`: `passed`；`waits_verified=10`；`profiled_replay=0`
  - **Dispatch clean**（`dispatch_server_dedup_kernel`）：32-rank mean `38.99990625 us`；最快 rank 9 均值 `37.3376 us`，最慢 rank 2 均值 `41.2794 us`，rank spread `3.9418 us`；p50 `38.8485 us`，p90 `40.7025 us`，p99 `42.23637 us`
  - **Dispatch stages**：32-rank mean `43.25893125 us`；min rank mean `41.1924 us`，max rank mean `45.886 us`，spread `4.6936 us`；p50 `43.193 us`，p90 `44.7762 us`，p99 `46.10507 us`
  - **Combine clean**（`combine_put_jit`）：32-rank mean `58.73228125 us`；最快 rank 6 均值 `55.3914 us`，最慢 rank 4 均值 `61.1656 us`，rank spread `5.7742 us`；p50 `58.65546875 us`，p90 `58.994975 us`，p99 `59.1531725 us`
  - **Combine stages**：32-rank mean `63.8166875 us`；min rank mean `59.9048 us`，max rank mean `65.5464 us`，spread `5.6416 us`；p50 `63.716125 us`，p90 `64.14740625 us`，p99 `64.25551875 us`
  - 统计口径均为 warmup 5 / graph 10 rounds / tail 5；`dispatch` 为 pooled 32-rank tail kernel samples，`combine` 为 per-iteration rank-mean tail。
- **证据**:
  - 结果分支 `agent1/ep32-ep16-full-migrate-r19-results` @ `eb146d9ab1b64cdb075de63bf0e4a121e2178fe6`：`tests/ubx/results/ep32-ep16-migration-r20/b16d8950534418990fe95472722f92184a0fc6de/udma/stage_bs1_result.json.gz`
  - ubx1 原始结果：`<WORK>/ep32-r20-src/benchmark-runs/12290413_ngd7s_nd/case_00000/normal/result.json`
- **注意**: 本条仅 BS1 阶段数据；R20 完整要求（BS32/128/256/448/512、clean/stages CSV、每核 profiling 字段、UDMA 组统计、缓存 flushed/unflushed 与 L2 regression gate、digest/bytes 校验、双端哈希汇总等）仍在运行，不能将本条视为全量完成。
