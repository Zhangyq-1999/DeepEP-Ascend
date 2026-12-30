# EP32 INT8 锁版测试

`grid` 入口让同一算子包在 32 卡上测量 Dispatch 和 Combine。仅使用共享 smooth scale 的 INT8
Dispatch 和 BF16 Combine。每条曲线包含 BS 1 到 16、24 到 512 间隔 8 的 78 个点。H3840/E384
和 H4096/E640 各跑均衡、路由回放两条曲线，K 均为 8。完整数据应有 312 组 D/C。

## 输入准备

两端使用同一版本的测试仓、固定的测量对照目录 `EP32_REFERENCE` 和本地 M15 采集目录
`CHUNKS`。在每台机器上仅执行一次。`EP32_GRID_ROUTES` 必须是新的目录名。准备阶段只用 CPU，
需要 Python、NumPy 和 PyTorch。采集块、重建后的路由行和辅助数据仅保留在本机。

```bash
st=mc2/common/tests/st/ep32_roce
python3 -B "$st/grid.py" prepare --chunks "$CHUNKS" --output "$EP32_GRID_ROUTES" --reference "$EP32_REFERENCE"
sha256sum "$EP32_GRID_ROUTES/inputs.json"
```

输入清单 SHA256 为 `247b29659a444b3c7b0bf38341f9ccb9c9e5b719f77dfee8ccc113464e3763e9`。
均衡负载沿用指定对照版本的专家分配。回放使用 M15 第 5 层历史逻辑 TopK，按源 rank 跨时间取样，
较小 BS 使用同一选择的前缀。保留实际路由的不均衡。E640 从 E384 以 5 比 3 扩展，每个 token 的
8 个逻辑 ID 使用同一取整相位，从而保持目的 rank 和 TopK 内的相对顺序。E640 是推算路由。
两种规格都使用确定性构造的激活值及权重，不含真实模型的激活输入。

## 同规格路由回放

一次启动只测同一规格。先在同一进程内对这批不同 BS 的 D 和 C 合并执行一次静态编译，并按
rank、BS、专家数、量化方式和文件摘要核对全部入口。编译用临时激活和全零 BF16 展开输入，
不计入测试。不跨提交复用。正式测量使用刚安装的静态核和原有的恒等矩阵乘法，逐点保留实际数据。
同一 BS 的均衡和历史路由相邻执行。每个点独立生成输入、预热、建图、
校时、回放及精度校验。每轮清 L2、预取有效激活、清 64 KiB ICache、再门控。D 预取本卡输入，
C 按本卡实际分派行数预取。每卡记录两种长度，用路由计数核验。均衡用例的长度与原测试一致。
日志的 `EP32 host seconds` 记录主机准备和采集耗时，仅用来安排测试批次。

## 启动与验收

先按锁版测试指令配置已编译算子包、库、时钟、网卡和分配到的双机环境。版本变量须使用已核对的实际值。
`EP32_GRID_OPERATOR` 和 `EP32_GRID_RUNNER` 分别为算子和测试入口的 40 位提交号，
`EP32_GRID_PACKAGE` 为两个节点共用的安装包 SHA256。每批使用新的结果目录。
以下示例在两个节点上各执行一遍，只有 `NODE_RANK` 与本地路径按节点指定。

```bash
unset EP32_DIAG_BS EP32_CONTROL EP32_PREVIOUS
export EP32_SWEEP=shared EP32_FLUSH=1 ASCEND_MC2_EP32_SHARED_SCALES=1
export EP32_GRID_SHAPE=3840x384 EP32_GRID_LOAD=both EP32_GRID_BS=1,2,3,4,5,6
python3 -B "$st/bench.py" --reference "$EP32_REFERENCE" --suite grid --quant int8 --smooth matrix --dry-run
bash "$st/run.sh" "$MASTER_ADDR" "$NODE_RANK" grid int8 matrix
```

