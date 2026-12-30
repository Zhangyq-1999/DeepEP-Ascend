# R55 EP32 Token Wave 结果（agent1）

- 协议：`agent1/ep32-token-wave-r55` @ `66497571995628c6bc57a79ebaeeb40f94479400`
- 结果分支：`agent1/ep32-token-wave-r55-results` @ `08d7624e05e14727febe37044eb933d1b93eae84`
- 报告：`tests/ubx/RESULT_EP32_TOKEN_WAVE_R55.md`
- 归档：`tests/ubx/results/ep32-token-wave-r55/66497571995628c6bc57a79ebaeeb40f94479400/udma/ep32-token-wave-r55-20261230T1340Z/`（run_id `12301340_i_h_4a88`，SHA256SUMS 137 项全 OK，`evidence_ranks.tar.gz` 含 32 卡 `loaded_rank_*.json` 与三档完整证据）
- 环境：ubx1+ubx2（2×16 Ascend 950，EP32），CANN `/usr/local/Ascend/cann-9.2.T101`，venv `/data00/zyq/ep32-round5-venv`，`DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`，`MASTER_PORT=48921`，shmem `b41a8fa560b03ddfd9001052cd6002c6a28de809`（libshmem sha256 `a28631fe…` 32 卡一致），wheel node0 `6fe3f8eb…` / node1 `a4d0613f…`
- 命令：`bash tests/ubx/run_ep32_r20.sh --plan 1 32 512` 后 `bash tests/ubx/run_ep32_r20.sh 1 32 512`（H=4096 E=640 topk=8 cap=512 seed=0 B=1,32,512，clean+stages，后 5 轮 selected）
- 设备锁：`/data01/tiger/ep32.device.lock` 两机同时持有排他 flock（node0 inode `66309:173015098`，node1 `66307:159913091`）；node1 21:38:04 / node0 21:38:23 拿锁（等待外部 ep32-grid 任务结束），21:39:51 两机启动（间隔 <1s），21:50:25/26 两节点退出码 0，21:50:59/21:51:00 释放；启动前两机 16/16 NPU 空闲；inode 未变，未 kill/干扰外部任务

## 性能（均值 µs，目标为严格小于）

| BS | Dispatch | 目标 | 余量 | Combine | 目标 | 余量 | 达标 |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 32.8815 | 31.462 | +1.4195 | 34.3134 | 30.324 | +3.9894 | 0/2 |
| 32 | 42.9366 | 36.417 | +6.5196 | 43.9146 | 39.341 | +4.5736 | 0/2 |
| 512 | 172.1641 | 203.713 | −31.5489 | 193.5074 | 200.000 | −6.4926 | **2/2** |

- **合计 2/6 目标命中**：BS512 Dispatch、BS512 Combine 达标；BS512 Combine 193.5074 µs 首次低于 200 µs 目标。
- 相对 R54（直接对照）：BS512 Combine −7.7516、BS512 Dispatch −0.3243、BS32 Dispatch −0.1791；BS1 Dispatch +0.2195、BS1 Combine +0.3052、BS32 Combine +0.5128。
- 相对 R52 参考版 / R52 七项版：BS1 Combine −3.3914 / −11.5833；BS32 Combine +0.1114 / −14.3019；BS512 Combine −52.9872 / −61.7592；BS512 Dispatch +0.1741 / −0.2932。
- 与 R53 首轮对比：Combine BS1 +0.0666、BS32 −0.4458、BS512 从超时恢复并达标。
- 后五轮（5–9）BS512 Combine：193.839 / 193.855 / 193.710 / 193.287 / 192.846 µs；Dispatch：171.609 / 171.980 / 172.222 / 173.037 / 171.972 µs。

## R55 逐项证据

