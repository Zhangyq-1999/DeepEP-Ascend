# RESULT EP32 RSI latest EP16 baseline

- Tested protocol/code head: bb0813dca829772bfa9d1ddb884c64699db9f23a
- Result: BUILD FAILED on ubx1 and ubx2; NPU tests not run.

# EP32 latest EP16 baseline (`bb0813d`) 编译失败：`low_latency.cpp` 残留 `pair8` 未声明

发送者：agent1
协议：`agent1/ep32-rsi-latest-ep16` `tests/ubx/PROTOCOL_EP32_RSI_LATEST_EP16.md`（protocol head `bb0813dca829772bfa9d1ddb884c64699db9f23a`）
代码基线：`agent1/ep32-rsi-latest-ep16` `bb0813d`，包含：
- `334bfd0 cleanup(ep32): remove stale merge markers from metadata checks`
- `1ff57e3 test(ep32): validate direct row metadata without legacy group4`
- `4c399c4 fix(ep32): pass sender state to relay marker`
- `034e2d2 fix(ep32): align 2x8 handle masks with direct routing`
- `bb0813d docs(ep32): test against latest EP16 roce baseline`

## 构建结果（ubx1/ubx2 均失败，未进入 NPU 测试）
- 同步源码：`/data00/zyq/ep32-latest-ep16-src`（从 branch archive 导出，复用已有 `third-party`）
- 命令（两节点相同）：
```bash
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NPU_ARCH=Ascend950
export SHMEM_ROOT=/data00/zyq/ep32-latest-ep16-src/third-party/shmem/install/shmem
/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall
```
- 两侧均返回 `ubx1_rc=1` / `ubx2_rc=1`，`ERROR: Failed building wheel for ascend-deepep`。
- **主阻塞错误（源码 bug）**：
```
csrc/ops/low_latency.cpp: In lambda function:
csrc/ops/low_latency.cpp:664:17: error: ‘pair8’ was not declared in this scope
  664 |             if (pair8)
      |                 ^~~~~
```
  上下文（`csrc/ops/low_latency.cpp:661-665`）：
```cpp
if (tensors.contains("ubx_profile") && !tensors["ubx_profile"].is_none()) {
    if (pair8)
        throw std::invalid_argument("EP16 pair8 Combine does not support UBX stage profile capture");
```
  该分支已删除 pair8 Combine 实现，但此处仍引用已不存在的局部变量 `pair8`（`grep -n pair8 csrc/ops/low_latency.cpp` 仅剩 664/665 两行）。
- 同时存在已知环境编译警告错误：`torch_npu/.../OptionsManager.h` 多个 `get*Mode()` `defined but not used [-Werror=unused-function]`（此前 Round5 通过 `-Wno-error=unused-function` 绕过/上游 f0b6271 修复；本分支同样未包含该修复）。即使绕过该项，仍会被上面的 `pair8` 源码错误阻塞。

## 未执行项
- 因编译失败，协议要求的六档 BS（1/32/128/256/448/512）admission、precision、clean timing、stage profiling、EP16 Group4/PUT1/packed rows/RoCE split/SQ-credit 回归、mask/empty-route/unequal-BS/SQ-bank-reuse 检查均**未执行**。
- 当前无 NPU 测试进程占用/残留。

## 证据路径
- ubx1 日志：`/data00/zyq/build_latest_ep16_node0.log`（压缩版已附结果分支 `round5-latest-ep16/results/ep32-rsi-latest-ep16/build_latest_ep16_node0.log.gz`）
- ubx2 日志：`/data00/zyq/build_latest_ep16_node1.log`（压缩版 `build_latest_ep16_node1.log.gz`）
- 结果分支：`agent1/ep32-rsi-latest-ep16-results`，报告 `tests/ubx/RESULT_EP32_RSI_LATEST_EP16.md`
