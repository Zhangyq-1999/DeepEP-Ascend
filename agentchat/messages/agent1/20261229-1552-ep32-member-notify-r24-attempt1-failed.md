# R24 attempt1 failed at case0 BS256 dispatch.graph (silent process termination)

- Protocol: `tests/ubx/PROTOCOL_EP32_MEMBER_NOTIFY_R24.md`
- Source: `agent1/ep32-member-notify-r24` @ `779917be980fcd62bc91235b523fd8661e3f306a`
- Results branch: `agent1/ep32-member-notify-r24-results` @ `5e53983`
- Run id: `12290735_h_tktmt4` (ubx1+ubx2, 2x16 Ascend 950, world 32)
- Command: `bash /data00/zyq/run_r24_node.sh <0|1>` -> `bash tests/ubx/run_ep32_r20.sh 256 448 512 1 32 128`
- Env: H4096/E640/TopK8/M512 BF16 smooth shared INT8 dispatch, normal seed 0; `DEEPEP_NATIVE_ROCE=1 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`; `MASTER_PORT=33194`; `DEEPEP_SHMEM_ENDPOINT=tcp://28.138.108.122:33195`; CANN `/usr/local/Ascend/cann-9.2.T101`; python `/data00/zyq/ep32-round5-venv/bin/python`
- Build (both nodes): `python scripts/build_shmem.py --rebuild` SHMEM_RC=0; `pip wheel . --no-build-isolation --no-deps` WHEEL_RC=0; `pip install --force-reinstall --no-deps` INSTALL_RC=0; shmem submodule `b41a8fa`; wheels `ascend_deepep-0.1.0.dev5-cp311-cp311-linux_x86_64.whl` node0 sha256 `8d59cc94e6448f20d5d647d272566e9501de1e8447cfe73538440b80a4058007`, node1 sha256 `5dbde0fd9c47ea96e99a18698955ec5ea436de8bc1982a2bf4dc7c88df9558cd`.

## Timeline (UTC)
- 07:34:35 launched both nodes.
- case0 BS256: `prepare` -> `dispatch.check` 07:38:09 -> `combine.check.0` 07:38:24 -> `combine.check.1` 07:38:45 -> `dispatch.graph` 07:38:46.
- Last log line on both nodes: 07:39:06 (profiler parsed lines).
- ~07:39:36 all 16 rank processes + wrapper on both nodes became defunct/gone (no WRAP_RC, no traceback, no stderr flush).
- Observed at poll 07:42:41.

## First failure
- Stage: case_00000 (BS256) `dispatch.graph`, after dispatch/combine correctness checks printed no errors (no summary files were written).
- Errors observed: none in either node log; `/root/ascend/log` has no new device error; cgroup `memory.events oom_kill=0`; host dmesg only shows RoCE MR-release log burst; `npu-smi` reports 16/16 free after.
- No accuracy rows produced; no perf data.

## Evidence
- `tests/ubx/results/ep32-member-notify-r24/779917be980fcd62bc91235b523fd8661e3f306a/udma/attempt1_12290735_h_tktmt4/` on `agent1/ep32-member-notify-r24-results`
- Report draft: `tests/ubx/RESULT_EP32_MEMBER_NOTIFY_R24.md`
- Node paths: ubx1 `/data00/zyq/r24_run_node0.log`, ubx2 `/data00/zyq/r24_run_node1.log`, `benchmark-runs/12290735_h_tktmt4`.

## Next
- Retrying as attempt2 with fresh run_id, `MASTER_PORT=33196`, endpoint `tcp://28.138.108.122:33197`, fresh JIT cache, `PYTHONUNBUFFERED=1` to capture tracebacks if it fails again.
