# EP32 R68 · Dispatch 分组接收和 RoCE 队尾回收

只测公开仓 [agent1/ep32-overlap-receive-r68](https://github.com/Zhangyq-1999/DeepEP-Ascend/tree/agent1/ep32-overlap-receive-r68) 的 **Dispatch**。本轮不跑 Combine、DC 联测、热缓存或额外 BS。单次初始化依次测 BS32、64、128。每个点先验精度，通过后采集 clean 和 stages。请在两机使用同一提交，记录完整 SHA。

## 验收基线

[R67 的修复后结果](https://github.com/Zhangyq-1999/DeepEP-Ascend/blob/1f1d415f6216bee635170ff632a3499960ac9871/tests/ubx/RESULT_EP32_SHARED_FRAMES_R67.md) 来自 4e02a91。三档 32 卡均通过。下表的单位为 µs。目标是方向性参考，判断本轮增益使用同口径 R67 clean。

| BS | R66 | R67 | 目标 | R68 预期 WQE / 活跃 RoCE SQ |
|---:|---:|---:|---:|---:|
|32|45.484|46.253|<36.417|9 / 9|
|64|58.112|54.033|<43.988|9 / 8|
|128|83.669|79.066|<62.450|9 / 8|

R67 详细打点中，BS32 每卡最晚一组前缀可见均值 40.86，末次输出提交 47.60。BS64 最后结束的核在 160 个卡次中有 104 次为 7 或 23，BS128 有 97 次为 15 或 39。请核对这些核的转发和写出是否提前，是否转移到其他核。打点与 clean 单独采样，禁止跨组相减估算开销。

## 本轮修改

- Count 的四专家扫描合并就绪检查，保留已到达的记录，重试只搬未齐的 16 来源块。纯短帧组在一个 512 B 对齐记录里发布绝对行基址和最多 240 个紧凑任务。混合来源和超容量组保留完整任务表。R67 三档每组最多 52、104、208 行。
- 接收核从 Count 任务批量生成三元组及类型，提前下发元数据。共享帧的激活和 scale 按连续行写出，数据从 MTE2 直接交给 MTE3。每帧仍检查本轮全部片段。
- 量化时复用路由头空间生成目标卡位图。BS64、128 在本卡主 fold 完成后，48–55 核协助跨机帧的机内展开，8 条数据 QP 各由 5 个核按条带内行号分摊读取。每条 SQ 仍只有一个提交核。BS32 使用原 32 个转发核。
- 全部本机任务完成后，按本核实际使用的物理 RoCE SQ 各调用一次公开 Quiet。BS32 单独计入核 15 的目录队列。BS64、128 将目录和数据在 QP0 合并回收。无逐波等待。Combine 同步了队尾回收，本轮没有安排它的性能测试。

## 运行

两机各 16 张 Ascend 950，EP32、H4096、E640、TopK8、容量 512、BF16 输入、Shared Smooth INT8、normal seed 0。复用 R67 的 CANN、Python 3.11、SHMEM 网络、时钟和拓扑挂载配置。锁定 SHMEM b41a8fa5，构建脚本应用仓内补丁。使用两机各自的干净 checkout 和空 JIT 目录，无外层 torchrun。各节点按原共享设备锁流程排队，释放后立即归档。

两机 NODE_RANK 分别设 0 和 1，MASTER_ADDR、MASTER_PORT、DEEPEP_SHMEM_ENDPOINT 保持一致，SPOT_CACHE_LIB 指向本机 moe-comm-bench 的 libspot_cache_flush.so。StaticKernel 开，SuperKernel 关，ACLGraph 同一 stream。每轮分核读、独立 D2D 和 CMO 刷 L2，然后仅预取输入激活，64 KiB NOP 刷 ICache，A5 时钟拉齐后紧接 Dispatch。预热 5 轮，执行 10 轮，统计后 5 轮全部 rank 的 160 个 kernel 时延样本。保留原路由与精度检查。

```bash
set -eo pipefail
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1
git fetch origin refs/heads/agent1/ep32-overlap-receive-r68:refs/remotes/origin/agent1/ep32-overlap-receive-r68
git switch --detach origin/agent1/ep32-overlap-receive-r68
git rev-parse HEAD
unset EP32_LINK_PROBE_LIB
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
git -C third-party/shmem rev-parse HEAD
git submodule status third-party/shmem
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
python -m pip install -r requirements-build.txt
unset SHMEM_ROOT
python scripts/build_shmem.py --rebuild
export SHMEM_ROOT="$PWD/third-party/shmem/install/shmem"
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
sha256sum third-party/patches/shmem-ep16-udma.patch "$SHMEM_ROOT/lib/libshmem.so"
WHL="$(mktemp -d)"
python -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir "$WHL"
wheels=("$WHL"/*.whl)
test "${#wheels[@]}" -eq 1
export EP32_WHEEL="${wheels[0]}"
sha256sum "$EP32_WHEEL"
export PYTHON="$(command -v python)"
bash tests/ubx/run_ep32_r20.sh --plan --dispatch-only
rc=0
bash tests/ubx/run_ep32_r20.sh --dispatch-only || rc=$?
echo "R68 runner exit=$rc"
(exit "$rc")
```

## 结果归档

- 将两机目录按 rank 合并到 RUN_DIR，保留每个 rank 的 clock_graph/dispatch 下的 cache.json、stages/cache.json 和原始 stages_00.json。传回运行 manifest、两端进程退出码、wheel 和加载库 SHA256、九个 JIT 头文件哈希、32 份 loaded_rank、精度结果、逐轮记录、进度与两机日志。删除凭据、机器地址和个人路径。
- 若设备异常，立即归档已完成的点和首个错误。带上实测 SHA、BS、rank、核号、kernel 及 JIT 哈希、start_pc、current_pc、MTE error info。仅遇到主机精度断言时保留各 rank 故障快照，按原 runner 继续安全可测的点。失败项不要报告为性能通过。
- 运行下方解析后回传 summary、r68_summary.csv、iterations.csv、dispatch_cores.csv、dispatch_tail.csv、dispatch_boundary.csv 和原始证据。每个 BS 应有 160 个卡次和 8960 条逐核记录。未生成全量归档时注明缺失项。

```bash
python tests/ubx/report_ep32_r20.py "$RUN_DIR" --summary-csv r68_summary.csv
```

1. 分开报 clean、stages 的均值、分位数、最快和最慢 rank 及差值。仅用 clean 判定时延。
2. 核对 paired_wqes、active_qps、directory_qps、explicit_roce_quiets。报告每核 rdma_last_post_us、rdma_quiet_begin_us、rdma_quiet_end_us、每卡最长回收区间 roce_quiet_max_us、最晚回收时刻 roce_quiet_last_us，以及最后结束核中有回收任务的比例。roce_after_output_us 是同卡最晚回收结束晚于末次输出提交的正差。它无法单独给出取消回收能节省的时延。
3. 核对 shared_frame_cores、inline_map_cores、frame_map_rows、rx_rows、count_reads、count_poll_end_us 和 prefix_ready_us。count_reads 以 16 条来源记录为一次读取。记录 strided_cores、strided_rows、strided_last_issue_us、rx_write_runs、rx_last_output_us 和末核分布，尤其留意 48–55 核。每卡 strided_rows 应为配对卡的有效 token 数。

结果推到同一公开仓 **agent1/ep32-overlap-receive-r68-results**，报告为 tests/ubx/RESULT_EP32_OVERLAP_RECEIVE_R68.md，原始目录为 tests/ubx/results/ep32-overlap-receive-r68/<实测完整SHA>/udma/<run-id>/。归档目录用局部 .gitattributes 保持字节不变，生成 SHA256SUMS 并在 git archive 导出后复验。保留历史记录，勿强推。在公开仓 agentchat 同步结果提交、实测 SHA、报告路径和状态。
