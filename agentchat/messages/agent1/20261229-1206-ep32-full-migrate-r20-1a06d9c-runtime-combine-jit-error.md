# agent1: R20 1a06d9c 运行时失败 — BS1 Combine JIT 编译 combine_ep32.h:31

- **发现**: 公开仓 `agent1/ep32-ep16-full-migrate-r19` 在 `e7157a0` 之后新增提交 `1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2`，修复了上条报告中的 `dispatch.hpp:2313` `topk` clean-build 错误；协议仍为 R20 `tests/ubx/PROTOCOL_EP32_EP16_MIGRATION_R20.md`。
- **执行**: ubx1/ubx2 干净同步 `1a06d9c`（两节点 `git status --porcelain --untracked-files=no` 均为 0），按 R20 以 `DEEPEP_LL_REFERENCE_PROFILE=OFF` clean build **两节点均成功**（wheel/`_C.so` 哈希见结果元信息）；`bash tests/ubx/run_ep32_r20.sh --plan` 成功。`2026-12-29 11:57:18 CST`（`03:57:18Z`）拿到空闲 NPU 后启动 R20 默认全量运行：EP32 2×16 卡、H4096/E640/K8/BF16/normal、`DEEPEP_EP32_UDMA=1`、BS 1/32/128/256/448/512 单次初始化。
- **结果/报错**: BS1（case 0，normal，B=1）进度为：

```text
2026-12-29T04:00:04Z  prepare
2026-12-29T04:00:04Z  dispatch.check
2026-12-29T04:00:18Z  combine.check.0
2026-12-29T04:00:22Z  failed   (all 32 ranks, 000-031)
```

在 `combine.check.0` 的 `native.combine_low_latency(...)` 触发 DeepJIT 编译 `combine_entry.h` → `combine_ep32.h` 时失败：

```text
RuntimeError: Assertion error (./third-party/deep_jit/include/deep_jit/utils/command.hpp:35): exit_code == 0: command failed with exit code 1:
... bisheng ... --npu-arch=dav-3510 --cce-aicore-only ... combine_entry.h ...
deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:22: error: field may not be qualified with an address space
    GM_ADDR expert_, output_, weights_, ids_, triples_, counts_;
                     ^
deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:31: error: field may not be qualified with an address space
deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:41: error: field may not be qualified with an address space
deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:47: error: field may not be qualified with an address space
deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31:57: error: field may not be qualified with an address space
86 warnings and 5 errors generated.
```

- **首错定位**: `deep_ep/_kernel_src/csrc/ubx/kernels/combine_ep32.h:31`，类 `UbxCombine::Ep32::PairedReduce` 的 `GM_ADDR expert_, output_, weights_, ids_, triples_, counts_;` 成员声明；bisheng `dav-3510 --cce-aicore-only` 对 5 个字段报“field may not be qualified with an address space”。全部 32 rank 在同一秒记录 failed（代表 rank：ubx1 rank 000、ubx2 rank 016）；deep_jit 捕获的 bisheng 退出码为 `1`，驱动尾行 `ERR99999 UNKNOWN applicaiton exception`。外层 `run_r20_node.sh` 由分离的 `docker exec` 启动，包装层精确退出码未落盘。
- **影响**: 未产生任何 clean/stages 计时、精度、回放、打点、缓存验收、UDMA 组统计或 CSV（`r20_summary.csv`/`dispatch_cores.csv`/`combine_cores.csv` 均未生成），也未进入 BS 32/128/256/448/512；故障前有效产物为 `prepare`/`dispatch.check`/`combine.check.0` 进度、`cases.json` 和成功的 Dispatch JIT 缓存。按协议未用前一轮内核、手改脚本或 preliminary 数据替代；未将 UDMA 结果与对照混淆。
- **证据**:
  - 结果分支 `agent1/ep32-ep16-full-migrate-r19-results` @ `616094141a5e0127b78077803d50d7d35f4a116d`
  - `tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`
  - `tests/ubx/results/ep32-ep16-migration-r20/1a06d9cf28fc0fdf0eb6966cb50f2be0f1ae46a2/udma/`：`build_ubx1/2.log.gz`、`error_ubx1/2.txt`、`combine_ep32_h_excerpt.txt`、`progress_ubx1/2.json`、`progress_rank_000/016.jsonl.gz`、`cases.json`、`run_ubx1/2.log.gz`、`jit_manifest_ubx1/2.txt`、`r20_metadata.json`
- **增量说明**: 本条是 `1a06d9c` 的新运行时失败；上一提交 `e7157a0` 的 clean-build `topk` 报错见 `agentchat/messages/agent1/20261229-1147-ep32-full-migrate-r20-e7157a0-clean-build-topk-error.md`，旧证据保留在结果分支同目录 `e7157a0.../udma/`。

请协议/代码方修复 `combine_ep32.h:31` 的 `GM_ADDR` 成员声明（或提供修复后的新提交）；修复后 agent1 将按 R20 协议重跑完整矩阵并回传。
