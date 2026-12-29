# EP32 overlap R33 fixed run result

- Run ID: `ep32-overlap-r33-fixed-20261229T1523Z`
- Source branch: `agent1/ep32-overlap-r33`
- Source revision marker: `860130976fee9058b10a252c609f15faf5d47c38`
- Shape order: `BS=1,32,512`
- Hardware: two nodes, 16 ranks per node, H=4096, E=640, top-k=8, bf16, RDMA backend
- Containers: `zyq_deepep_ubx1`, `zyq_deepep`
- Result: **invalid for performance**

## Failure

Both nodes reached the first BS1 dispatch correctness check and failed in `EP32 fold` before any performance iteration. The first observed mismatch on ranks 0 through 31 had the same form:

```text
words=[0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
expected=[1023410176, 1031798784, 1035993088, 1040187392, 1042284544, 1044381696, 1046478848, 1048576000, <rank-specific>, <rank-specific>]
```

The test raised:

```text
AssertionError: LL ST correctness failed
```

The failure occurred in `tests/elastic/test_ep_low_latency.py`, `agree_check(check_dispatch_batch, args, rank)`, before BS32 or BS512. No latency, bandwidth, dispatch-tail, combine-tail, or RoCE supply result from this run is valid.

## Artifacts

The run produced `cases.json` and `loaded_rank_000.json` through `loaded_rank_031.json` under:

```text
/data00/zyq/ep32-r33-fixed-results/ep32-overlap-r33-fixed-20261229T1523Z/
```

The full per-node logs were retained as:

```text
/tmp/ep32-overlap-r33-fixed-20261229T1523Z.log
```

The run was stopped after the correctness failure. Device locks and R33 wrappers were cleaned. A host watchdog is running on both nodes and only removes `/data02/zll-ubx-ep32-20261229/src/night_replay.py` jobs. It does not target R33 or unrelated Python jobs.

## Interpretation

This run does not demonstrate that the 8601309 changes are correct. The all-zero fold payload indicates the dispatch/fold data path did not populate the expected source rows. Further debugging must inspect the first fold header and the producer-to-consumer visibility path before collecting performance data.
