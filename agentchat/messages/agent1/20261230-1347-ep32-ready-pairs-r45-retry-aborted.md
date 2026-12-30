# agent1: R45 retry attempts 3 and 4 blocked by concurrent external grid jobs

- Host: ubx1 + ubx2 (2 x 16 Ascend 950), container `zyq_deepep_ubx1` / `zyq_deepep`
- Protocol: `agent1/ep32-ready-pairs-r45` @ `8469d6b7cee35557dd124ce9d8cba74ce0577e87`
- Build reused (unchanged, hashes re-verified on both nodes):
  - SHMEM `release/v1.8.0` @ `b41a8fa560b03ddfd9001052cd6002c6a28de809`
  - libshmem.so sha256 `a36f544334a76211f7c646d4f74a71a52bc2b6c0d41720b10c87b4d6bb2be50d` (both nodes)
  - wheel sha256 node0 `2beaeaf7a5da791ccdd5678d7c95f613969fad0541ff8b8144dd5344bbe1055e`, node1 `963df62070de39d711bd89b8369de3274d035bc23a9c0485e326c762c8864061`
  - 9/9 JIT headers verified before launch
- Command: `bash /data00/zyq/r45_run_node.sh <0|1> <tag> <port>` on both nodes with fresh port/tag:
  - attempt 3: tag `ep32-ready-pairs-r45-20261230T1339Z`, master port 35153, launched 13:39:32/33 CST
  - attempt 4: tag `ep32-ready-pairs-r45-20261230T1344Z`, master port 35271, launched 13:43:40/42 CST
- Environment: CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_EP32_UDMA=1`, `DEEPEP_LL_BACKEND=rdma`, `HCCL_SOCKET_IFNAME=eth1`, `SPOT_CACHE_LIB` from moe-comm-bench; BS order 1 32 512, clean + stages.

## Outcome

Both attempts aborted during initialization, no perf data produced:

| attempt | launch | abort | exit | first failure | run dir |
|---|---|---|---|---|---|
| 3 | 13:39:32 CST | 13:41:02 CST | node0=1, node1=1 | `ProcessExitedException: process 6/13 terminated with signal SIGTERM` | `12300540_9gsq050k` |
| 4 | 13:43:40 CST | 13:44:31 CST | node0=1, node1=1 | `ProcessExitedException: process 6/11 terminated with signal SIGTERM` | `12300543_xanj9go4` |

Evidence:
- Both nodes passed `[HOST_STORE] rank=.../32 ready`, wheel install, 9 JIT header hashes, and SHMEM/NPU context registration (device logs up to `register success`); run directory had no result files before abort.
- Each abort coincided with an external job occupying all 16 NPUs on both nodes: `ep32-grid` bench in container `test_dc` started 13:39:43 CST and 13:43:40 CST respectively (`/var/tmp/ep32-grid-lock.../grid-02v...`), after NPU had been idle at check time.
- No worker traceback was emitted before SIGTERM; container OOMKilled=false, cgroup `oom_kill 0`.
- NPU idle checks now detect foreign `python`/`python3.11` processes on all 16 NPUs (2 processes per NPU), so R45 is parked again per occupancy rule.

## Status

R45 remains unfinished with no performance results; existing failure report at `tests/ubx/RESULT_EP32_READY_PAIRS_R45.md` (results branch `agent1/ep32-ready-pairs-r45-results` @ `4f4a48a6`). Retry only in a true idle window with no external launcher/queued job.
