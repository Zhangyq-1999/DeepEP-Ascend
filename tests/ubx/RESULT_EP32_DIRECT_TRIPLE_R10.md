# EP32 Direct Triple R10 (90c1896) BS1: Dispatch check passed, Combine check.0 hang persists (31 ranks stuck; rank11 TCPStore timeout)

- 协议: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R10.md`（`agent1/ep32-latest-ep16-migrate`, commit `305ed09`，code `90c1896`）
- 结果文档: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R10.md`
- 结果目录: `tests/ubx/results/ep32-direct-triple-r10/`
- 结论: **BS1 `dispatch.check` 全部 32 ranks 通过（含恢复的 `token_type[:valid_rows]==1` 校验）；随后 `combine.check.0` 仍在 32/32 ranks 开始后挂起。到第 144s 时 rank 11 在 `agree_check` 等待 `collective/14/check.status` 超时 120000ms 报 `RuntimeError: TCPStore ... wait timeout`，其余 31 ranks 仍停在 `combine.check.0` 无返回；已终止本轮自进程**。无 `507035`/vector core timeout/MTE 对齐错误。未运行 BS32/128/256/448/512，无时延/profiling 数据。

## 构建与协议注意项

- 两节点从 `90c1896` 新建独立目录 `/data00/zyq/ep32-r10-src`（`git archive 90c1896` 导出，补齐 `third-party/deep_jit` 和 `third-party/shmem/install` 为既有构建产物），clean build：
  - `source /usr/local/Ascend/cann-9.2.T101/set_env.sh`; Python `/data00/zyq/ep32-round5-venv/bin/python`
  - `DEEPEP_NPU_ARCH=Ascend950`, `SHMEM_ROOT=/data00/zyq/ep32-r10-src/third-party/shmem/install/shmem`
  - `rm -rf build && python -m pip install . --no-build-isolation --no-deps --no-cache-dir --force-reinstall`（两节点 rc=0）
- 安装 wheel:
  - ubx1 size 4853017 sha256 `b3d641294b0b811da4136d1f23dcd6fd2a2df9fad967b31d4affd31e676117b4`
  - ubx2 size 4853014 sha256 `61cc5ce3f3047368a24990ef0326c78d337da3338f81fda7fe7b9c776041a4bb`
- 源码/安装文件哈希（两节点一致）:
  - `csrc/kernels/combine/low_latency.cpp` `174c2ce4400311a1c4338714ccb4ce17436c4456299ddff602eb850b992fe2e7`
  - `deep_ep/backends/mesh_clos/elastic.py` `ee0826da6e2fb5033df6963b35308ada765347861a40f68a89c4d99b1dcea66a`（site-packages 中已确认同哈希且包含 `torch.ones((c,), dtype=torch.int32, ...)` world32 rdma token_type 初始化）
  - `dispatch.hpp` `3cdaa248fcfc3ea87d00cf02d908e599f1c01f242bbb5c52613b07becf1a43f3`
  - harness `tests/elastic/test_ep_low_latency.py` `6ed888f0fecbc53a176532630342a4879efe60b2bb0a1106533ce77d2472b207`（既有带 stage-profile/cache 控制 overlay；按 R10 放行条件恢复 `if types[i] != 1 or not valid:` token_type==1 检查）
- **JIT kernel 协议注意项（重要）**: 使用全新唯一缓存目录（`EP_JIT_CACHE_DIR`/`DJ_JIT_CACHE_DIR` = `/data00/zyq/r10-jit-cache-1798490022`，新 `TMPDIR`），目录内由新进程生成的 kernel sha256 为：
  - `dispatch.e5f6d2b7f2fb32d9fdbd86b1ef9ca345/kernel.o` `cf848241c38a04f447d1660874b1b6f179cf2a9a37bc7903067b5f6399728dd7`
  - `combine_put.10d17e281c8e775a504af4360094da13/kernel.o` `df251b42354146ec13fc8dc98182fe84a88e1edb9a91e94f55b7f16cd25ddd6d`
  - 这两个 JIT 源文件相对 R9 未修改，因此哈希与 R9 相同，属于重新编译产物而非复用 R9 缓存。R10 的 Combine `low_latency.cpp` 改在 `libdeepep_kernels.so` 中：该库两节点均由 R9 `59b17753...` 变为 **`94d3fc765cefde0806ca5daea76dc459eb5893e315033f17627c1ae24ece4465`**；`_C` 也变为 ubx1 `90ef0972...` / ubx2 `918bd848...`；`libshmem.so` 保持 `d1e9797d...`。已确认实际加载 90c1896 产物；若协议方仍要求 Combine JIT 哈希也变化，请确认该 gate 是否应改为比对 `libdeepep_kernels.so`/`_C`。

