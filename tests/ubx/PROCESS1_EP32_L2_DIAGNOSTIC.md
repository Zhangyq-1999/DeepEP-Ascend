# PROCESS1: EP32 same-card relay for Dispatch and Combine

This document is the independent PROCESS1 record for our EP32 work. It is not
an edit of the public `PROTOCOL_EP32_*` files. The public protocol1 material
(`agent1/ep32-l2-diagnostic` @ `cc15d6e298f4f3b5607da607d4ed730918dcceba` and
`agent1/ep32-round1-base-profile`) remains the external reference; the
comparison and deltas are recorded in [Differences from public protocols](#differences-from-public-protocols).

## Goal and constraints

The old EP32 Combine return path let all remote expert-owner ranks send
partial/DIRECT return packets directly to the source rank. On a two-host
16-card EP32 topology this produced many-to-many cross-host RDMA micro-bursts
(16 x 16) and triggered HNS retry/stall behavior on large batches.

PROCESS1 replaces the cross-host return with a same-card relay:

- External Python/C++ buffer API is unchanged.
- Dispatch handle format (`put1-dispatch`) and its fields are unchanged.
- `Group = 16`, world size `32`; `pair = rank ^ Group` flips the host bit and
  keeps the lower 4 bits, i.e. the same physical card number on the other host.
- Cross-host traffic is 1:1 same-card relay. In-host traffic is direct-to-target
  (all-direct); there is no 2x8 grouping or aggregation tree.
- Only the internal wiring/framing in `dispatch.hpp` and the UBX kernels is
  added; the public `tests/ubx/PROTOCOL_EP32_*` files are left untouched.

## Same-card routing

### Dispatch

1. A source rank that sends a remote dispatch packet keeps the existing packet
   layout and handle, but redirects the RDMA write to `pair = source ^ Group`
   instead of the final expert owner. The staging slot is indexed by `token`.
2. The internal relay metadata is carried in otherwise-unused wire header
   words: `header[4] = destination rank`, and `header[7]` carries the 16-bit
   relay tag plus `localExpert` and `q`.
3. After its own send stage, each sender core writes a 512-byte done tag to the
   pair. The pair's 28 sender cores wait for all `kSendCores` done tags, scan
   only `token < num_tokens`, and require all of:
   - `header[7] & 0xffff == tag`,
   - `header[0] == rank ^ Group`,
   - `header[1] == token`.
4. Matching packets are forwarded with a local MTE write to the final expert
   owner inbox offset. Public dispatch output, counts, and handle semantics
   are unchanged.

### Combine

1. `ServerDedupPartial::Send` and the DIRECT return path redirect cross-host
   return packets from `source` to `pair = source ^ Group` on the sender's
   host. The relay staging slot is `token * topK + topk`.
2. Each staging packet is followed by a 32-byte marker containing the 32-bit
   relay tag. All local ranks' cores publish completion tags after their local
   staging writes.
3. All cores (sender and receiver) wait for `Group * cores` done tags, then
   scan their paired relay buffer, load markers, and for each matching slot
   issue a 1:1 RDMA write from the paired GM staging buffer directly to the
   original source rank's result slot.
4. The source aggregate/final reduction path is unchanged, so output order,
   FP32 accumulation order, precision, and handle behavior are preserved.

Relay regions are placed after the existing dispatch/combine stage regions and
included in `combine_layout.h` byte validation.

## Measured results

All numbers below come from `tests/ubx/test_combine_l2.py` with EP32, two hosts
(16 ranks each), BF16, H4096, E640, K8, normal route, and
`put1-dispatch` handle. `acceptance` is the real correctness-preserving path;
legacy `summary.csv` values are recorded verbatim in microseconds.

### BS448 (main target)

| variant / commit tag | mean (us) | spread (us) | min / max (us) | correctness |
| --- | ---: | ---: | ---: | --- |
| legacy direct return (`legacy448acc`, acceptance) | 926414.82 | 1288531.88 | 310.78 / 1745149.06 | severe HNS stalls / seconds-scale outliers |
| legacy + retry20 (`legacy448r20`, acceptance) | 1986744.93 | 5153984.30 | 309.03 / 5100633.27 | slower, not used |
| fake same-card, final reduction skipped | ~269.08 | - | - | **invalid reference**, never accepted |
| same-card relay (`relay448h`, acceptance) | **545.79** | 37.34 | 542.90 / 550.06 | all checks True |
| same-card batched-marker experiment (`relay448i`) | 545.58 | 33.60 | 543.77 / 547.29 | no gain, reverted |

`relay448h` stage profile: kernel span 538.45 us; expert input last read
284.05 us; DIRECT/partial ready last 518.01 us; partial reduction last token
170.72 us; final reduction last token 518.22 us; final output completion
521.21 us; cross-host RDMA 4,123,008 B/rank and **same-host RDMA 0**; 447.4
packets/rank. Checks:
`same_host_rdma_bytes_zero_for_all_ranks=True`,
`all_cores_records_valid_for_all_ranks=True`,
`output_matches_expected_for_all_ranks=True`.

### BS1 / BS32 sequence (small-batch regression check after multi-BS fix)

Results copied from `relayfix1` acceptance, BS1 then BS32 in the same process:

| BS | mean (us) | spread (us) | min / max (us) | kernel span (us) | cross-host RDMA B/rank |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 81.50 | 7.33 | 80.89 / 82.74 | 78.07 | 9,216 |
| 32 | 109.24 | 6.29 | 107.73 / 109.91 | 107.64 | 294,624 |

Both pass the same three stage checks. The matching unflushed `control` run
(`relayfix2`, BS1 -> BS32 in one process) also passes:
BS1 mean 74.27 us (spread 10.28 us), BS32 mean 100.14 us (spread 6.31 us),
same-host RDMA 0 at both sizes.

For comparison, the earlier public baseline run (`baseline-20261227-0340`)
measured old direct return at BS1 control 34.00 us / acceptance 43.74 us and
BS32 control 50.54 us. Small BS is therefore currently slower with same-card
relay because of the extra relay barrier and marker work; the clear win is at
BS448.

### Reproduce

```bash
cd /path/to/DeepEP-Ascend
RUN_TAG=process1_full \
  VARIANTS="control acceptance" \
  L2_TOKENS="1 32 128 256 448 512" \
  MPORT=47111 SPORT=47222 RUN_TIMEOUT=2400 \
  bash l2_run_runner.sh

python tests/ubx/analyze_ep32_l2.py \
  /data00/zyq/ep32-l2-results-process1_full/control \
  /data00/zyq/ep32-l2-results-process1_full/acceptance \
  --output /data00/zyq/ep32-l2-results-process1_full/analyze.json
```

The runner executes `tests/ubx/test_combine_l2.py` on both hosts under
`torch.distributed.run` and writes `summary.csv`, `bs-<bs>-rank-mean.json`,
`bs-<bs>-stages.json`, and per-rank logs below
`<result-dir>/<variant>/h4096-e640/`.

## Differences from public protocols

| item | public protocol1 / round1 | PROCESS1 (this branch) | reason |
| --- | --- | --- | --- |
| document naming | `PROTOCOL_EP32_L2_DIAGNOSTIC.md`, `PROTOCOL_EP32_ROUND1_BASE_PROFILE.md` | independent `PROCESS1_EP32_L2_DIAGNOSTIC.md` | keep independent local record; public docs untouched |
| kernel return path | direct cross-host 16x16 return | same-card `pair = rank ^ Group` relay for Dispatch and Combine | remove many-to-many RDMA micro-bursts / HNS stalls |
| in-host strategy | direct peer writes | all-direct, 1:1 cross-host same-card relay; no 2x8 grouping | avoid extra aggregation layers; same-card physical pairing |
| clock sync | protocol1/round1 gate model | legacy sleep-gate (`legacy-per-iteration-rearm-sleep-at`) | matches the working host-side gate used by our runs |
| cache preparation | L2 flush + activation prefetch + 64 KiB ICache NOP | 8 GB reusable buffer `zero_()` flush + live `expert.sum()` prefetch; **no ICache NOP** (`icache_us` empty) | user-directed stable cache strategy; prep timings recorded separately |
| libshmem | public baseline | original `libshmem.so` with retry20 retained | preserve validated transport behavior |
| harness | public `test_combine.py` entry point | `test_combine_l2.py` external runner + `ep32_l2_cache.py`; `analyze_ep32_l2.py` added | protocol1 six-BS measurements and stage/gate analysis without altering public test flags |
| BS512 capacity | public test-only cap fix in `elastic.py` | same public `b <= capacity <= 512` allowance for world 32 | required for BS448/512 matrix; handle unchanged |
| dispatch internal header | existing `header[4]/header[7]` unused in relay path | same wire layout reused for relay metadata (destination/tag/localExpert/q) | keep handle and external format unchanged |

## Known limits and next steps

- Full six-BS `control` + `acceptance` matrix is still being collected; this
  push includes BS448 acceptance and BS1/BS32 acceptance artifacts. The BS448
  control run and full-matrix `analyze_ep32_l2.py` output will be appended.
- Same-card relay is gated by `EnableDedup && world == 2 * Group`; EP16 is
  unaffected.
- Dispatch wire packet layout and handle format are unchanged, but external
  consumers that inspect internal kernel headers must not reuse the relay
  words (`header[4]`, `header[7]` in the same-card path) for unrelated data.
- Large-BS next opportunities: shorten the DIRECT-side per-row marker path and
  overlap source aggregate with remaining cross-host relays; avoid changing
  reduction order or handle semantics.

## Result artifacts in this branch

Curated non-profiler artifacts are under
`tests/ubx/results/PROCESS1_EP32_L2_DIAGNOSTIC/`:

- `relay448h/acceptance/h4096-e640/` — BS448 same-card acceptance summary,
  rank-mean JSON and stage JSON.
- `relayfix1/acceptance/h4096-e640/` — BS1/BS32 same-card acceptance sequence.
- `relayfix2/control/h4096-e640/` — BS1/BS32 same-card unflushed control
  sequence.
- `legacy448acc/acceptance/h4096-e640/summary.csv` — legacy BS448 acceptance
  summary.
- `baseline-20261227-0340/{control,acceptance}/h4096-e640/summary.csv` —
  earlier public baseline summaries for small-BS comparison.
