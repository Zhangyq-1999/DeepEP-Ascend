# R55 EP32 token-wave 阶段结果（BS1，运行中）

- 协议：`agent1/ep32-token-wave-r55` @ `66497571995628c6bc57a79ebaeeb40f94479400`
- 状态：32 rank 初始化完成，BS1 已完成，BS32/BS512 运行中
- 运行：run_id `12301340_i_h_4a88`，tag `ep32-token-wave-r55-20261230T1340Z`，两机同时启动（2026-12-30 21:39:51），共享 `/data01/tiger/ep32.device.lock` 两机已持有（inode 未变）
- 构建：SHMEM `b41a8fa5`，patch `2ceea051…`，libshmem `a28631fe…`（两机一致），wheel node0 `6fe3f8eb…` / node1 `a4d0613f…`；9 份 JIT 头文件已验证
- BS1 正确性：Dispatch/Combine passed，`combine_input=dispatch`，errors 空
- BS1 性能（clean 全卡均值，后五轮）：Dispatch **32.8815 µs**（目标 <31.462，差 +1.4195；R54 32.6620，Δ +0.2195），Combine **34.3134 µs**（目标 <30.324，差 +3.9894；R54 34.0082，Δ +0.3052），BS1 两项未达标
- BS32/BS512 完成后将在结果分支 `agent1/ep32-token-wave-r55-results` 发布完整报告与归档
