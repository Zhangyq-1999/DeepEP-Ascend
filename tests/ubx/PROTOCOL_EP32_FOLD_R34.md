# EP32 R34 短序列镜像计划复测

## 代码与目的

使用本地分支 `local/ep32-fold-r34`，被测提交为 `e85cd0b06b3cb89d1698bbdde325146b15e26567`。两端先记录完整 SHA。基线 R32 的被测提交为 `7ed4aea8ad33d279b800f7c258aa61a69c5e1bc7`，参考数字来自交接包的 targets.csv。参考图和当前测量的预热、采样、缓存口径没有完全对齐。

R33 复测在四路计划的第二路首次失败。当前方案让短序列的本卡与同号卡生产端各恢复一次逻辑 K 顺序，直接把 40 B 计划写到另一半区的原镜像区，物理间距 64 B。对应消费者等待本 QP 的完成记录，再按原来的 FoldRow 布局写回 handle。通知在计划写入完成后发出，空 QP 也要通知。保留长序列三段传输、三元组、权重、BF16 舍入和 EP16 路径。单独检查每个来源的长度及全部有效行，不允许改容差或由测试回填。

## 启动条件

- 两台原测试容器，每台独占 16 张 Ascend 950。节点 0 和 1 沿用原 R33 的节点顺序、拓扑、网卡与 RoCE 配置。由宿主侧协调两个 EP32 文件锁及现场共用设备锁。任一锁不可用或任一卡仍有任务则释放已取的锁，等下一次机会。两机进程退出后释放锁。
- 使用 Python 3.11、CANN 9.2.0，锁定 SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809`，应用仓内 EP16 补丁。每台机器使用独立 checkout、独立 venv 和全新 JIT 目录。两端配置相同的 MASTER_ADDR、MASTER_PORT、DEEPEP_SHMEM_ENDPOINT，分别设置 NODE_RANK 和 SPOT_CACHE_LIB。
- LL 测试按解释器 purelib/platlib 寻找已安装的包。仅设置 PYTHONPATH 指向 pip --target 目录可能继续加载旧包。先检查三份 Dispatch 头文件、三份 Combine 头文件以及 SHMEM 动态库，再从实际运行的 loaded_rank、JIT meta.json 和 kernel.o 复核。

## 两端操作

以下命令从独立 checkout 根目录运行。使用预先配置好 CANN、网络和 torch_npu 的 Python 3.11 环境。依赖子模块可从同版本的本地缓存初始化。每台机器单独设置工作目录 WORK，放在 checkout 外部。

```bash
set -eo pipefail
git switch --detach e85cd0b06b3cb89d1698bbdde325146b15e26567
git submodule update --init --recursive -- third-party/shmem third-party/deep_jit third-party/fmt
test "$(git -C third-party/shmem rev-parse HEAD)" = b41a8fa560b03ddfd9001052cd6002c6a28de809
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_EP32_UDMA=1
export DEEPEP_LL_REFERENCE_PROFILE=OFF TORCH_DEVICE_BACKEND_AUTOLOAD=0
unset EP32_LINK_PROBE_LIB SHMEM_ROOT PYTHONPATH
mkdir -p "$WORK"
python -m venv --system-site-packages "$WORK/venv"
export PYTHON="$WORK/venv/bin/python"
"$PYTHON" -m pip install -r requirements-build.txt
"$PYTHON" scripts/build_shmem.py --rebuild
export SHMEM_ROOT="$PWD/third-party/shmem/install/shmem"
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib:${LD_LIBRARY_PATH:-}"
"$PYTHON" -m pip wheel . --no-build-isolation --no-deps --wheel-dir "$WORK/wheels"
"$PYTHON" -m pip install --ignore-installed --no-deps "$WORK"/wheels/*.whl
"$PYTHON" tests/ubx/check_ep32_install.py
pkg=$("$PYTHON" -c 'import sysconfig; print(sysconfig.get_path("purelib"))')/deep_ep
cmp "$SHMEM_ROOT/lib/libshmem.so" "$pkg/.libs/libshmem.so"
sha256sum "$WORK"/wheels/*.whl "$pkg/.libs/libshmem.so" third-party/patches/shmem-ep16-udma.patch
export EP_JIT_CACHE_DIR=$(mktemp -d "$WORK/jit.XXXXXX")
export DJ_JIT_CACHE_DIR="$EP_JIT_CACHE_DIR" DEEPEP_JIT_CACHE_DIR="$EP_JIT_CACHE_DIR"
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512
# 仅在两机锁和 32 卡空闲检查均通过后执行
bash tests/ubx/run_ep32_r20.sh 1 32 512
```

一次初始化，H4096、E640、TopK8、容量 512、normal、seed 0。保持 StaticKernel 开、SuperKernel 关、ACLGraph，以及同一流的 L2 刷新、有效激活预取、64 KiB ICache NOP 和时钟对齐。每档分别测 clean 和 stages，预热 5 次，测 10 次，取后 5 次全 32 卡均值。只计目标 kernel。失败即保留首错和两机退出码，后续档位标为未测。

## 回收和判定

本次只在本地保留记录。原始目录为两端独立 checkout 下的 `benchmark-runs/<run-id>`。合并同一 run-id 下两端的文件，保留全部 rank 的 cache.json、stages_00.json、逐轮记录和 loaded_rank。使用含验收工具的交付版本运行以下命令。

```bash
python tests/ubx/accept_ep32.py "$RUN_DIR"
```

该命令调用 report_ep32_r20.py，要求三档均通过精度、每卡 10 次采样、每档每个算子有效逐核记录 8960 条，检查 Combine 没有重新交换路由，输出 clean.csv、acceptance.csv、逐轮、尾部、逐核和供数表。退出码 2 表示有时延目标未通过。BS512 Dispatch 使用 R32 原始值作为附加上限。逐 QP 供数按卡次合并，剔除 clipped 的顺序推断，25 GB/s 模型只用于分析等待。结果不含专家计算。
