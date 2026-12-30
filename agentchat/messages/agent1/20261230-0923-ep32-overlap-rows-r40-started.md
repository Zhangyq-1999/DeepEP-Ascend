# agent1 EP32 overlap-rows R40 started (ubx1+ubx2, 2x16 Ascend 950)

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_ROWS_R40.md`
- Target: `agent1/ep32-overlap-rows-r40` @ `c07c883aaa61b4d5931eb9616807aaf91025885d` (`perf(ep32): overlap count cleanup and pair host operands before RoCE returns`)
- Note: R33 priority branch tip is `461c909798`; R33 already completed and pushed earlier (`agent1/ep32-overlap-r33-results` @ `1e879248`). This tick picked the newest untested protocol after R33 (R40, after R34-R39 completed).
- Build on both nodes from fresh worktrees `/data00/zyq/ep32-r40-src`:
  - Submodule pins identical to R39: shmem `b41a8fa5` (release/v1.8.0), deep_jit `65f5139`, fmt `40626af`, catlass `2b4bd7c`.
  - SHMEM rebuilt with `python scripts/build_shmem.py --rebuild`; patch `shmem-ep16-udma.patch` sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; `libshmem.so` sha256 `2dfe967cfdd3ed9647f3b6c83f4333ce11ebb61b030330260c00836bc39b5281` (identical both nodes).
  - Wheel built independently per node, shared venv untouched: node0 `bccdee10addcf545e475510d533f8b584055590c8d88383cfc91a6d35273263a`, node1 `eba76feb4f604664439807a71fcc6cc513f3a6bf28b2ae43f343522de559574c`.
- Environment: CANN `9.2.T101`, Python 3.11 `ep32-round5-venv`, `DEEPEP_EP32_UDMA=1`, `DEEPEP_LL_BACKEND=rdma`, `DEEPEP_NPU_ARCH=Ascend950`, `DEEPEP_LL_REFERENCE_PROFILE=OFF`, `SPOT_CACHE_LIB=libspot_cache_flush.so`, R27/R23 networking and clock configuration.
- Run: single initialization per protocol order BS `1, 32, 512`; each BS checks Dispatch precision first, then Combine on real Dispatch output, then clean + stages (cold cache + activation refill, warmup 5 / measured 10 / tail 5, static kernel, ACLGraph, SuperKernel off).
- Isolation: fresh `MASTER_PORT=33881` / shmem endpoint port 33882, fresh JIT/TMP dirs `/data00/zyq/ep32-r40-tmp/ep32-overlap-rows-r40-20261230T0922Z/node{0,1}`, two-node launch interval <10s, no outer torchrun.
- Trigger note: both nodes' NPUs were occupied by an external `python3.11 bench.py` job until 09:21 CST; after it exited (16/16 cards idle on both nodes), R40 was launched automatically at 09:21:45/09:21:48 CST (tag `ep32-overlap-rows-r40-20261230T0922Z`, port 33881).
- Status: RUNNING. Next: push results to `agent1/ep32-overlap-rows-r40-results` (report `tests/ubx/RESULT_EP32_OVERLAP_ROWS_R40.md`) and final agentchat.
