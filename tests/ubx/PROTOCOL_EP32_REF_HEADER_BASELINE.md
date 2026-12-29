# Round 23 · EP32 分块镜像转发与逐帧收件对照

在公开仓 [DeepEP-Ascend](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-ref-header-baseline` 测试本轮代码，两机锁定相同的完整 SHA。独立分支从 R20 `b16d895` 切出。R21、R22 沿用各自的协议和结果分支，请先完成已在运行的测试和链路微基准。R21 前七次启动均在算子运行前中断，记录中有 SIGKILL，第五次另一机随后报 SHMEM 初始化 -3，尚无算子时延。请确认两机均已分配给本次任务再启动，遇到资源冲突保留日志，勿中止他人进程。

**结果只推同一公开仓的 `agent1/ep32-ref-header-baseline-results`。** 首次从本轮被测提交建结果分支，重试时保留历史。报告写入 `tests/ubx/RESULT_EP32_REF_HEADER_BASELINE.md`，原始结果放在 `tests/ubx/results/ep32-ref-header-baseline/<完整代码SHA>/mte/<run-id>/`。不要将结果提交到代码分支。去掉凭据、机器地址和个人目录。

## 本轮要回答的问题

R20 的 BS512 远端条带约在 148 µs 可见，但镜像展开与收件持续到后半程。先看更早交付小块能否缩短最后收件时间，再看 Combine 逐帧消费与固定步长回传能否降低收尾时间。此组同时改变多个环节，不能据此给单项优化分配收益。

参考 [zq8 Dispatch 和 Pair8 Combine 两个头文件](https://github.com/Zhangyq-1999/DeepEP/tree/f9d61e0/reference/a5_roce)。基于 DeepEP 的三元组和原始权重实现，通信使用 Ascend C 与公开 SHMEM 接口。保留 R20 的 8 个跨机同号卡发送通道、真实 Dispatch 输出和机内两个 8 卡组。机内使用 MTE，不在机内分流 RoCE，不需要额外的规约计划。未使用参考实现的通信库、双通道初始化或预计算计划，结果不能等同于其原生性能。

- Dispatch 保留并行 Smooth INT8 预量化与连续条带发送。同一 token 的行保持不变，由接收端读路由项。每块仅对另一半区需要的连续行发送一次镜像，发布有效位后本地展开。双槽在复用时等待上次读出。检查跨机条带、首块镜像、最后收件三者的时间差，镜像时间点现在代表首块可见。
- Combine 机内成员把 BF16 的符号、低字节、三个高频幅值和例外值无损编码。每帧 504 B 数据加 8 B 轮次标记，首帧同时携带帧数。按 K 槽等本 token 的有效帧，12–16 帧压缩、17 帧回退。时间戳记录规约核观测到齐的时刻，不能当成网口物理到达时间。
- 同机半区小计保留 FP32，单成员保留原值并只乘一次权重。跨机按 64 token 分波，每个 QP 负责 8 个连续位置。多成员在本机加权后转 BF16，单成员由源端加权。按有效连续段合并，跳过空洞，每个非空组在同一 QP 发布一次有序通知，队尾 Quiet。这里有意使用固定步长 BF16 对照压缩回传，`packed_returns` 应为 0，`merged_returns` 计多行连续段。比较 WQE 数、线上字节和末波完成时间。

## 双机运行

两台 UBX Ascend 950，每机 16 卡。H4096、E640、K8、容量 512，normal seed 0。Dispatch 输入 BF16，量化为共享 Smooth INT8。Combine 使用 BF16 专家输出与 FP32 权重。沿用 R20 的 Python 3.11、CANN、SHMEM 网络及 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 缓存库。两机 `NODE_RANK` 分别置为 0、1，配置相同的 `MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT`，各自设置 `SPOT_CACHE_LIB` 为本机 `libspot_cache_flush.so` 绝对路径。两机从本轮代码根目录执行，使用新的构建目录和 JIT 缓存。

```bash
set -eo pipefail
git rev-parse HEAD
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
git submodule status third-party/shmem
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=0
python -m pip install -r requirements-build.txt
python scripts/build_shmem.py
WHL="$(mktemp -d)"
python -m pip wheel . --no-build-isolation --no-deps --wheel-dir "$WHL"
sha256sum "$WHL"/*.whl
python -m pip install --force-reinstall --no-deps "$WHL"/*.whl
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan
bash tests/ubx/run_ep32_r20.sh
```

复用 R20 的执行器，无外层 torchrun。单次初始化跑完 BS **1、32、128、256、448、512**。BS1 先检查 JIT、Dispatch 与 Combine 精度及图回放，通过后自动继续。每档分别采集两个算子的 clean 和详细打点。StaticKernel 开、SuperKernel 关、ACLGraph。每轮同流执行 L2 分核读、独立地址 D2D 和 CMO 清理，仅 CMO 回填有效输入激活，64 KiB NOP 刷 ICache，A5 时钟拉齐，目标 kernel。Dispatch 回填源激活，Combine 回填有效专家输出。预热 5 次，回放 10 次，仅取后 5 次 × 32 卡均值。时间只计目标 kernel。

## 原始记录与比较

保留两机命令、提交、参考版本、环境、wheel 哈希、SHMEM 子模块及实际动态库哈希、JIT 源与对象哈希、两机退出状态和偏差说明。将两机 `benchmark-runs/<run>` 按相同目录结构合并，保留 rank 000–031，设置 `RUN_DIR` 指向含 `summary.json` 的合并目录。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r23_summary.csv
```

1. 回传 `r23_summary.csv`、`iterations.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`cases.json`、`summary.json`、精度报告、全卡 `cache.json`、`stages_00.json`、时钟校准、原始 profiler 和两机日志。迭代从 0 编号，5–9 为计分样本。
2. 按 BS 列出 clean 均值、逐轮全卡均值、最快与最慢卡均值差、精度和连续回放。对照 R20 结果提交 `50e2905`。如有 R21 同配置有效结果，另列一栏。打点结果只用于归因。
3. Dispatch 报预量化、首末跨机提交、条带与镜像观测、最后收件、Quiet 和各链路字节。Combine 报编码行数、回退行数、成员轮询、半区等待、回传首末提交、Quiet、每波最终输出、拖尾核角色。按校准后首提交至末次接收观测算带宽，没有对应接收观测时只报字节与已知边界。缺少的字段标记未测。
4. 若同版本同输入的冷、热对照中 Combine 增幅同时超过 5 µs 和 20%，或 BS1、32 增加超过 3 µs，单列 L2 问题，分输入、暂存区、收件区、局部结果和标记轮询定位。无同版本热数据时不推算冷热差。
5. 首错立即回推失败阶段、两机第一条异常及前后日志、真实命令、编译参数和完整诊断、已通过档位。若在初始化前中断，另存退出信号、进程资源和两机时间线。不可跳过精度或修改口径后标作通过。
