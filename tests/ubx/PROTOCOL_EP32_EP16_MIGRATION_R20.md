# Round 20 · EP32 Smooth INT8 Dispatch 与 BF16 Combine

代码沿用公开仓 [Zhangyq-1999/DeepEP-Ascend](https://github.com/Zhangyq-1999/DeepEP-Ascend) 的 `agent1/ep32-ep16-full-migrate-r19`。本轮协议号为 R20。两机必须锁定同一个提交。

**结果只推公开仓的 `agent1/ep32-ep16-full-migrate-r19-results`。** 记录放到 `tests/ubx/RESULT_EP32_EP16_MIGRATION_R20.md`，原始证据放到 `tests/ubx/results/ep32-ep16-migration-r20/<code-sha>/<udma或mte>/`。保留旧轮次。清理日志中的机器地址、认证信息和个人路径。

## 默认执行

两台 Ascend 950 UBX，每机 16 个 rank，H4096、E640、K8、M512，normal seed 0。只初始化一次，按 **BS 1、32、128、256、448、512** 顺序跑。先过 BS1 的编译、精度、回放及打点检查，之后自动继续。每档分别采 Dispatch 干净版、Dispatch 打点版、Combine 干净版、Combine 打点版。单独统计各算子，不把两段相加当作端到端耗时。

1. 各节点按 [UBX 构建说明](../../docs/ubx.md) 准备同一 CANN、SHMEM 子模块及 wheel。用新的 JIT 缓存目录。关闭 SuperKernel，使用静态特化、普通 JIT 和 ACLGraph。构建时关闭旧的全局参考打点。R20 通过独立 JIT 源码区分干净版和打点版。
2. 使用 [moe-comm-bench](https://gitcode.com/LiuZonggu/moe-comm-bench) 的 `scripts/build_cache_flush.sh` 构建 `libspot_cache_flush.so`，两个节点均设置 `SPOT_CACHE_LIB` 为绝对路径。该库只用于测试准备。设备算子使用 Ascend C、SHMEM 公开接口。禁止引入其他通信库、私有 SQ 或自建 WQE。
3. 在两台机器分别设置 `NODE_RANK` 为 0 和 1，设置相同的 `MASTER_ADDR`、`MASTER_PORT`、`DEEPEP_SHMEM_ENDPOINT`。沿用已验证的 RDMA 网络配置、可见 16 卡和 Python 3.11 环境。脚本自行启动进程，无需外层 torchrun。

```bash
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
export DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF
python -m pip install -r requirements-build.txt
python scripts/build_shmem.py
python -m pip install . --no-build-isolation --no-deps --force-reinstall
export PYTHON="$(command -v python)"
export EP_JIT_CACHE_DIR="$(mktemp -d)"
export DJ_JIT_CACHE_DIR="$(mktemp -d)"
bash tests/ubx/run_ep32_r20.sh --plan
bash tests/ubx/run_ep32_r20.sh
```

脚本默认 `DEEPEP_EP32_UDMA=1`。两机同时使用 MTE、UDMA、RoCE 的建链能力需真机验证。若混合初始化或 UDMA 失败，先保存首错和日志，退出后两机使用新进程执行以下对照。不得将对照报成 UDMA 结果。若仅需复现某档，可向同一脚本传入 BS 列表。

```bash
DEEPEP_EP32_UDMA=0 bash tests/ubx/run_ep32_r20.sh
# 单点复现示例
bash tests/ubx/run_ep32_r20.sh 512
```

## 冷缓存与计时

同一通信流，先准备路由和权重。每次被测调用都执行以下顺序。

1. 分核读取无关缓冲区，独立地址 D2D，再 CMO 预取第三块无关缓冲区。三块各覆盖一个 L2 容量。
2. 仅 CMO 预取有效激活。Dispatch 为本卡 BF16 输入，Combine 为本卡有效专家输出前缀。空前缀跳过预取。每行 8192 B，核对 `cache.json` 中的 `activation_bytes`、L2 大小、AIC 数量和库哈希。
3. 64 KiB NOP 清 ICache。A5 设备时钟按轮放行，随后执行目标算子。Dispatch 的 ID 类型转换在刷新之前。运行时没有逐轮主机集合通信。
4. 预热 5 次，图内 10 次。校准前的探测回放不进入统计。正式回放取后 5 轮、32 rank 算术均值，另报每轮均值和最快、最慢卡均值差。只报目标 kernel 的 profiler 时间。缺库、缺时钟记录、错过 deadline、精度失败或缺核不计通过。
5. 端到端使用真实 Dispatch handle，校验量化值、反量化 scale 位、每行三元组、直接行类型、源掩码和原始 FP32 权重。Combine 与独立 CPU 参考比较。远端多专家小计在跨机前有一次 BF16 舍入，区别于 BF16 包的无损编码。保留实际误差和失败样例。

## 待验证的数据路径

| 环节 | 本轮实现与检查 |
| --- | --- |
| Dispatch | 并行预量化。一个源 token 一行，携带有效 K 槽、专家与源内序号。0–7 核各负责一段连续 token，等与该段相交的生产者后向 `rank ^ 16` 发送一次载荷和一条有序通知。空段只发通知。整段传输包含未命中远端的 token。Count 保留原控制面，单独统计。 |
| 机内展开 | 首端按需向 `rank ^ 8` 镜像，接收端按 64 位有效图展开，每个半区只写本组对应的专家，维持 DIRECT 三元组。机内用 MTE，未启用 RoCE 分流。 |
| Combine | H4096 K8 BF16、每机 16 卡、M≤512、超过 32 个 AIV 且 UB≥96 KiB 使用新路径。三元组与原始 TopK 计算配对掩码，交换路由的时间计入内核。每 64 token 分波。专家行至少 2048 条且开启 UDMA 时使用公开 defer/submit，按对端聚合，最多 8 行一批。其他成员发送和半区间传输走 MTE。 |
| 规约及跨机 | 0–7 核承担跨机同号卡，8–15 远端半区，16–23 本地半区，24–31 最终规约，其余核发成员。单专家原值转发，FP32 权重只乘一次。半区内按 K 顺序 FP32 累加，跨半区多行小计保留 FP32。跨机每 token 至多一个 BF16 结果，6144 B 压缩或 8192 B 原值，最多两个相邻 token 合并。每条有序 HNS 1825 QP 仅队尾 Quiet。 |
| 边界 | 不同 BS 使用源卡实际长度与固定容量地址。检查空桶、第二行单独命中、混合长度、压缩回退及双 bank 回放。仅有等长 normal 的本轮性能命令不能证明其他分布全部通过。其他形状沿用通用路径。 |

## 结果与定位

在两节点合并本次 `benchmark-runs/<run>` 的目录树，保留 rank 000–031。将合并目录设为 `RUN_DIR`，运行下列命令生成三份 CSV。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR"
```

- `r20_summary.csv` 区分 clean 与 stages。只使用 clean 数据判断性能，单列打点开销。
- `dispatch_cores.csv` 提供每核预量化、条带就绪、RoCE 首次下发和末次返回、Quiet、收件观测、镜像字节数、最终展开与接收轮询。检查各核 `quantized_rows` 之和等于本卡 BS。8 个数据 QP 的 `rdma_payload_bytes` 总和应为本卡 BS × tokenStride，另外 8 条 32 B 通知。Count 单列。
- `combine_cores.csv` 提供每核发成员、编码耗时、等待、逐波最后成员观测、半区回传和消费、跨机小计提交和消费、最终输出。分别记录 FM、Clos、跨机字节、合并/回退数、UDMA 批次数和 Quiet。检查 UDMA 组确实出现 `udma_rows`。八个跨机核每轮都应有队尾回收。
- 每核时间以本卡最早入口为零点。跨卡先用每轮校准模型换算至相同参考时钟。接收端首次读到标记只能给出到达上界。准备、队列等待和传输可以重叠，不累加各段当整核时间。FM/Clos 的提交字段表示软件发起观测，不能用作物理到线时间。
- 保留 `summary.json`、`cases.json`、每轮原始时钟及校准表、每核 `stages_00.json`、`cache.json`、目标 kernel CSV、准确性证据和两端代码、wheel、SHMEM、JIT 哈希。失败时立即回推已通过的档位、首错 rank、命令、退出码、编译日志或故障前最后一条进度记录。不得用前一轮内核或手改脚本替换失败结果。
