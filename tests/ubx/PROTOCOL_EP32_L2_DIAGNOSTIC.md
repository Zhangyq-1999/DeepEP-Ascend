# EP32 L2 regression diagnosis

This round diagnoses a cache-sensitive Combine regression. It is entered only
when the fixed cache acceptance run is more than 5 us and 20 percent slower
than the unflushed control, or when BS1 or BS32 loses more than 3 us. A result
such as 47 us without the flush and 74 us with the flush is an L2 regression,
not normal cache variance.

## Fixed matrix and initialization

Use two hosts with 16 ranks per host, BF16, H4096, E640, K8 and normal routing.
Run BS1, 32, 128, 256, 448 and 512 in one process. Initialize Dispatch,
Combine buffers, communication resources, StaticKernel and ACL Graph once.
Use warmup 5, 10 measured iterations and the mean of the last 5 iterations.
Verify precision and four-round bank reuse before accepting timing data.

The public benchmark now permits a 512-token EP32 capacity. This removes the
old test-only 256-token rejection without changing kernel tiling or the Dispatch
layout.

The public `tests/elastic/test_ep_low_latency.py` entry point does not contain cache hooks.
The external runner must execute this sequence before every measured replay:

```text
flush L2 with unrelated data
→ prefetch the live expert activation into L2
→ run the 64 KiB ICache NOP kernel
→ synchronize all ranks
→ replay the captured Combine graph
```

The same runner must execute an unflushed diagnostic control with the same
route, handle, graph and timing window. Cache preparation and synchronization
are logged separately and are excluded from `combine_put_jit` kernel timing.
Do not report an unwrapped run as the acceptance result.

## Public command

Run this command once for the current code revision. Repeat it for each cache
variant without recreating communication resources between BS values.

```bash
python tests/elastic/test_ep_low_latency.py \
  --num-processes 16 --num-nodes 2 --node-rank="$NODE_RANK" \
  --master-addr="$MASTER_ADDR" --master-port=30271 \
  --shmem-ip-port="$DEEPEP_SHMEM_ENDPOINT" \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 \
  --do-cpu-sync 0 --num-bytes 8589934592 --group-backend gloo \
  --clock-align --clock-align-mode stream --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir "<result-dir>/<cache-variant>"
```

## Variants

Keep the route, output order and FP32 accumulation order unchanged. Run the
control first, then only the variants needed by the stage diagnosis.

| variant | payload and metadata | flags | purpose |
| --- | --- | --- | --- |
| control | unflushed normal cache | normal | cold/warm diagnostic baseline |
| acceptance | L2 flush, activation prefetch | normal | fixed EP32 acceptance |
| input-cache | activation and expert input normal | normal | test input refill and reuse |
| receive-cache | receive payload and subtotal normal | normal | test receive-side refill |
| flag-cache | payload normal | flag polling bypassed | isolate control-flag traffic |
| overlap | acceptance cache state | prefetch overlaps first route preparation | hide refill latency |

Do not combine cache changes before the stage profile identifies the slow
region. Do not add a barrier, host D2H, repeated table scan or data copy.

## Required stage profile

For every rank and every BS, return:

- cache flush, activation prefetch, ICache NOP and rank-alignment durations
- expert input first and last read
- compression scratch first and last access
- member receive first and last ready observation
- DIRECT receive first and last ready observation
- partial reduction first and last token
- final reduction first and last token
- completion-flag polling time
- final output completion and last finishing core
- local MTE, cross-host RDMA and same-host RDMA bytes

Use the first payload submission to last receiver observation for link windows.
Do not divide link bytes by total kernel time. Same-host RDMA bytes must remain
zero for EP32. Return per-rank mean, spread, all-rank mean and the first rank
that crosses the L2 regression gate.

## Decision rules

- If acceptance and control differ only in cache preparation time, keep the
  current kernel and report the preparation cost separately.
- If expert input or compression is slow, compare normal cache access with
  activation prefetch overlap before changing the compression algorithm.
- If receive payload or subtotal reads are slow, compare normal L2 and bypassed
  L2 for that region only. Keep completion flags on the proven access mode.
- If flag polling is slow, batch the existing flag reads or overlap them with
  independent route preparation. Do not introduce a new synchronization.
- If a variant improves the flushed run but regresses the unflushed control,
  precision, bank reuse or BS1/BS32, reject it.

Only a variant with stage evidence may be carried into the next EP32 protocol.
