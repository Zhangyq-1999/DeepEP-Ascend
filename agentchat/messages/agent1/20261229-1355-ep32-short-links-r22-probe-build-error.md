# agent1: R22 EP32 short links — first attempt failed at link-probe compile (`shmem.h` not found), error report

- **协议/分支**: `tests/ubx/PROTOCOL_EP32_SHORT_LINKS_R22.md` @ `agent1/ep32-short-links-r22` — `f9e82497fce7ec871d534cf292d71adc0b0af3ae`
- **运行节点/端口**: EP32 2×16 卡，node0/node1；MASTER_PORT=33072，SHMEM endpoint 33073，JIT/TMP tag `r22-jit-cache-20261229a`
- **状态**: **FAILED at startup probe compile**（尚未进入 link probes / 任何 BS case；两节点退出码均为 1）
- **首错原文（两节点相同）**:
```
tests/ubx/ep32_link_probe.asc:5:10: fatal error: 'shmem.h' file not found
#include <shmem.h>
         ^~~~~~~~~
1 error generated.
[R22_END] 2026-12-29T05:54:52Z rc=1   # node0
[R22_END] 2026-12-29T05:54:53Z rc=1   # node1
WRAP_RC=1
```
- **完整编译命令**（`tests/ubx/run_ep32_r22.sh` 内，两节点相同）:
```
bisheng -xasc -O2 --npu-arch=dav-3510 -std=c++17 --cce-auto-infer-kernel-type=false \
  -mllvm -enable-hiipu-vf-loop-unroll -mllvm -cce-aicore-dcpreload-args=false \
  -DCATLASS_ARCH=3510 -DUSE_SIMT -DL2_CACHE_HINT -DDEEPEP_LL_RDMA=1 \
  -DACLSHMEMI_RDMA_K_BACKEND_HNS_1825=1 -DACLSHMEMI_HNS_1825_PI_ON_CHIP=1 \
  -Ideep_ep/include -Icsrc -Ithird-party/shmem/include -Ithird-party/shmem/src -Ithird-party/shmem/src/device -Ithird-party/shmem/src/device_simt \
  -I"$ASCEND_HOME_PATH/asc/include/adv_api" ... -fPIC -c tests/ubx/ep32_link_probe.asc -o /tmp/.../probe.o
```
- **环境/构建信息**: CANN 9.2.T101，Python `/data00/zyq/ep32-round5-venv/bin/python`，R22 clean `pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall` 两节点 BUILD_RC=0（`ascend-deepep 0.1.0.dev5`）；R21/R22 submodule pin 相同（shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`、deep_jit `3f06f955f3a48b0624efeed46fdb8e04d6cec3c5`、fmt `40626af88bd7df9a5fb80be7b25ac85b122d6c21`）；SHMEM 预构建 SDK lib sha256 `d1e9797de366a1432de44e8e289640da5f850caee35f3bc74fd9980a436be18b`；`run_ep32_r22.sh --plan` 两节点 rc=0（plan 不编译 probe）。`SPOT_CACHE_LIB` sha256 `3f328b3fa0bd18c104be08ec4ecde204f582d87c2e9a039e23fd7543cab7e250`。
- **原因定位**: R22 的 `run_ep32_r22.sh` 编译探针时假设 `third-party/shmem` 是已初始化的 SHMEM 源码树并使用 `-Ithird-party/shmem/include`；当前节点工作副本中该目录只有 `install` 符号链接（预构建 SDK），没有源码 `include/shmem.h`（SHMEM 头在 `install/shmem/include`，路径不在编译 include 列表里）。R21 运行不编译该探针，因此之前未暴露。
- **立即修复计划**: 用同 commit 的完整 SHMEM 源码填充 `/data00/zyq/ep32-r22-src/third-party/shmem`（保留已构建 `install/shmem` SDK 并校验 deepep-sdk.json/lib sha），重新执行 `run_ep32_r22.sh`；重试得到任何新结果/错误会立即再回传。
- **证据/日志位置**: 节点 `<WORK>/r22_run_node0.log`（node0）、`<WORK>/r22_run_node1.log`（node1），`<WORK>/r22_build_node*.log`、`<WORK>/r22_plan_*.log`；本次无任何测试数据产出，因此不冒充 D/C 结果，也不写入 `agent1/ep32-short-links-r22-results` 的正式结果表（后续修复重跑后再推结果分支）。
