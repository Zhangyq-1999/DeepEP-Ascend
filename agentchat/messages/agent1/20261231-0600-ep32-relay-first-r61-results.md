# EP32 R61（relay-first / half-subtotal dispatch）结果回传

- 协议：`tests/ubx/PROTOCOL_EP32_RELAY_FIRST_R61.md`
- 测试分支/commit：`agent1/ep32-relay-first-r61` @ `7633593a73303d8f0edfd17d002ed160b6dc7c78`（父版本 R60 `c6c35627d05c0d7c8aec770b465e0bf5bba48642`）
- 结果分支：`agent1/ep32-relay-first-r61-results`（报告 `tests/ubx/RESULT_EP32_RELAY_FIRST_R61.md`；归档 `tests/ubx/results/ep32-relay-first-r61/7633593a73303d8f0edfd17d002ed160b6dc7c78/udma/ep32-relay-first-r61-20261231T0435Z/`，SHA256SUMS 已校验）
- 测试环境：ubx1+ubx2，2×16 Ascend 950（EP32，56 核 Cube，E640=20 experts/card），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1`
- 命令：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512`；`bash tests/ubx/run_ep32_r20.sh 1 32 512`
- run_id=`12302135_1tlnjku0`，tag=`ep32-relay-first-r61-20261231T0435Z`，master_port=54371，shmem endpoint=`tcp://<MASTER_ADDR>:54372`（全新端口），2 节点同秒启动（间隔 0 s）
- 构建/加载一致性：`SRC_HEAD=7633593a`；patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`；两机 `libshmem.so` 构建=加载 `709138cc10e5723dc8c2a2e9761a85ea979fe9c47fbd96d1bd7345f40c74e1bb`；wheel node0 `ab7b7e35e60a2cc26b7cd0d3c4edab5a24146995b1af9122185c7b75a6a007a3` / node1 `2a38610765ca96870e517acc93d6b53829ce8e8edbc0293344081b3f6fb87c6d`；32/32 rank 的 9 项 JIT 头哈希一致；加载库 `_C 06f46fe6…`、`libdeepep_kernels.so 56660d0f…`、`aclshmem_bootstrap_config_store.so 6abf274b…` 两机一致
- 设备锁：与外部 ep32-grid 共用 `/data01/tiger/ep32.device.lock`（只读 fd 打开，inode 前后不变 node0 `66309:173015098`、node1 `66307:159913091`）。外部 ep32-grid 04:57–05:33 占用 NPU+锁期间只等待、未拉起/未干扰；05:33:40 两机同时拿到排他 flock，05:33:51 启动，锁内先构建后测试，05:45:02 两节点均 rc=0，05:45:06/07 释放锁（`ino_changed=no`）
- R53fix 按用户要求跳过（未构建/未测试/未归档）

## 验收（strict clean，32 卡均值，µs）

| BS | 算子 | clean | stages | 目标 | 余量 | 判定 | vs R60 | vs R58 |
|---:|---|---:|---:|---:|---:|:---:|---:|---:|
| 1 | Dispatch | 32.1859 | 34.6668 | 31.462 | +0.7239 | fail | -0.3479 | -0.0859 |
| 1 | Combine | 34.1298 | 40.5430 | 30.324 | +3.8058 | fail | +0.8075 | +0.7995 |
| 32 | Dispatch | 39.6805 | 42.3749 | 36.417 | +3.2635 | fail | +0.3933 | -0.0644 |
| 32 | Combine | 44.1775 | 51.2493 | 39.341 | +4.8365 | fail | -1.6527 | +1.0478 |
| 512 | Dispatch | 172.9938 | 181.8944 | 203.713 | -30.7192 | pass | +0.4602 | +0.3447 |
| 512 | Combine | 194.1596 | 207.8336 | 200.000 | -5.8404 | pass | +0.2578 | +0.8796 |

- 验收 2/6（BS512 D/C 过线）；D+C 真实串联：BS1 66.3156（+4.5296）、BS32 83.8580（+8.1000）、BS512 367.1534（-36.5596）。
- 正确性与证据：3/3 BS `correctness=passed`、`operator_status.dispatch/combine=passed`、`combine_input=dispatch`、`waits_verified=10/10`、`profiled_replay=0`；384/384 `clock_alignment.json` 通过、384/384 `cache.json mode=full`、384/384 `replay_00.json`、192/192 `stages_00.json` 合法；960 项四来源 fold 核对通过；`checks_r61.txt` 130/130 OK。

## 分阶段/诊断要点

- Dispatch：BS1 接收核 33–40 各 1 行（160/160），末核 receive 158/expand 2；BS32 接收几何 33–36 各 10 行、28–32 与 37–55 各 9 行（160/160），28–32 发布 5 组计数 160/160，末核 receive 118/expand 42（R60 116/44）；BS512 28–35 各 147 行、36–55 各 146 行（160/160），末核 stripe 103/expand 57。BS32 Count 收齐 24.5832→24.7935、tasks_built 28.8628→29.4160、rx_last_output 38.3059→38.5278、end 39.1033→39.4191；BS1 对应 24.0350→24.1682 / 27.3252→27.8159 / 30.6118→31.0746 / 31.3744→31.7461；BS512 end 178.9124，三阶段 post 14.6704/17.9084/19.8963（160/160）。
- Combine BS32 末发依赖（rank^8/QP^16 匹配 160/160）：producer 先发自己 RDMA 0/160（同法复算 R60 72/160，R58 参考 6/160），无半区输入 0、缺测 0；producer `first_relay_frame_us` 16.0458、own post 22.3274，consumer `short_half_ready` 20.0791、`short_owner_ready` 20.2957。
- Combine BS32 半区小计最晚提交（每卡次 max `half_sent0` 均值）R61 16.6171（R60 21.7184，R58 15.94）；`short_owner_held_us` 仅 BS32 触发 7 核次（rank8 core20/iter5、core1/iter7–9；rank26 core14/iter6、core16/iter6&9），held→`half_sent0` 均值 3.1844/中位 2.9660，held→`first_wqe` 均值 7.9300/中位 7.1220；relay/direct member post 仅 Scatter 角色出现（BS32 3815/3810 行）。
- Combine BS1 活跃单行生产核 1–8 各 1 行（160/160）；core0 `first_wqe/last_wqe/subtotal_post0` 18.2300/18.2385/18.8961，半区核 `half_sent0` 12.0384（n=315，5 卡次缺测单列），final 核 `output_done` 32.8175；`short_polls` 卡次均值 5.9625（56 核和）。
- Combine BS512：每 QP≤16 行、clipped 0；四分位供数 63.8571/90.4680/111.5700 单调；prepare/issue 2.5128/1.0987、codec_stall 0.7938、model_idle 11.8908；packed_returns 81790、raw_members 0；末发 137.3528/末收 137.4323/output_done 197.2448/clean 194.1596（vs R60 末发 -4.0720，output +2.4723）。
- 跨机匹配 rank^16：BS1/32/512 = 160/5115/5120 全部匹配，unmatched 0，clock_incomparable 0，clipped 0。
- 末发/配对末收/最后输出/clean（R60→R61）：BS32 27.4623→23.9102 / 27.5873→24.0400 / 44.7617→43.0793 / 45.8302→44.1775；BS1 19.0487→18.2483 / 19.4153→18.6398 / 33.7543→32.8175 / 33.3223→34.1298；BS512 141.4249→137.3528 / 141.5124→137.4323 / 194.7725→197.2448 / 193.9018→194.1596。
- 结果归档：报告与全部数据在 `agent1/ep32-relay-first-r61-results` 分支上述归档路径（含 SHA256SUMS、脱敏日志与节点脚本、environment.json、checks/analysis、evidence_ranks.tar.gz）；日志/脚本已脱敏，无内网地址/token/个人路径。
- 备注：外部 ep32-grid 释放锁后，排队的 PR117 任务随即拿锁运行；本任务未干扰。
