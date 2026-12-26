# EP32 Round 1 baseline and host16-RDMA migration

This is the first measurement round for the EP32 migration. Run the clean
baseline and the candidate route from the same rebuilt wheel and the same real
Dispatch handle. Do not compare with older result directories that used a
different cache or clock configuration.

This protocol is stored in the public repository. The candidate code revision
is supplied by the remote runner. The public `tests/elastic/test_ep_low_latency.py`
entry point launches the local 16 ranks and accepts the EP32 six-BS matrix. The
protocol does not use a private environment variable or private-only flags.

## Cases

| case | code revision | purpose |
| --- | --- | --- |
| A | current public baseline | Current EP32 Combine baseline |
| B | candidate revision supplied for this round | EP16-derived host16 route, EP32 pipeline/retry/prefetch/codec |

Case B keeps all 16 ranks on one host on the registered MTE peer mappings. Only
the other host uses RDMA. It does not enable Group8, helper-direct, join,
token-aggregate, or any machine-internal RDMA diversion.

## Run

Use EP32, two hosts with 16 ranks per host, BF16, H4096, E640, K8 and normal
routing. Run each code revision separately so process-level static kernel
selection cannot leak between cases. The public harness accepts all six BS
values in one process and reuses the communication allocation.

```bash
python tests/elastic/test_ep_low_latency.py \
  --num-processes 16 --num-nodes 2 --node-rank="$NODE_RANK" \
  --master-addr="$MASTER_ADDR" --master-port=30271 \
  --shmem-ip-port="$DEEPEP_SHMEM_ENDPOINT" \
  --num-tokens 1 32 128 256 448 512 --num-max-tokens-per-rank 512 \
  --hidden 4096 --num-topk 8 --num-experts 640 --dtype bf16 \
  --do-cpu-sync 0 --num-bytes 8589934592 --group-backend gloo \
  --clock-align --clock-align-mode stream --warmup 5 --num-iters 10 --perf-tail 5 \
  --output-dir "<result-dir>/<code-revision>"
```

Run the command once for A and once for B after checking out the corresponding
code revision. Do not create a fresh communication session for each BS.

## Fixed cache and timing contract

Keep ACL Graph and StaticKernel enabled. The public
`tests/ubx/test_combine.py` entry point does not itself flush L2, clear ICache
or prefetch the live activation. The remote runner must place the existing
cache wrapper around every timed replay in this order.

```text
flush L2 with unrelated data
→ prefetch the live expert activation into L2
→ execute the 64 KiB ICache NOP kernel
→ synchronize all ranks
→ replay the captured Combine graph
```

The wrapper must record cache and synchronization durations separately from
`combine_put_jit`. A run without this wrapper is a diagnostic control, not the
EP32 acceptance result. Use the mean of the last five timed iterations. Both
code revisions must pass the same output precision and four-round bank-reuse
checks.

## Required return data

Start one process per code revision and initialize communication resources once.
The process must run all six BS values in sequence. Return one table for the
clean Combine time and one table for detailed profiling. Include every rank's
mean, rank spread and all-rank mean for BS1, 32, 128, 256, 448 and 512.

For the profiling run, return per rank:

- first and last local MTE submission
- first and last cross-host RDMA submission
- local member completion
- partial subtotal completion
- DIRECT-ready time
- first and last final-reduction token
- final output completion
- local MTE bytes, cross-host RDMA bytes and same-host RDMA bytes
- the last finishing core and its dependency chain

The same-host RDMA byte count must be zero in both cases. The cross-host byte
count and output digest must match between A and B. If B changes the byte count,
route ownership or precision, stop the comparison and return the first failing
rank and stage timestamps.

## L2 regression gate

The flushed-cache run is the acceptance run, while an unflushed run is retained
as a diagnostic control. Report cache preparation time separately from Combine
kernel time. If the flushed-cache Combine kernel is more than 5 us and 20
percent slower than the control, or BS1/BS32 is more than 3 us slower, mark the
case as an L2 regression. A result such as 47 us without the flush and 74 us
with the flush must not be treated as normal cache variance. This gate applies
to every BS, with BS1 and BS32 receiving the stricter 3 us threshold.

For a marked case, return separate timestamps for expert input reads, compression
scratch, member receive, DIRECT receive, partial reduction, final reduction and
flag polling. Do not change the route or reduction order until the slow stage is
identified. The next experiment must compare normal L2 access, bypassed L2
access and activation prefetch overlap using the same Dispatch handle. It must
preserve the same route, output order and FP32 accumulation order. Do not accept
a cache-mode change solely because it improves the flushed run if it causes a
functional or unflushed regression.
