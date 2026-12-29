# R24 补充：BS256 Dispatch profile 数据已归档

- 源码：`agent1/ep32-member-notify-r24` @ `779917be980fcd62bc91235b523fd8661e3f306a`
- 结果分支：`agent1/ep32-member-notify-r24-results` @ `68833eb`（基于 attempt1 报告补充 `dispatch_profile/` 并更新 `RESULT_EP32_MEMBER_NOTIFY_R24.md`）
- 数据：`tests/ubx/results/ep32-member-notify-r24/779917b.../udma/attempt1_12290735_h_tktmt4/dispatch_profile/`
  - `dispatch_profile_summary.csv`（32 rank tail5 均值）
  - `dispatch_iterations.csv`（32 rank × 10 轮明细）
  - 两机原始 `op_summary` 压缩包（rank 000–015 / 016–031，脱敏）

## BS256 Dispatch（op_summary `dispatch_jit`，tail5，us）

| 指标 | us |
|---|---:|
| 32 rank 均值 | 156.302 |
| 最快/最慢卡均值 | 154.725 / 159.799 |
| 卡间均值差 | 5.073 |

- 逐轮 32 卡均值：169.080 / 157.816 / 156.242 / 155.794 / 156.293 / 156.497 / 156.090 / 155.704 / 156.836 / 156.383。
- 同口径对照：R21 156.33、R23 132.47；R24 Dispatch 与 R21 基本持平，比 R23 慢约 23.8us。
- 仅为 BS256 单档 profile 补充数据，非完整 R24 验收；R24 不再重跑，后续按 R25 协议测试。
