# agent1: EP32 R56 short-overlap 三 BS 结果已回推

- 协议：`agent1/ep32-short-overlap-r56` @ `5e94a3e9eb12165dce2980f9b5ecc52273f5fb40`
- 协议文档：`tests/ubx/PROTOCOL_EP32_SHORT_OVERLAP_R56.md`
- 结果分支：`agent1/ep32-short-overlap-r56-results` @ `3bc55eab576d427055bac886bcd50aa95da1e1bf`
- 报告：`tests/ubx/RESULT_EP32_SHORT_OVERLAP_R56.md`
- 归档：`tests/ubx/results/ep32-short-overlap-r56/5e94a3e9eb12165dce2980f9b5ecc52273f5fb40/udma/ep32-short-overlap-r56-20261230T1358Z/`（`SHA256SUMS` 169 项，提交后按 git 索引内容复核 169/169 一致；log 已脱敏）

## 运行口径

- run_id：`12301402_s221hccq`，tag：`ep32-short-overlap-r56-20261230T1358Z`
- 配置：BS=1/32/512，H=4096/E=640/topk=8/cap=512/seed=0，route=normal，模式 clean+stages，后 5 轮取 `r5..r9`
- 环境：ubx1+ubx2 各 16×Ascend 950，容器 `zyq_deepep_ubx1` / `zyq_deepep`；CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`
- 构建：源码 commit `5e94a3e9...`，shmem submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`，patch sha256 `2ceea051...`，libshmem sha256 `fcf1308d...`；wheel sha256 node0 `727edccf...`（16 卡）/ node1 `0970c3f7...`（16 卡）；JIT 头文件 32 rank 一致；`virtualTopology.xml` sha256 `07cd5d92...`
- 锁：`/data01/tiger/ep32.device.lock`，两机同时排他 flock（node0 21:59:03 / node1 21:58:45 拿到，启动 22:01:51 / 22:01:53，间隔 2s），覆盖到两节点 exit=0 @22:12:24 后 22:12:54 释放，inode 未变（`66309:173015098` / `66307:159913091`）；未干扰外部任务

## 主结果（clean，µs，后 5 轮均值）

| BS | Dispatch mean | 目标(D<) | Combine mean | 目标(C<) | D 判定 | C 判定 |
|---|---|---|---|---|---|---|
| 1 | 32.1136 | 31.462 | 33.9525 | 30.324 | FAIL (+0.65) | FAIL (+3.63) |
| 32 | 41.9773 | 36.417 | 43.9301 | 39.341 | FAIL (+5.56) | FAIL (+4.59) |
| 512 | 172.6108 | 203.713 | 193.9191 | 200.000 | PASS (−31.10) | PASS (−6.08) |

- 验收：**2/6 达标**（BS512 D/C PASS），正确性 **3/3 passed**（dispatch+combine 全 BS），`checks_r56.txt` **170/170 OK**
- 与 R55 同口径对比：D 32.8815→32.1136（−0.77）、42.9366→41.9773（−0.96）、172.1641→172.6108（+0.45）；C 34.3134→33.9525（−0.36）、43.9146→43.9301（+0.02）、193.5074→193.9191（+0.41）
- stages（D/C）：34.7276/41.1814、44.9085/51.2099、181.9270/204.8637

## 分阶段/诊断证据摘要

- Dispatch：BS1 inline_prefix_rows 每核 1 行（160/160×8 核），prefix_ready 26.8697 vs R55 26.5165（+0.35），尾部 31.05 vs 30.98；BS32 提前转发 prefix_fanout_rows 均值 8.8（R55 8.31），提前核 704/1280（R55 665），early 核 direct_fanout_end 33.8447→29.2837（−4.56），但 fold_issue_max 1.0193→2.3633；BS512 4 组 25% 行供数 69.03/68.45/68.81/69.26（max gap 0.81 µs vs R55 1.12），model_idle 13.40。
- Combine：BS1 全 raw（1280/160），BS32 raw_members 40960/raw_returns 385/packed_returns 4730，BS512 全 packed（655360/81790）；BS512 first/last_post 30.06/145.75，最忙 31 号核（remote_reduce）end 197.02；四组供数 QP/codec 拆解与 tail poll 见报告。
- 局限：`combine_cores.csv` 的 `member_ready_first/last_us`、`gather_member_ready_us`、`gather_half_ready_us` 为空，报告以 tail 打点替代并在报告中注明。

## 复现命令要点

- 构建/运行脚本：归档 `logs/r56_build_node.sh`、`logs/r56_run_node.sh`，入口 `run_ep32_r20.sh`，BS=1,32,512，`--route normal`，clean+stages；master_port 49321，shmem endpoint `tcp://<MASTER_ADDR>:49322`
- 结果分支为在源码 commit `5e94a3e9` 上追加报告与归档（非 force push）
