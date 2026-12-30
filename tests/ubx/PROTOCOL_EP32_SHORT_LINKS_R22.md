# Round 22 · EP32 短消息启动与小批量回传

在公开仓 `Zhangyq-1999/DeepEP-Ascend` 测 `agent1/ep32-short-links-r22`。先完成已在跑的任务。R22 从 R21 的 `7b016b0` 派生，单独保留 R21 的结果，方便分离本轮影响。**结果只推同一公开仓 `agent1/ep32-short-links-r22-results`**，报告写 `tests/ubx/RESULT_EP32_SHORT_LINKS_R22.md`，原始记录放 `tests/ubx/results/ep32-short-links-r22/<被测完整SHA>/udma/`，保留历史。失败也推该分支，注明首错阶段、代码 SHA、两机退出码、编译命令与完整首错，去掉凭据、主机地址和个人路径。

## 为什么先测启动

R20 的 `b16d895` 已在两机跑通 6 档，结果提交 `50e2905`。从每轮每卡的逐核记录重算，BS1 的 160/160 个卡次最后结束的都是跨机规约核。有回传的核平均在 21.44 µs 取得配对路由，34.75 µs 首次提交小计，55.98 µs 结束 Quiet。BS32 对应 23.40、41.21、89.64 µs，末核 152/160 为跨机规约核。时间点来自带打点版本。Quiet 包含等待已提交传输的时间，不能直接当作可删除的开销。

R22 在同一个进程里先测 FM、Clos 和跨机短消息，再测 D/C。Combine 对单核负责不超过三个成员行的 MTE 任务直接复用三个原值槽，跳过排序和编码。配对源单个 QP 只有一波工作时，规约后直接发 BF16 小计，单专家仍沿用原格式。分组、权重、累加顺序、双行聚合、八条跨机 QP、队尾 Quiet 不变。检查减少编码后首包提前多少，并同时观察多传字节是否推迟末包。重点 BS1、32，其他档位检查回归。Dispatch 沿用 R21。

## 双机运行

本轮修复了 `f9e8249` 探针误用源码头文件目录的问题，仅更新测试脚本与交接说明。已在两机用相同版本构建好 wheel 和 SHMEM SDK 时，直接更新脚本，设置好下方环境后从 `export PYTHON` 继续。仅有预构建 SDK 的工作区不要重新初始化子模块或运行 `build_shmem.py`。探针和 wheel 应使用同一份 SDK，默认取 `third-party/shmem/install/shmem`，如构建时使用自定义目录请设置一致的 `SHMEM_ROOT`。支持 `install` 为符号链接。单独执行 `bash tests/ubx/run_ep32_r22.sh --build-probe` 可在不初始化通信和占卡的情况下先检验编译、链接。`--plan` 只列测试计划。已用原提交补齐头文件并开始运行时无需中断，回传时注明实际提交和采用的头文件路径。

以下命令适用于从源码完整新建环境。

两机各 16 张 UBX 950，按 R20 成功环境加载 CANN、Python 3.11、网卡，分别设置 `NODE_RANK=0`、`NODE_RANK=1`。设置相同的 `MASTER_ADDR`、`MASTER_PORT` 和 `DEEPEP_SHMEM_ENDPOINT`。两机分别将 `SPOT_CACHE_LIB` 指向 moe-comm-bench 编译的 `libspot_cache_flush.so`。在两机相同提交的仓库根目录执行，外层不再套 torchrun。

```bash
git rev-parse HEAD
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
python -m pip install -r requirements-build.txt
python scripts/build_shmem.py
python -m pip install . --no-build-isolation --no-deps --force-reinstall
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)" DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r22.sh --plan
bash tests/ubx/run_ep32_r22.sh
```

一次初始化完成五组探针及 BS 1、32、128、256、448、512。H4096 E640 K8，容量 512，normal seed 0。真实 Dispatch 输入 BF16、共享 Smooth INT8，Combine 输入 BF16，原始 FP32 路由权重。用真实三元组及计数。每档 D/C 都采集 clean 和 stages，StaticKernel、ACLGraph、关闭 SuperKernel。每轮同流依次清 L2（分核读、独立源目标 D2D、第三块 CMO）、CMO 预取有效激活、64 KiB NOP 清 ICache、A5 时钟对齐、被测 kernel。预热 5 次，回放 10 次，取后 5 次 × 32 卡均值。保留 3 次精度验证与连续 Combine 检查。确认 INT8 结果和 scale、有效行、三元组、mask、权重、BF16 输出误差及连续回放。

如探针失败，先上传错误并结束该次两机任务。仅为了不阻塞 D/C 数据，可在保留同版 wheel 的新进程单独运行 `bash tests/ubx/run_ep32_r20.sh`，另存于 `dc-only/`，标明探针未通过，不能混入默认结果。

## 必须回传

1. 合并两机 rank 目录后运行 `python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r22_summary.csv`。返回该表、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json`、精度结果、加载版本和 JIT 哈希，保留两机日志、各 rank 的时钟、cache、逐轮 profiler CSV 和 stages 原始文件。
2. 保留 `case_00000/normal/clock_graph/link_*/rank_*/` 下的 `link.json`、`replay_00.json`、`clock_alignment.json` 和原始记录。每卡双向配对，FM 用 rank XOR 1，Clos 用 XOR 4，各测 MTE 与 UDMA，跨机 XOR 16 只测 RoCE。每方向 8 核各发 8192 B 数据及 32 B 通知，每个网络 QP 由一核独占。MTE 从 UB 发送，UDMA 和 RoCE 包含注册区暂存。探针独立计时，不混入 D/C。
3. 分链路报后五轮的下发时长、接收观测时长、Quiet 区间、整核时长和偏差。每个源 rank 的 65536 B 有效数据除以该源最早发起到配对端最晚观测通知的校准时间差，单位 B/ns 即 GB/s。保留时钟误差界，若时差被误差覆盖请标无效。该指标只反映短突发，不能代替持续峰值。通知观测上界包含收端轮询开销。首发前的暂存和末尾校验搬出只计入探针整核。
4. 对比 R21 同口径的路由到达、阶段等待、成员压缩行、小计原值行、跨机字节、首末提交、末核角色、Quiet 和最终输出。对 BS512 额外核对 R20 现象，Dispatch 配对条带最晚观测均值约 148 µs，远端镜像约 379 µs，接收末包约 512 µs。Combine 的发成员核约 421 µs 结束。先查机内展开和成员供数，未经链路证据勿归因于量化或 RoCE。若有同版同输入热缓存对照，冷缓存增加超过 5 µs 且超过 20%，或 BS1/32 增加超过 3 µs，另列专家输入、暂存、收件、小计与标记轮询的差异，保留原始数据供 L2 专项定位。