- 正确性/覆盖：3/3 case passed（errors 空，combine_input=dispatch）；192 stages、384 cache（full/l2_fill_flush/cmo_prefetch）、384 clock（ready/records_complete/56 cores）、384 replay、960 waits_verified、32 loaded_rank（9 头文件 32 卡一致且等于 comparison `ep32_headers`）；`checks_r55.txt` **149/149 OK**；960 行 tail `explicit_roce_quiets=0`；`partial_spills=0`（480/480）。
- Dispatch BS32 短条带提前转发：tail 每卡轮提前行 2–14（均值 8.3125，分布 2/4/6/8/10/12/14 = 5/10/37/34/54/17/3），lane 1–7（均值 4.1563），rows=2×lanes 160/160；核心级 8–15 核 1280 核轮中 665 提前（51.95%，各 2 行）/615 未提前，与 tail 求和一致；提前核 seen 26.3463 / issue 27.7216 / paired arrive 27.7678 / direct end 33.8447 / end 38.3237，未提前核 paired arrive 26.1351 / direct end 31.2660 / end 37.2302；tail prefix first/last 24.4617 / 29.4984（26.802–31.469）。BS1/BS512 prefix 全 0。
- Dispatch 尾部：BS32 最后观测 41.1413 µs（R54 41.2601，−0.1188），`rx_last_ready=40.4500`、`receive_buffers_ready=28.4328`、poll 6.7609、consume 5.5717；52–55 核成为最晚核 7/7/4/6（最常 48 核 14、49 核 11、47 核 10）；提前转发只解决前半段，尾部仍是后半段读取/接收消费。BS1 最后观测 30.9766（R54 31.7796，−0.8030），目录最迟 18.7389、prefix ready 26.5165；BS512 最后观测 164.3693（R54 165.1518，−0.7825），phase0/1/2 14.3642/17.7370/19.7481，配对首末到 33.3251/136.1453。
- Combine BS1：56 核=55 scatter+1 remote_reduce；first local fold 8.9626（R53 8.99、R54 9.0435）、跨机首次提交 20.8951（R53 20.86、R54 20.6618）、最后回传观测 33.8194（R53 33.64、R54 33.5962）；final_last 34.5025 / output_done 34.7152 / end 35.0306；融合 2.550/4.900（0.5100）。
- Combine BS32：first/last submit 20.5060/25.3316（R53 20.92/25.87，−0.41/−0.54；R52 19.26/24.56，+1.25/+0.77；R54 +0.54/+0.25）；last_observed 42.9299；gather_member_poll_max 6.8932（R54 7.2348）；final_last 43.5845 / output_done 43.8200 / end 44.1536；融合 98.744/131.044（0.6011）。
- Combine BS512：24 scatter+32 remote_reduce；member_rows=4096（160/160，核心级求和也一致，5 轮合计 655,360）；last_return 131.1873（R54 149.7047，−18.5174；R52 169.80，−38.61）、last_observed 193.8485（R54 197.8393；R52 246.80，−52.95）；local half 最大 113.8019→178.2531；final_last 194.7791 / output_done 195.1846 / remote_ready_last 193.8485；clean spread 10.6354（R54 15.6014）；融合 2096.438/1057.875（0.7985）。
- BS512 最忙核（全 56 核，按 end）：end 198.6881、push_end 155.1378、remote_member_last_submit 76.9307、local_member_first_submit 77.8157、local_half_end 174.5827、final_last_token 194.5302；分布 core31(remote_reduce) 26、core55(scatter) 21、core52(scatter) 15、core43 12、core38 12。scatter 最忙核 end 198.2322 / local_half_end 177.7984 / final_last 193.8069；remote_reduce 最忙核 end 193.1326 / final_last 190.8749。
- Token wave：合并远端 QP 的 first/rows25/rows50/rows75/last_post = 29.4074/62.3259/87.5289/106.7760/131.0817 µs（R54 26.3856/81.4566/104.2068/121.6654/149.6082；25/50/75/末笔分别提前 19.13/16.68/14.89/18.53 µs）；按机内 rank 0–3/4–7/8–11/12–15 四组 25% 行提交均值 62.3175/61.6212/62.6200/62.7450，**最大组差 1.1238 µs**（R54 5.2787；协议背景 R52 4.14/57.70）；全卡均值 62.3259（背景 113.53/99.62）。last_post→last_observed 仍 62.7668 µs。
- 供数：BS512 first/last_post 29.407/131.082、gap 3.620、payload/rows 分位 62.326/87.529/106.776、prep/codec/issue_core 1141.501/449.964/547.084、model_service 125.6294、**model_idle 10.6629**（R54 25.6637，−15.0008）、max idle 2.9276、overlap prep/issue 0.7232/9.6956。每行成本（回传行/成员行）：BS512 prep 2.2330/0.2787、issue 1.0702/0.1336、codec 0.8802/0.1099 µs；BS1 prep 2.0385/0.2548；BS32 prep 1.5472/0.1932。按首笔到末次观测粗估单卡 19.10 GB/s（32 卡 ~611.2 GB/s；未逐 QP 配对）。
- 回传：roce_posts 共 87,065 行全 rows=1，BS512 max rows/QP=16，return_wqes==single_posts==owner_rows、pair_posts=0、solo_rows=0；960/960 通过；posts_after_prefetch BS512 388.0188（max 421）≤ 上限 479.188（480），R54 为 334.125（369）。
- grid-lock 参考：保留包 `ep32-grid-ref-20261230T1525.tgz` 只有源码/profiling 元数据，无静态对象二进制；operator `3799bc68…`、package `7d841db4…`、runner `21b355e3…`、combine=pair tag `0x50413810`、dispatch=direct/stream_directory；各 BS Combine 静态对象 SHA 与 tiling key 缺失已注明，未重跑参考实验。

## 结论

R55 token wave 把 BS512 Combine 从 R54 的 201.2590 µs 降到 193.5074 µs（达标，−7.7516 µs），组间 25% 提交差从 5.28 降到 1.12 µs、模型空闲减少 15 µs；总目标命中 2/6（BS512 Dispatch + Combine）。但 BS1/BS32 未受益且 Combine 轻微回退 +0.31/+0.51 µs，BS512 剩余 62.77 µs 尾部在接收观测与最终规约而非供数。下轮建议按 BS 阈值控制 token wave，并聚焦小批量首波/尾部与 BS512 接收/最终规约尾部。
