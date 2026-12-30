# EP32 Dispatch to Combine handle contract

## EP32 2x8 route policy

For world32 RDMA, the 2x8 path does not create legacy FIRST_HOP metadata.
Every valid TopK route remains a direct route in the handle. A large-B packet
may be physically staged through the same-card relay, but that relay is a
transport detail and does not change the logical handle.

- `source_mask[token]` has one bit for every valid TopK route.
- `source_weights[token, k]` contains the original FP32 route weight.
- `destination_index[row]` remains `[source_rank, source_token, topk_slot]`.
- `send_counts` provides the expert row prefix/count contract.
- `token_type` distinguishes the row transport type used by Combine.
- `relay_read_index` describes the relay row locations used by Combine.

## Fields that are still required

`source_mask` is consumed by the final source-token aggregation. It determines
which K slots have data and how many packet flag blocks must be ready. Removing
it would make Combine probe inactive slots or require rebuilding the mask from
all destination rows, adding work and breaking masked routes.

`source_weights` is consumed by the FP32 weighted accumulation. It cannot be
replaced by a constant for inference because route weights vary per token.

`destination_index`, `send_counts`, `token_type` and `relay_read_index` are
also read by the device Combine path. They are not debug-only metadata.

## Fields not used by EP32 2x8

`pair8_plan` and EP16 `num_tokens_per_rank` are not part of the EP32 2x8
contract. EP32 does not copy or reconstruct `pair8_plan`.

The source-mask comparison in the Round5B harness was a host-side correctness
check. It is kept because it catches metadata corruption and is outside the
measured kernel timing. It now checks the EP32 direct-mask contract instead of
the legacy FIRST_HOP contract.
