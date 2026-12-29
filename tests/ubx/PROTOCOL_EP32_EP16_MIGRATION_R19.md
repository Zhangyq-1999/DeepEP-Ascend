# EP32 latest EP16 migration R19

> Current handoff on this branch: [Round 20](PROTOCOL_EP32_EP16_MIGRATION_R20.md). The following describes R19 only.

## Code and result locations

- Code branch: `agent1/ep32-ep16-full-migrate-r19`
- Result branch: `agent1/ep32-ep16-full-migrate-r19-results`
- Result report: `tests/ubx/RESULT_EP32_EP16_MIGRATION_R19.md`
- Raw result directory: `tests/ubx/results/ep32-ep16-migration-r19/`
- Audit: `tests/ubx/EP32_EP16_MIGRATION_AUDIT_R19.md`

## Changes under test

- R18 paired register-resident FP32 reduction for partial and final aggregation.
- Public partial/relay transport submission with the private WQE builder removed.
- RDMA return staging increased to 512 KiB per physical QP.
- Return batch retirement happens at the tail. A Quiet is issued only before a stage slot must be reused or at final flush.
- EP32 intra-host traffic remains FM/Clos. Cross-host return uses the existing same-card relay and one writer per physical QP.
- Relay done markers cover sender and partial-reducer producers. Final-only receiver cores do not participate in the relay completion scan.
- Dispatch retains the existing EP16-derived two-stage Smooth INT8 quantize/pack pipeline and Group8 `rank ^ 16` cross-host relay. No intra-host RDMA diversion is enabled.
- Group8 Dispatch first quantizes and packs the local cross-host token slice into symmetric GM, then submits one RDMA payload per token. Each payload carries a compact expert/q/topk route list. The paired card expands that list into destination rows. Same-host routes remain separate FM/Clos tasks.

The EP16 fixed codec, fixed wave mailbox and short-row wire coalescing remain separate experiments because EP32 uses world32 direct triples and a different fixed packet layout.

## Build and cache

- Clean build both nodes from this branch.
- Remove `EP_JIT_CACHE_DIR`, `DJ_JIT_CACHE_DIR` and temporary JIT directories.
- Record source hashes, wheel, `_C.so`, `libdeepep_kernels.so`, `libshmem.so`, Dispatch/Combine JIT hashes and the RDMA stage size seen by the runtime.
- Confirm no generic EP32 Combine source includes `aclshmemi_*` or `combine_wqe_prepare.h`.

## Test matrix

EP32, two nodes with 16 ranks each, H4096, E640, K8, Shared Smooth INT8 Dispatch, BF16 Combine, RDMA backend, normal balanced routing.

Use one initialization and run BS `1, 32, 128, 256, 448, 512` in one sequence.

- flush L2 with unrelated data, then prefetch valid expert activation
- clear ICache with a 64 KiB NOP task
- align rank clocks with stream clock alignment
- StaticKernel on, SuperKernel off, ACL Graph on
- warmup 5, 10 measured iterations, tail 5 mean across all ranks
- `do_cpu_sync=0`, no H2D/D2H, HCCL, Gloo or extra barrier

Run BS1 first as the gate. Continue the remaining BS only after JIT, correctness, precision and continuous replay pass.

## Required profiling

Return clean and stage profile for every BS.

- first and last FM, Clos and cross-host RDMA WQE submission and arrival
- per-QP WQE count, first/last DB, Quiet start/end and maximum live stage slots
- relay producer count, marker publication count and relay wait completion
- member partial reduction start/end
- subtotal return, DIRECT arrival and final source-token aggregation end
- actual bytes and effective bandwidth from first submission to last observed arrival
- cross-host relay payload count versus expanded expert-row count, token dedup ratio and destination expansion count
- time from first token quantization to first RDMA submission, and time from last quantization to last RDMA submission
- fastest/slowest rank and spread
- L2 flush, activation prefetch, ICache flush and clock alignment time separately
- precision, empty route, mask, duplicate TopK, full capacity, unequal BS and repeated SQ/receive-buffer wrap

If BS1 fails at compile, precision, device or replay stage, stop and return the first compiler line, rank progress, JIT evidence and stage/QP state.
