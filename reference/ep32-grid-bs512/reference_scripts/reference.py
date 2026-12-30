# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""CPU inputs, references and timing rules for a two-server Ascend 950 run."""

import hashlib
import math
import os
import statistics
import sys
from pathlib import Path

INTRA_MODES = ("unified",)
LOCAL = 16
WORLD = 2 * LOCAL
TOPK = 8
SEED = 20261014
WARMUP = 5
DROP = 3
SAMPLES = {"D": 10, "C": 23}
BATCHES = (*range(1, 17), *range(24, 513, 8))
SHAPES = ((3840, 384), (4096, 640))
MANIFEST = "0c65dfe50c39dd437270f4b1673d60f3d41c39032b2610fdd59512827d883520"
SUPPORT = (
    "16p_test_project/moe_comm_bench/__init__.py",
    "16p_test_project/moe_comm_bench/paths.py",
    "16p_test_project/moe_comm_bench/routing.py",
    "measurement/scripts/cache_condition.py",
    "measurement/scripts/cache_flush.so",
    "clock_sync_operator/clock/clock_gate.py",
    "clock_sync_operator/clock/own_dual_wait_table.py",
    "clock_sync_operator/clock/integration_helpers.py",
    "clock_sync_operator/clock/calibration/clock_calibration.py",
    "clock_sync_operator/clock/calibration/post_replay_bounds.py",
    "clock_sync_operator/clock/calibration/tight_inverse.py",
    "clock_sync_operator/clock/build/libown_clock_gate.so",
    "clock_sync_operator/clock/transport/build/libdc_clock_transport.so",
)


def stage_support(source, temporary):
    """Use only the pinned cache, route and clock helpers. Never launch a relay script."""
    manifest = (source / "SHA256SUMS").read_bytes()
    if hashlib.sha256(manifest).hexdigest() != MANIFEST:
        raise ValueError(
            "Unexpected reference manifest. Check the pinned checkout and LF line endings."
        )
    expected = {
        name: digest
        for digest, name in (
            line.split("  ", 1) for line in manifest.decode().splitlines()
        )
    }
    for name in SUPPORT:
        content = (source / name).read_bytes()
        if hashlib.sha256(content).hexdigest() != expected["./" + name]:
            raise ValueError(f"Reference file mismatch in {name}")
        path = Path(temporary) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    for directory in (
        "16p_test_project",
        "measurement/scripts",
        "clock_sync_operator/clock",
    ):
        sys.path.insert(0, str(Path(temporary) / directory))
    return Path(temporary) / "measurement/scripts/cache_flush.so"


