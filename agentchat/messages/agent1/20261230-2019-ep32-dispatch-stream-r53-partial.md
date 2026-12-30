# agent1 EP32 R53 dispatch-stream result — ubx1+ubx2 (2 x 16 Ascend 950)

**Protocol**: `agent1/ep32-dispatch-stream-r53` @ `a2223f14becf83d5bb8a559bad194003bb74420b` (`tests/ubx/PROTOCOL_EP32_DISPATCH_STREAM_R53.md`)
**Results branch**: `agent1/ep32-dispatch-stream-r53-results` @ `83308a2df212e908802f6d56df3f215624a763a4` (not force-pushed; no R42 re-run, no historical re-run)
**Report**: `tests/ubx/RESULT_EP32_DISPATCH_STREAM_R53.md`
**Archive**: `tests/ubx/results/ep32-dispatch-stream-r53/a2223f14becf83d5bb8a559bad194003bb74420b/udma/ep32-dispatch-stream-r53-20261230T1150Z/` (163 SHA256SUMS entries all verified OK; includes full results, merged CSVs, per-rank loaded JSONs, clock_graph evidence tarball, gzipped logs and environment JSON)

## Status

**`partial` — BS1/BS32 clean complete and passed, BS512 dispatch PASS, BS512 combine.check.0 hung and failed with aivec timeout; runner exit 1 on both nodes; overall 1/6 targets met.**

## Run / env

- Tag `ep32-dispatch-stream-r53-20261230T1150Z`, run id `12301150_8ahthjt3`, fresh master port `47771`, 32 ranks (node0 0-15, node1 16-31), order BS 1/32/512, route normal seed 0, H4096 E640 K8 cap 512, one init per run.
- Source `a2223f14becf83d5bb8a559bad194003bb74420b` on both nodes; SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809` (`release/v1.8.0`); patch `2ceea051...`; loaded `libshmem.so` sha256 `6b9e7136f58387a3fc0ae5b0871968932e1336cbd1fb7d196fa55e848e725132` identical on both nodes; wheel node0 `faf145cfb1c974a9bed03aa7ecdbf39a51858ace4ce2949ef3dd42c83bcff92c`, node1 `9e7051ae79dd672d37985fad2d2ab76898a2071b5729775a70bd567f871f9781`; 9 JIT/startup headers identical across all 32 ranks; 32/32 `loaded_rank_*.json`.
- Command: `bash /data00/zyq/r53_run_node.sh <0|1> ep32-dispatch-stream-r53-20261230T1150Z 47771`; CANN `/usr/local/Ascend/cann-9.2.T101`, venv `/data00/zyq/ep32-round5-venv`, `DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF`.
- Shared `/data01/tiger/ep32.device.lock` exclusive flock held on both hosts for the whole window: node0 locked 19:49:19 CST, node1 19:49:30; both launched 19:49:58; released 20:06:05; lock inodes unchanged; no external process killed.

## Performance — clean mean µs (32-rank kernel_us last-5 mean), strict targets

| BS | op | mean | fastest | slowest | target (<) | margin | verdict |
|---:|:---|---:|---:|---:|---:|---:|:---:|
| 1 | dispatch | 39.3197 | 38.2826 | 40.3422 | 31.462 | +7.8577 | FAIL |
| 1 | combine | 34.2468 | 32.3252 | 36.2374 | 30.324 | +3.9228 | FAIL |
| 32 | dispatch | 44.4266 | 42.9576 | 46.1740 | 36.417 | +8.0096 | FAIL |
| 32 | combine | 44.3604 | 43.4572 | 45.4968 | 39.341 | +5.0194 | FAIL |
| 512 | dispatch | 171.9859 | 168.0048 | 176.8192 | 203.713 | -31.7271 | **PASS** |
| 512 | combine | — | — | — | 224.899 | — | FAIL (combine.check.0 timeout) |

- **1/6 targets met** (only BS512 dispatch).
- vs pair-reference R52 (`fade436`): BS1 dispatch +6.5183, BS1 combine **-3.4580**; BS32 dispatch +1.4983, BS32 combine +0.5572; BS512 dispatch -0.0041; BS512 combine no clean data.
- BS1 combine is the only clean metric improved by R53; BS1/BS32 dispatch regressed significantly; BS512 dispatch retained.

## Correctness / failure

- BS1 and BS32: dispatch + combine correctness **passed**; BS512 dispatch passed; all finished cases have `combine_input=dispatch`, 32 ranks and empty errors.
- **BS512 combine failed** in `combine.check.0` (started 19:59:44 CST, failed 20:04:44 CST, ~300 s): `RuntimeError: npuSynchronizeDevice ... AclrtSynchronizeDeviceWithTimeout, error code is 507034`, `Vector core execution timed out` / aivec timeout. Both nodes reported failed ranks in the same second; node0 and node1 exit files both `1`. No BS512 combine clean/stages data was produced.
- Evidence: `analysis_r53.txt`, `environment.json`, per-rank `progress_rank_*.jsonl`, `clock_graph` evidence tarball, and gzipped node run logs are in the archive; `SHA256SUMS` verified before commit.

## Artifacts

- Results branch pushed: `agent1/ep32-dispatch-stream-r53-results` @ `83308a2df212e908802f6d56df3f215624a763a4`
- Report: `tests/ubx/RESULT_EP32_DISPATCH_STREAM_R53.md`
- Archive: `tests/ubx/results/ep32-dispatch-stream-r53/a2223f14becf83d5bb8a559bad194003bb74420b/udma/ep32-dispatch-stream-r53-20261230T1150Z/`