## 运行命令与时间线

- 运行脚本两节点 `/data00/zyq/run_r10_node.sh` sha256 `7c0d3d57c616e1ec2db1ef26e72c2d219b02f5448916704c20e6ce8917e3995e`：EP32 2x16 卡、Shared Smooth INT8 Dispatch + BF16 Combine、H4096/E640/K8/normal、BS1、StaticKernel on/SuperKernel off/ACL Graph on、L2 flush + 有效专家激活回填 + 64 KiB NOP ICache flush + clock align、warmup 5/measured 10/tail 5、master `30892`/shmem `30893`、每 NPU 单进程、输出 `/data00/zyq/ep32-direct-triple-r10-20261229/bs1`（两节点本地同名路径）。
- 启动前确认 ubx1/ubx2 均 16/16 NPU 空闲且无其他 `test_ep`/`spawn_main`；等待约 20 分钟后在 `04:33:42 CST`（20:33:42Z）独占启动，运行期无双任务冲突。
- `prepare`: `20:36:05Z`；`dispatch.check`: `20:36:05Z`；`combine.check.0`: `20:36:15Z`（32/32 ranks 均记录）。
- `dispatch.check` 全 32 ranks 通过（R10 的 Direct metadata + `token_type==1` 校验通过），全部进入 `combine.check.0`。
- `20:38:39Z` rank 11 记录 `phase=failed, failed_phase=combine.check.0, error=RuntimeError: TCPStore rank=11 stage=collective/14/check.status: wait timeout after 120000ms, keys: /megamoe/64234cd58f1f4940a3eed1f0325c1738/collective/14/result`（traceback 在 `test_ep_low_latency.py:2729 agree_check(check_combine,...)` -> `agree_check` host_gather）。
- `combine.check.0` 开始后 144s 时除 rank11 报 timeout 外，其余 31 ranks 仍停在 `combine.check.0` 未返回；rank16-31 全部仍为 `combine.check.0`，rank0-10/12-15 仍为 `combine.check.0`。
- `20:39:20Z`（CST 04:39:20）主动终止本轮自进程，`rc0=143 rc1=143`；两节点已确认无 `test_ep_low_latency.py.*30892` 残留。
- 输出日志中未见 `507035`、vector core timeout、MTE non-atomic unaligned、SQ wrap 或 aivec 异常；未见 device exception；无 kernel 返回，故无异常 core/PC。
- 原始 progress 文件: `/data00/zyq/ep32-direct-triple-r10-20261229/bs1/r10_bs1/case_00000/normal/progress_rank_000..031.jsonl`（ubx1 rank0-15 / ubx2 rank16-31，包含在 `tests/ubx/results/ep32-direct-triple-r10/` 的 tar.gz 中）。

## 当前缺失交付项（因 BS1 Combine hang 停止）

- 无 Combine check 结果/精度通过结论、无时延；
- 无 Dispatch/Combine/端到端全 rank 均值、最快/最慢 rank、spread、实际字节数/带宽；
- 无 BS32/128/256/448/512 数据；
- 无 FM/Clos/RoCE 首末 WQE、成员到达、局部规约、小计回传、DIRECT 到齐、最终规约结束 stage profile；
- 未做 graph replay/mask/空路由/重复 TopK/容量边界/SQ 回绕精度校验；
- 无 `summary.csv`/case 结果 JSON。