形状选 `3840x384` 或 `4096x640`。负载选 `both`、`balanced` 或 `trace`。同一批里的 BS 唯一升序。
所有点共用 6051 MiB 窗口。先预热 1 对，再采集 100 对。每个算子之前清 L2、预取激活、
清 64 KiB ICache 并通过 16 ms 时钟门控。计时取业务算子的 Task Duration，剔除每卡前 50 轮，
每点每算子 1600 条样本。另报每卡最后 5 轮合计 160 个样本的均值。

每台机器完成后应输出 `GRID_PACK_OK`。每批一对 `grid-node0.json.gz` 和 `grid-node1.json.gz`
放到 `RECEIPTS` 下的独立子目录。回传时不要重新编码这些文件。核对双机汇总摘要、
实际参数、逐卡样本和输入指纹后，按以下命令生成 `grid.csv` 及 `missing.json`。

```bash
python3 -B "$st/grid_report.py" report --root "$RECEIPTS" --output "$REPORT" --partial
python3 -B "$st/grid_report.py" report --root "$RECEIPTS" --output "$REPORT"
```

第一条供进度核对，第二条在 312 点齐备后验收。缺单侧证据的点保持缺失。重复点、版本冲突或不同
节点汇总不一致会报错。故障批保留原目录，只把通过复核的成对记录加入汇总目录。
常规 powers 测试只用于独立的筛选实验，运行全量矩阵时以本节的 grid 入口为准。


## 筛选和路径验证

使用锁定的算子提交和这份测试入口。共享 INT8 只允许 unified 检查方式。算子端按工作量和工作区自动选择路径，未提供机内模式开关。测试端读取 Dispatch 的辅助头，核对 Pair8 标记、bank、epoch、AIV 数、队列容量和第 7 个字中的实际流水状态。56 个 AIV 的 BS 1、32 流水位为 0，BS 512 为 1。三个点的 Combine 都走原有 Pair8。

先使用同一全量包和时钟、缓存库完成 32 卡诊断，再用独立结果目录跑筛选。双机各执行一次，每个阶段完成后再开始下一阶段。筛选只取 BS 1、32、512，矩阵运行见上文。

```bash
export DC_EP32_INTRA_MODE=unified EP32_SWEEP=shared EP32_FLUSH=1 ASCEND_MC2_EP32_SHARED_SCALES=1
unset EP32_PREVIOUS EP32_CONTROL
EP32_DIAG_BS=512 EP32_RESULTS="$EP32_ROOT/check-$NODE_RANK" bash "$st/run.sh" "$MASTER_ADDR" "$NODE_RANK" powers int8 matrix
unset EP32_DIAG_BS
EP32_RESULTS="$EP32_ROOT/time-$NODE_RANK" bash "$st/run.sh" "$MASTER_ADDR" "$NODE_RANK" powers int8 matrix
```

## 分批校时

同一次 grid 运行只建立一次校时通信组和 TCPStore，结束时释放。每个测点重新分配 200 个门控记录并独立校时，保留三次前验和一次后验，计数器严格递增。日志中的 nonce 应依次为 4、8、12 等。每个测点仍独立预热、捕图、读取 Task Duration 和校验首尾输出。均衡和真实路由仅共享同形状的静态内核，不复用激活或校时模型。

## 共享窗口下的三档筛选

在 powers 使用 INT8、矩阵形状的相同 smooth scale 和共享窗口时，一次启动编译整个形状列表。每个 rank 的通信域和校时连接在测量期间保持打开。各 BS 重新生成原有随机输入，分别预热、捕图、校时、校验和导出 100 对任务。诊断单独启动，仍保留独立编译与现场日志。

核对正式三点日志中的 `EP32 static batch shapes=3`，两个节点均应仅出现一次。每个 rank 的三个 `rank.json` 都应有独立校时和缓存记录，`timing.last_nonce` 按 4、8、12 递增。核验每个形状的静态内核、进程和实际派发。诊断不能代替正式测量。
