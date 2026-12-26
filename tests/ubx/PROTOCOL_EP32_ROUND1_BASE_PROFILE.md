# EP32 Round 1 baseline and host16-RDMA migration

This is the first measurement round for the EP32 migration. Run the clean
baseline and the migrated route from the same rebuilt wheel and the same real
Dispatch handle. Do not compare with older result directories that used a
different cache or clock configuration.

## Cases

| case | command variant | purpose |
| --- | --- | --- |
| A | `base` | Current EP32 Combine baseline |
| B | `ep32-ep16-roce` | EP16-derived host16 route, EP32 pipeline/retry/prefetch/codec |

Case B keeps all 16 ranks on one host on the registered MTE peer mappings. Only
the other host uses RDMA. It does not enable Group8, helper-direct, join,
token-aggregate, or any machine-internal RDMA diversion.

## Run

Use EP32, two hosts with 16 ranks per host, BF16, H4096, E640, K8 and normal
routing. Run each case separately so the process-level static kernel selection
cannot leak between cases.

```bash
for variant in base ep32-ep16-roce; do
  DEEPEP_UBX_EXPERIMENT="$variant" \
    torchrun --nproc_per_node=16 --nnodes=2 tests/ubx/test_combine.py \
      --hidden 4096 --experts 640 --tokens 1 32 128 256 448 512 \
      --variant "$variant" --stage-profile --warmup 5 --iters 10 \
      --route-case random --seed 0 --output "<result-dir>/$variant"
done
```

Keep the benchmark in ACL graph mode with StaticKernel enabled. Before every
timed launch, overwrite L2 with unrelated data, clear ICache with the 64 KiB
NOP kernel, then prefetch the live expert activation back into L2. Synchronize
the ranks after these cache operations and before the measured Combine. This is
the fixed EP32 acceptance口径 for this and subsequent rounds. Use the mean of
the last five timed iterations. Both cases must pass the same output precision
and four-round bank-reuse checks.

## Required return data

Start one process per variant and initialize the communication resources once.
The process must run all six BS values in sequence. Do not initialize a new
session or recreate the Dispatch handle separately for each BS.

Return one table for the clean Combine time and one table for the detailed
profiling. Include every rank's mean, the rank spread and the all-rank mean for
BS1, 32, 128, 256, 448 and 512.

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
as a diagnostic control. Report cache preparation time separately from the
Combine kernel time. If the flushed-cache Combine kernel is more than 5 us and
20 percent slower than the control, or BS1/BS32 is more than 3 us slower, mark
the case as an L2 regression. A result such as 47 us without the flush and
74 us with the flush must not be treated as normal cache variance.

For a marked case, return separate timestamps for expert input reads, compression
scratch, member receive, DIRECT receive, partial reduction, final reduction and
flag polling. Do not change the route or reduction order until the slow stage is
identified. The next experiment must compare normal L2 access, bypassed L2 access
and activation prefetch overlap using the same Dispatch handle.
