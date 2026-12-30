# Round 21 · EP32 机内 URMA、Smooth 预取与 BF16 压缩流水

代码取公开仓 [DeepEP-Ascend](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-urma-prefetch-r21`。两机锁定同一个提交。R21 包含 R20 的两个编译修复 `1a06d9c` 和 `b16d895`。使用本轮代码重建 wheel，不能复用 R20 的编译缓存。

**结果只推同一公开仓的 `agent1/ep32-urma-prefetch-r21-results`。** 从被测提交建立结果分支，已有结果则保留历史。报告写入 `tests/ubx/RESULT_EP32_URMA_PREFETCH_R21.md`，原始记录放到 `tests/ubx/results/ep32-urma-prefetch-r21/<code-sha>/udma/`，故障对照另放在 `mte/`。标明代码 SHA、结果 SHA、两个节点的运行状态，移除凭据、机器地址和个人目录。

## 默认运行

两台 UBX Ascend 950，每机 16 卡。H4096、E640、K8、容量 512、normal seed 0。Dispatch 使用 BF16 输入和共享 Smooth INT8，Combine 使用 BF16 专家输出和 FP32 权重。使用真实 Dispatch 的三元组、计数和原始路由，不在计时外生成规约计划。

沿用双机已验证的网卡、SHMEM 和 Python 3.11 环境。分别设置 `NODE_RANK` 为 0、1，设置相同的 `MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT`。两机的 `SPOT_CACHE_LIB` 分别指向由 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `scripts/build_cache_flush.sh` 构建的 `libspot_cache_flush.so`。两个节点在本轮代码根目录执行以下命令。

```bash
git rev-parse HEAD
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
python -m pip install -r requirements-build.txt
python scripts/build_shmem.py
python -m pip install . --no-build-isolation --no-deps --force-reinstall
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan
bash tests/ubx/run_ep32_r20.sh
```

R21 复用 R20 启动脚本。无需外层 torchrun。一次初始化顺序跑 **BS 1、32、128、256、448、512**。先检查 BS1 编译、精度与回放，成功后自动继续。每档各有 Dispatch 和 Combine 的干净版、详细打点版。保留静态特化、ACLGraph、关闭 SuperKernel。每次同流执行无关数据分核读、独立源目标 D2D、第三块缓冲区 CMO、仅有效激活 CMO、64 KiB NOP 清 ICache、A5 时钟对齐、目标算子。激活分别为 BF16 源输入和有效专家输出前缀。每档预热 5 轮、执行 10 轮，只统计后 5 轮全部 32 卡的目标 kernel 时间。

若发生编译或运行错误，优先回推首个失败阶段、两机真实命令、完整编译诊断、首错日志和已经成功的样本。保留对应的 JIT 源文件、参数和产物哈希。不要改参数绕过错误后报告通过。仅在需要定位 UDMA 问题时，退出原进程，两机使用新的 JIT 目录并以 `DEEPEP_EP32_UDMA=0 bash tests/ubx/run_ep32_r20.sh 256 448 512` 做 MTE 对照。复现单点时可以只传失败 BS。

## 对照与判断

| 环节 | 变化 | 核对证据 |
| --- | --- | --- |
| Dispatch 量化 | 当前行的 FP32 乘积生成后，下一行的 BF16 读入与当前行的量化、打包重叠 | 各核预量化起止、量化总行数、条带就绪、第一条 RoCE 提交 |
| Dispatch 机内展开 | 源卡有效 BS 至少 256 且工作区足够时，预取两组路由目录，按对端最多 8 项批量提交。连续有效镜像行合并，不发送空洞。自卡使用 MTE | 区分源 BS 和本卡 BS。报告 UDMA 行数、提交数、首末提交、目录等待、镜像连续段数、Quiet 起止及最后收件观测 |
| Combine 成员发送 | 本卡规约的专家行直接读原输入。其余行使用三槽预取、无损编码和原值回退。有效专家行数至少 2048 时使用 UDMA。56 核配置下，本卡 BS 至少 256 时，8–31 核各辅助一个发送核处理至多 16 行，跨暂存区复用边界的分片不借核 | 区分主核与辅助核的编码行数、槽复用等待、辅助完成和发送核等待、提交前暂存区写回等待、UDMA 提交与 Quiet。记录本地单行直读引起的跨机原值行比例变化 |
| Combine 规约 | 四组双行输入槽，保持各半区 K 顺序和 FP32 加权累加。最终输出使用该角色空闲的队列工作区，至下一次 Cast 才等待复用 | 逐波成员观测、半区小计发送和接收、跨机合并行数及实际字节、回源观测、末次输出提交和完成 |
| 跨机 | 两算子数据路径均由 0–7 核向同号卡发送，机内不做 RoCE 分流。Dispatch 仍整段发送，包含无远端命中的 token。Combine 单成员回源后加权，多成员在远端加权并舍入一次 BF16，最多两行一包 | 分别统计 8 个 QP 的字节、WQE、首次提交、最后提交和 Quiet。Count 控制通信单列。确认权重没有重复应用 |

只用干净版判断性能，打点版用于归因。对照优先使用同一测试口径的 R20 `b16d895` 成功数据。若无可用 R20 结果，直接报告本轮绝对值，标注缺少对照。按实际快路径命中情况分组，BS256 附近可能有的卡未达到 2048 行。不要仅根据开关判定走了 UDMA。

## 回传内容

合并两机的 `benchmark-runs/<run>` 目录，保留 rank 000–031，以该目录为 `RUN_DIR`。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r21_summary.csv
```

1. 回传 `r21_summary.csv`、`dispatch_cores.csv`、`combine_cores.csv`、`summary.json`、`cases.json`、各卡 `cache.json`、`stages_00.json`、时钟校准及每轮 profiler 原始记录。分别报告后五轮均值、最快与最慢卡均值差、末核及其等待项。
2. 核对 Smooth INT8 值和反量化 scale、有效行数、三元组和槽号、源掩码和权重、BF16 误差与连续回放。报告最大误差和首错样例。保留构建版本、SHMEM 子模块、wheel、缓存库和 JIT 哈希。
3. `encode_ticks` 在压缩流水中记录暴露的等待，不能当作 VF 完整运行时间。`stage_fence_ticks` 已包含在 `udma_issue_ticks` 内。发送记录是软件提交观测，接收标记只给到达上界。跨卡用校准后的同一时基，带宽从对应链路首次提交算至末次接收观测。无法分离时标明缺少观测，不用整核耗时代替。
4. 对照前五档与 BS512，判断首波供数是否提前、借核是否推迟局部规约、尾部是等待跨机小计还是前序规约积压。若已有同口径热缓存结果，额外标注冷启动差值，不混合计入验收均值。
