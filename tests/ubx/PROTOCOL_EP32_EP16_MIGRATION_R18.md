# EP32 latest EP16 migration R18

## Code and result locations

- Code branch: `agent1/ep32-ep16-full-migrate-r18`
- Result branch: `agent1/ep32-ep16-full-migrate-r18-results`
- Protocol report: `tests/ubx/RESULT_EP32_EP16_MIGRATION_R18.md`
- Raw result directory: `tests/ubx/results/ep32-ep16-migration-r18/`
- Audit: `tests/ubx/EP32_EP16_MIGRATION_AUDIT_R18.md`

## Code under test

This round ports the latest EP16 reduction and transport cleanup into the EP32 generic direct-triple path.

- Partial and final reduction use a two-row register-resident FP32 accumulation for H divisible by 64.
- The add order is `(sum + rowA * weightA) + rowB * weightB`.
- One-lane and non-64-aligned hidden sizes use the retained scalar/vector fallback.
- The generic EP32 partial and same-card relay sends use public transport submission. The internal WQE builder is removed from this path.
- EP32 world32 remains direct triple and keeps cross-host RDMA separate from intra-host FM/Clos.

The EP16 fixed codec, fixed wave mailbox and intra-host RDMA diversion are not enabled in this round because EP32 has a different rank and handle layout. They require a separate device-validated wire contract.

## Build and cache requirements

- Clean build both nodes from this branch.
- Remove `EP_JIT_CACHE_DIR`, `DJ_JIT_CACHE_DIR` and temporary JIT directories.
- Record wheel, `_C.so`, `libdeepep_kernels.so`, `libshmem.so`, changed header hashes and Dispatch/Combine JIT hashes.
- Confirm no generic EP32 JIT source includes `aclshmemi_*` or `combine_wqe_prepare.h`.

## Test matrix

EP32 is two nodes with 16 ranks each, H4096, E640, K8, BF16 Combine, Shared Smooth INT8 Dispatch, RDMA backend, normal balanced routing.

Use one initialization for the sequence BS `1, 32, 128, 256, 448, 512`.

- L2 flush with unrelated data, then prefetch only valid expert activations
- 64 KiB NOP ICache flush
- stream clock alignment before each measured invocation
- StaticKernel on, SuperKernel off, ACL Graph on
- warmup 5, 10 measured iterations, report the tail 5 mean across all ranks
- `do_cpu_sync=0`, no host D2H, HCCL, Gloo or extra barrier

Run BS1 first as a correctness gate. Continue the remaining BS only after BS1 passes JIT, check, precision and multi-rank completion.

## Required correctness

- Direct triple identity remains `[source_rank, source_token, topk_slot]`.
- Dispatch and Combine precision matches the reference.
- Empty routes, mask routes, duplicate TopK, full capacity, unequal BS and repeated SQ/receive-buffer wrap are covered.
- The FP32 accumulation order is deterministic and matches the previous path.
- Public transport sends do not overwrite a staging slot before its completion retirement.

## Required results

For every BS return clean latency, fastest/slowest rank and spread, plus stage profile for:

- first/last FM, Clos and cross-host RDMA submission and arrival
- member partial reduction start/end
- subtotal return and DIRECT arrival
- final source-token aggregation end
- first/last WQE, DB, quiet and SQ reuse
- actual bytes and effective bandwidth computed from first submission to last observed arrival
- L2 flush, activation prefetch, ICache flush and clock alignment time separately
- JIT hashes and all correctness logs

If any compile, precision, device error or deadlock occurs, stop at the first failing BS and return the compiler line, rank progress and JIT cache evidence.
