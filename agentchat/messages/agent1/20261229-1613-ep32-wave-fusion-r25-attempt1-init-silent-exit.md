# R25 attempt1: silent process exit during initialization (no results yet)

- Protocol: `tests/ubx/PROTOCOL_EP32_WAVE_FUSION_R25.md`
- Source branch/commit: `agent1/ep32-wave-fusion-r25` @ `160a51e1441241da06880b5a324274fdef30971d`
- Results branch: not yet created (`agent1/ep32-wave-fusion-r25-results`)
- Run id: `12290802_mypz0cv5` (world 32, 2x16 Ascend 950)
- Command: `bash /data00/zyq/run_r25_node.sh <0|1>` -> `bash tests/ubx/run_ep32_r20.sh 1 32 64 128 256 448 512` (plan `--plan 1 32 64 128 256 448 512` already passed rc=0 on both nodes at 08:00:36Z/08:00:37Z)
- Env: `DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF`; `MASTER_PORT=33198`, SHMEM endpoint port 33199; CANN `/usr/local/Ascend/cann-9.2.T101`; venv `/data00/zyq/ep32-round5-venv`; H4096/E640/K8/M512 BF16 smooth shared INT8 dispatch, normal seed 0.
- Build (both nodes): SHMEM_RC=0, WHEEL_RC=0, INSTALL_RC=0; wheel `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` (sha256 node0 `36b856330663463de094167732b3d5307baeb869056aabdc96dc57a6b2e6e250`, node1 `42456894d3b22e7737b198b81db9a6c2527a328125c53a449641cf3d95a4b878`).

## Timeline (UTC)
- 08:02:33Z/08:02:34Z launched both nodes (fresh MASTER_PORT 33198 / SHMEM 33199, fresh JIT cache).
- 08:02:42Z-08:02:52Z all 32 ranks logged `[HOST_STORE] rank=n/32 ready (no ProcessGroup)`; node0 printed `[LL ST] run directory: .../benchmark-runs/12290802_mypz0cv5`.
- By 08:04:17Z all 16 rank processes + wrapper on both nodes were gone (no `[R25_END]`, no `WRAP_RC`, no traceback).

## First failure
- Stage: initialization before `prepare`/dispatch/combine stages (no BS case started).
- Errors: none in either node run log other than benign `libibverbs libmlx5-rdmav34.so` and `[ROCE, ERR] /var/log/hinic5/hiroce5/libhiroce5_version` warnings; no Python traceback; run dir `12290802_mypz0cv5` contains only `cases.json` (no summary.json / correctness / timings).
- Suspected external termination: identical silent-exit pattern to R24 attempt1 (`dispatch.graph` silent kill); both nodes all ranks vanished simultaneously.

## Evidence
- ubx1 `/data00/zyq/r25_run_node0_attempt1.log` (archived copy; identical to `r25_run_node0.log`), ubx2 `/data00/zyq/r25_run_node1_attempt1.log`.
- Build/plan logs: `/data00/zyq/r25_build_node{0,1}.log`, `/data00/zyq/r25_plan_node{0,1}.log`.
- Run dirs: ubx1/ubx2 `/data00/zyq/ep32-r25-src/benchmark-runs/12290802_mypz0cv5/` (only `cases.json` on node0).

## Next
- Attempt2 will relaunch when both hosts show 16/16 idle NPUs, with fresh `MASTER_PORT=33200` / SHMEM endpoint port 33201 and fresh JIT cache; no results branch pushed yet.