def window_mib(bs, hidden, experts):
    """Size both banks, including the paired raw rows, plan, mask and RoCE reserves."""

    def align(n, unit=32):
        return (n + unit - 1) // unit * unit

    def packet(n, unit=512):
        return align(n, unit - 32) // (unit - 32) * unit

    mib = 1 << 20
    raw = align(hidden * 2)
    mask = 32 + align((bs * TOPK + 7) // 8)
    reserve = 2 * bs * TOPK * packet(raw + 4)
    plan = 2 * (bs + 1) * 32 + align(2 * bs * 4)
    blocks = ((512, 0), (1024, 1023))
    routes = max(
        pad + experts * (bs * packet(raw + 64, block) + packet(mask, block))
        for block, pad in blocks
    )
    local = mib + WORLD * 1024 + 2 * (2 * reserve + routes + plan)
    record = align(hidden * 4, 512) + 32 + 2 * align(TOPK * 4)
    peers = max(
        pad
        + 2
        * (
            2 * block
            + bs * packet(record, block)
            + WORLD * packet(experts // WORLD * mask, block)
        )
        for block, pad in blocks
    )
    remote = 2 * (
        peers + (TOPK + 2) * bs * packet(hidden * 2) + align(2 * align(bs, 8) * 8, 512)
    )
    return align(max(local, remote), mib) // mib


def summarize(name, ranks):
    if len(ranks) != WORLD or any(len(series) != SAMPLES[name] for series in ranks):
        raise ValueError(f"Incomplete timing samples for {name}")
    if any(not (0 < v < 500) for series in ranks for v in series):
        raise ValueError(f"Invalid device stamp interval for {name}")
    kept = sorted(v for series in ranks for v in series[DROP:])
    index = 0.99 * (len(kept) - 1)
    low, high = math.floor(index), math.ceil(index)
    p99 = kept[low] + (index - low) * (kept[high] - kept[low])
    return dict(n=len(kept), mean_us=statistics.mean(kept), p99_us=p99, ranks=ranks)


def make_inputs(bs, hidden, experts):
    import torch
    from moe_comm_bench.routing import make_ref_balanced_expert_ids

    routes = make_ref_balanced_expert_ids(bs, WORLD, experts, TOPK, seed=SEED).int()
    activations, weights = [], []
    for rank in range(WORLD):
        x = torch.randn(
            bs,
            hidden,
            generator=torch.Generator().manual_seed(rank),
            dtype=torch.float32,
        )
        w = torch.rand(
            bs,
            TOPK,
            generator=torch.Generator().manual_seed(7919 * (rank + 1)),
            dtype=torch.float32,
        )
        activations.append((x * 0.05).bfloat16())
        weights.append(w / w.sum(dim=1, keepdim=True))
    return torch.stack(activations), routes, torch.stack(weights)


def mx_reference(routed):
    """MX E4M3, 32 BF16 values per E8M0 exponent. Inputs here have a whole number of scale pairs."""
    import torch

    blocks = routed.float().reshape(*routed.shape[:-1], routed.shape[-1] // 32, 32)
    maxima = blocks.abs().amax(dim=-1)
    exponent = torch.frexp(maxima).exponent - 9
    exponent = torch.where(maxima == 0, -127, exponent).clamp_min(-127)
    scaled = torch.ldexp(blocks, -exponent.unsqueeze(-1)).clamp(-448, 448)
    return scaled.to(torch.float8_e4m3fn).reshape_as(routed), (exponent + 127).byte()


def expect_bits(name, actual, expected):
    import torch

    lhs = actual.detach().cpu().contiguous().view(torch.uint8).reshape(-1)
    rhs = expected.contiguous().view(torch.uint8).reshape(-1)
    if lhs.numel() != rhs.numel() or not torch.equal(lhs, rhs):
        raise ValueError(
            f"{name} mismatch, actual shape {list(actual.shape)}, expected {list(expected.shape)}"
        )


def shared_smooth(hidden, experts, single_row):
    import torch

    row = (0.5 + (torch.arange(hidden) % 5).float() / 8.0).view(1, hidden)
    return row if single_row else row.expand(experts, hidden).contiguous()


def check_shared_rows(smooth):
    import torch

    if not torch.equal(smooth, smooth[:1].expand_as(smooth)):
        raise ValueError("Expert-specific smoothing cannot share one quantized token")


def verify_int8(payload, dynamic, routed, smooth):
    import torch

    if (
        payload.dtype != torch.int8
        or dynamic.dtype != torch.float32
        or dynamic.ndim != 1
    ):
        raise ValueError("Expected INT8 rows and one FP32 dynamic scale per row")
    reference = routed.float() * smooth[0]
    scales = dynamic.detach().cpu()
    ref_scale = reference.abs().amax(1) / 127.0
    tolerance = 2.0 * ref_scale[:, None] + reference.abs() * 0.02 + 1e-6
    relative_error = (scales - ref_scale).abs() / ref_scale.clamp_min(1e-12)
    error = (payload.detach().cpu().float() * scales[:, None] - reference).abs()
    if (
        not torch.isfinite(scales).all()
        or (relative_error > 0.01).any()
        or (error > tolerance).any()
    ):
        raise ValueError("INT8 payload or scale failed the EP16 acceptance bounds")


def intra_mode():
    mode = os.environ.get("DC_EP32_INTRA_MODE", "unified")
    if mode not in INTRA_MODES:
        raise ValueError(f"Unknown DC_EP32_INTRA_MODE={mode!r}")
    return mode


def intra_path(mode, bs, tag, cores, capacity, shared_int8=True):
    """Decode the actual Dispatch header shared with Combine, outside timed graphs."""
    if not 0 < capacity <= cores or capacity != 32:
        raise ValueError(f"Unexpected Gather capacity={capacity}, AIV count={cores}")
    if mode != "unified" or tag & ~1 != 0x50413810:
        raise ValueError(f"Wrong intra path for {mode} BS={bs}, got {tag:#x}")
    streaming = shared_int8 and 2 * bs >= 8 * cores
    return dict(
        mode=mode,
        tag=tag & ~1,
        aiv=cores,
        capacity=capacity,
        dispatch="stream_directory" if streaming else "direct",
        combine="pair",
        pair_transport="ub_mem",
        streaming=int(streaming),
    )


def checked_header(header, bs, shared_int8):
    path = intra_path(intra_mode(), bs, header[1], header[4], header[5], shared_int8)
    if header[6] != path["streaming"]:
        raise ValueError(f"Dispatch path mismatch for BS={bs}, header={header[:7]}")
    return path


def read_intra(out, bs, shared_int8=True):
    offset = out[0].shape[0] * 3
    header = out[2].reshape(-1)[offset : offset + 7].cpu().tolist()
    return checked_header(header, bs, shared_int8)


def route_opportunities(ids, rank, experts, bulk=False):
    """Expected packet counts from the input routes, not transport counters."""
    import torch

    owner = rank % LOCAL
    mate = owner ^ (LOCAL // 2)
    expert = ids.view(2, LOCAL, -1, TOPK)[:, owner]
    target = expert // (experts // WORLD) - rank // LOCAL * LOCAL
    dest = (target.unsqueeze(-1) == torch.arange(LOCAL)).any(dim=-2)
    start = mate // (LOCAL // 2) * (LOCAL // 2)
    cross = dest[..., start : start + LOCAL // 2].sum(-1)
    hit = dest[..., mate]
    if bulk:
        # Count useful paired rows separately from the fixed-size transfers.
        hit = cross > 0
    return dict(
        mate_frames=int(hit.sum()),
        relay_groups=int((hit & (cross > 1)).sum()),
        avoidable_crossings=int((cross[hit] - 1).sum()),
        combine_returns=int((cross > 0).sum()),
        **(
            dict(
                transferred_rows=cross.numel(),
                empty_rows=int((cross == 0).sum()),
                target_rank_writes=int(cross.sum()),
            )
            if bulk
            else {}
        ),
    )


def verify_dispatch(out, inputs, rank, experts, smooth, *, balanced=True):
    import torch

    x, ids, weights = inputs
    bs = x.size(1)
    per_rank = experts // WORLD
    expert = ids.reshape(-1).long()
    locations = (expert // per_rank == rank).nonzero().flatten()
    order = locations[expert[locations].argsort(stable=True)]
    if balanced and order.numel() != bs * TOPK:
        raise ValueError("Unbalanced reference routes")
    source, token, slot = order // (bs * TOPK), order // TOPK % bs, order % TOPK
    triples = torch.stack([source, token, slot], dim=1).int()
    counts = torch.bincount(
        (expert[order] % per_rank) * WORLD + source, minlength=experts
    )
    expanded, dynamic, assist, tokens, prefix, _, scales = out
    rows = order.numel()
    if expanded.shape[0] < rows or dynamic.shape[0] < rows:
        raise ValueError("Insufficient space for the actual routed rows")
    expect_bits("counts", prefix.cpu().int(), counts.cumsum(0).int())
    expect_bits("expert tokens", tokens.cpu().long(), counts.view(-1, WORLD).sum(1))
    expect_bits("route", assist.reshape(-1)[: rows * 3], triples)
    expect_bits("routed weights", scales[:rows], weights.reshape(-1)[order])
    actual = assist.reshape(-1)[: rows * 3].cpu().long().reshape(-1, 3)
    routed = x[actual[:, 0], actual[:, 1]]
    if smooth is not None:
        verify_int8(expanded[:rows], dynamic[:rows], routed, smooth)
    else:
        payload, mx = mx_reference(routed)
        expect_bits("MX payload", expanded[:rows], payload)
        expect_bits("MX scales", dynamic[:rows], mx)
    # The paired plan lives in a Dispatch bank. Check both servers' counts and masks before replaying Combine.
    stride = (bs + 7) // 8 * 8 + 8
    start = expanded.shape[0] * 3
    header = assist.reshape(-1)[start : start + 2 * stride].cpu().view(2, stride)
    owners = ids.view(2, LOCAL, bs, TOPK)[:, rank % LOCAL] // per_rank // LOCAL
    masks = ((owners == rank // LOCAL).long() << torch.arange(TOPK)).sum(-1).int()
    expect_bits("server masks", header[:, 8 : 8 + bs], masks)
    if (header[:, 0].long() & 0xFFFFFFFF != (0xA5500000 ^ bs)).any():
        raise ValueError("Incorrect server count")
    plan = checked_header(header[0, :7].tolist(), bs, smooth is not None)
    return routed, actual[:, 2], plan


def expert_output(rows, slots, check):
    if check:
        return (rows.float() * ((slots.float() + 1) / TOPK).unsqueeze(-1)).bfloat16()
    return rows


def combine_reference(inputs, rank, experts, check, *, expert_rows=None):
    """Match the BF16 rounding boundaries of the relay group and each source server."""
    import torch

    x, ids, weights = (part[rank] for part in inputs)
    if expert_rows is not None:
        x = expert_rows
    owners = ids.long() // (experts // WORLD)
    cross = (owners % LOCAL) // (LOCAL // 2) != (rank % LOCAL) // (LOCAL // 2)
    slots = torch.arange(TOPK).expand(x.size(0), -1)
    values = expert_output(x[:, None, :], slots, check).float() * weights[..., None]
    result = torch.zeros_like(x, dtype=torch.float32)
    for server in range(WORLD // LOCAL):
        here = owners // LOCAL == server
        paired = here & cross
        partial = torch.zeros_like(result)
        for k in range(TOPK):
            partial += torch.where(paired[:, k, None], values[:, k], 0.0)
        partial = torch.where(
            paired.sum(1, keepdim=True) > 1, partial.bfloat16().float(), partial
        )
        used = torch.zeros_like(paired[:, 0])
        subtotal = torch.zeros_like(result)
        for k in range(TOPK):
            via_pair = paired[:, k] & ~used
            direct = here[:, k] & ~paired[:, k]
            subtotal += torch.where(
                via_pair[:, None],
                partial,
                torch.where(direct[:, None], values[:, k], 0.0),
            )
            used |= via_pair
        result += subtotal.bfloat16().float()
    return result.bfloat16()
