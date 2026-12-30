# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""Reproducible balanced and trace-driven EP32 inputs, checked before capture."""

import argparse
import hashlib
import json
import lzma
import os
from pathlib import Path
import struct
import tempfile

from reference import BATCHES, SHAPES, TOPK, WORLD, SEED, window_mib


# M15 logical experts. No EP16 physical replicas are used as expert IDs.
TRACE_EXPERTS = 384
INPUTS_HASH = "247b29659a444b3c7b0bf38341f9ccb9c9e5b719f77dfee8ccc113464e3763e9"
LAYER = 5
DEPTH = max(BATCHES)
LOADS = ("balanced", "trace")
WINDOW = max(window_mib(DEPTH, h, e) for h, e in SHAPES)
ROUTES_HASH = "f3ad2dffa52d3376184377f16368d83245451b9656155a4e56df8ea8d137636a"
CHUNKS = {
    "topk_meta.npz": "d218f1aec83a17d2d89cfd92f84f9d9fb1911aa6189c874fc14e6d4036d82733",
    "topk_L05.xz": "81a9414dd6ebbd2c6b94ef73d744f58ff7652821a21225c1e2858c625301469b",
    "traffic_ep32_00.xz": "bbacc869172884b02bd95671119e9cae39793da63208e9c0c9acb91ea8df0a40",
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def checked_file(chunks, name):
    path = chunks / name
    if digest(path.read_bytes()) != CHUNKS[name]:
        raise ValueError(f"Unexpected M15 chunk {name}")
    return path


def header(stream):
    length = struct.unpack("<I", stream.read(4))[0]
    return json.loads(stream.read(length))


def load_source(chunks):
    import numpy as np

    with np.load(checked_file(chunks, "topk_meta.npz"), allow_pickle=False) as meta:
        lengths = meta["lengths"].astype(np.int64)
        totals = meta["total_tokens_ep32"]
    with lzma.open(checked_file(chunks, "topk_L05.xz")) as stream:
        info = header(stream)
        ids = np.frombuffer(stream.read(info["l_nbytes"]), dtype="<u2").reshape(
            -1, TOPK
        )
    with lzma.open(checked_file(chunks, "traffic_ep32_00.xz")) as stream:
        for entry in header(stream):
            if entry["key"] == f"layer_{LAYER:02d}_logical":
                raw = stream.read(entry["nbytes"])
                traffic = np.frombuffer(raw, dtype=entry["pack_dtype"]).reshape(
                    entry["shape"]
                )
                break
            stream.seek(entry["nbytes"], 1)
        else:
            raise ValueError("Missing EP32 logical traffic matrix")
    if (
        traffic.shape != (len(lengths), WORLD, WORLD)
        or len(ids) != lengths.sum()
        or ids.max() >= TRACE_EXPERTS
        or (np.diff(np.sort(ids, axis=1), axis=1) == 0).any()
    ):
        raise ValueError("Invalid real routing rows")
    assignments = traffic.sum(axis=2, dtype=np.int64)
    counts = assignments // TOPK
    if (
        (assignments % TOPK).any()
        or not np.array_equal(counts.sum(axis=1), totals)
        or (totals < lengths).any()
    ):
        raise ValueError("Inconsistent per-source assignment totals")

    # Source ranks were not stored per token. Test the rank-major prefix
    # hypothesis against every observed source -> destination count.
    first = counts.cumsum(axis=1) - counts
    kept = np.clip(lengths[:, None] - first, 0, counts)
    group = np.repeat(np.arange(counts.size, dtype=np.int32), kept.ravel())
    owner = ids // (TRACE_EXPERTS // WORLD)
    keys = group[:, None] * WORLD + owner
    seen = np.bincount(keys.ravel(), minlength=traffic.size).reshape(traffic.shape)
    complete = kept == counts
    if (seen > traffic).any() or not np.array_equal(seen[complete], traffic[complete]):
        raise ValueError("Rank-major split disagrees with original traffic")
    return (
        ids,
        group,
        complete,
        dict(
            full_steps=int(complete.all(axis=1).sum()),
            checked_source_groups=int(complete.sum()),
            available_by_source=kept.sum(axis=0).tolist(),
            full_by_source=(counts * complete).sum(axis=0).tolist(),
            valid_rows=len(ids),
        ),
    )


def choose_rows(ids, group, complete):
    import numpy as np

    # Prefer complete source segments. Distribute each selection across
    # capture time and shuffle once so smaller batches are fixed prefixes.
    indices = []
    source = group % WORLD
    known = complete.ravel()[group]
    for rank in range(WORLD):
        rows = np.flatnonzero(source == rank)
        if rows.size < DEPTH:
            raise ValueError(f"Only {rows.size} real rows for rank {rank}")
        chosen = []
        for pool in (rows[known[rows]], rows[~known[rows]]):
            size = min(DEPTH - len(chosen), len(pool))
            if size:
                positions = (2 * np.arange(size) + 1) * len(pool) // (2 * size)
                chosen.extend(pool[positions])
        indices.append(np.random.RandomState(SEED + rank).permutation(chosen))
    index = np.stack(indices)
    if np.unique(index).size != WORLD * DEPTH or not np.all(
        source[index] == np.arange(WORLD)[:, None]
    ):
        raise ValueError("Duplicate selection or changed source rank")
    return (
        ids[index].astype("<i4"),
        int((~known[index]).sum()),
        digest(index.astype("<i8").tobytes()),
    )


def project(logical):
    import numpy as np

    # Use one phase for all TopK slots of a token. The 5:3 expansion is
    # strictly increasing, preserves rank IDs, and can reach all 640 slots.
    phase = (np.arange(WORLD * DEPTH, dtype=np.int32) % 5).reshape(WORLD, DEPTH, 1)
    projected = (logical * 5 + phase) // 3
    if not np.array_equal(
        logical // (TRACE_EXPERTS // WORLD), projected // (640 // WORLD)
    ):
        raise ValueError("Projection changed routing across ranks")
    if (np.diff(np.sort(projected, axis=-1), axis=-1) <= 0).any():
        raise ValueError("Projection merged TopK entries")
    return projected


def prepare(chunks, output, reference):
    import numpy as np

    ids, group, complete, result = load_source(chunks)
    logical, partial, index_sha = choose_rows(ids, group, complete)
    both = np.stack((logical, project(logical))).astype("<i4")
    result.update(
        layer=LAYER,
        partial_source_rows=partial,
        index_sha256=index_sha,
        chunks=CHUNKS,
        routes_sha256=digest(both.tobytes()),
        route_shape=list(both.shape),
        covered_experts=[int(np.unique(a).size) for a in both],
    )
    # Unseen cold experts are part of the measured distribution.
    if result["routes_sha256"] != ROUTES_HASH:
        raise ValueError(
            "Replayed logical/extrapolated TopK differs from pinned inputs"
        )
    output.mkdir(parents=True, exist_ok=False)
    np.save(output / "routes.npy", both, allow_pickle=False)
    (output / "provenance.json").write_text(json.dumps(result, indent=2) + "\n")
    plan = make_plan(output, both, reference)
    print(
        json.dumps(dict(result, cases=len(plan), inputs_sha256=INPUTS_HASH)), flush=True
    )


def every_case():
    return [(bs, h, e, kind) for h, e in SHAPES for bs in BATCHES for kind in LOADS]


def stable(meta):
    return {k: value for k, value in meta.items() if k not in ("cv", "max_over_mean")}


def plan_bytes(records):
    return json.dumps(sorted(records), sort_keys=True, separators=(",", ":")).encode()


def make_plan(directory, trace, reference):
    import numpy as np
    from reference import stage_support

    with tempfile.TemporaryDirectory(prefix="grid-routes-") as tmp:
        stage_support(reference, tmp)
        from moe_comm_bench.routing import make_ref_balanced_expert_ids

        # Generate the reference balancing permutations once per host.
        # All ranks then use the same immutable inputs for every replay.
        records = []
        for shape in every_case():
            bs, h, e, kind = shape
            if kind == "balanced":
                ids = make_ref_balanced_expert_ids(bs, WORLD, e, TOPK, seed=SEED)
                a = ids.int().numpy().astype("<i4", copy=False)
                np.save(directory / f"balanced_{e}_{bs}.npy", a, allow_pickle=False)
            else:
                a = trace[SHAPES.index((h, e)), :, :bs]
            records.append((shape, stable(describe(a, shape))))
    encoded = plan_bytes(records)
    if digest(encoded) != INPUTS_HASH:
        raise ValueError("Generated grid differs from pinned input fingerprints")
    (directory / "inputs.json").write_bytes(encoded)
    return records


def read_plan(directory):
    raw = (directory / "inputs.json").read_bytes()
    if digest(raw) != INPUTS_HASH:
        raise ValueError("Unexpected grid manifest")
    return {tuple(shape): meta for shape, meta in json.loads(raw)}


def read_routes(directory):
    import numpy as np

    routes = np.load(directory / "routes.npy", allow_pickle=False)
    if (
        routes.shape != (2, WORLD, DEPTH, TOPK)
        or routes.dtype != np.dtype("<i4")
        or digest(routes.tobytes()) != ROUTES_HASH
    ):
        raise ValueError("Missing or changed EP32 replay rows")
    return routes


def jobs(shape, bs_list, load):
    shapes = {f"{h}x{e}": (h, e) for h, e in SHAPES}
    if shape not in shapes or load not in (*LOADS, "both"):
        raise ValueError("Invalid grid shape or workload")
    values = [int(value) for value in bs_list.split(",")]
    if (
        not values
        or values != sorted(set(values))
        or any(bs not in BATCHES for bs in values)
    ):
        raise ValueError("Specify unique ascending batch sizes from the EP32 grid")
    kinds = LOADS if load == "both" else (load,)
    return [(bs, *shapes[shape], kind) for bs in values for kind in kinds]


def configure(args):
    args.matrix = jobs(
        os.environ["EP32_GRID_SHAPE"],
        os.environ["EP32_GRID_BS"],
        os.environ.get("EP32_GRID_LOAD", "both"),
    )
    args.window = WINDOW
    folder = Path(os.environ["EP32_GRID_ROUTES"])
    plan = read_plan(folder)
    trace = read_routes(folder) if any(p[3] == "trace" for p in args.matrix) else None
    args.prepared = {
        shape: read_input(shape, folder, trace, plan) for shape in args.matrix
    }
    args.version = version()


def version():
    pinned = {
        "operator": os.environ["EP32_GRID_OPERATOR"],
        "runner": os.environ["EP32_GRID_RUNNER"],
        "package": os.environ["EP32_GRID_PACKAGE"],
    }
    for key, value in pinned.items():
        if len(value) != (64 if key == "package" else 40) or any(
            c not in "0123456789abcdef" for c in value
        ):
            raise ValueError(f"Invalid {key} revision")

    return pinned


def read_input(shape, directory, trace, plan):
    import numpy as np

    bs, h, e, kind = shape
    if kind == "balanced":
        a = np.load(directory / f"balanced_{e}_{bs}.npy", allow_pickle=False)
    else:
        a = trace[SHAPES.index((h, e)), :, :bs].copy()
    info = describe(a, shape)
    if a.dtype != np.dtype("<i4") or stable(info) != plan[shape]:
        raise ValueError(f"Changed grid input at {shape}")
    return a, info


def describe(array, shape):
    import numpy as np

    bs, h, e, kind = shape
    if (
        array.shape != (WORLD, bs, TOPK)
        or array.min() < 0
        or array.max() >= e
        or (np.diff(np.sort(array, axis=-1), axis=-1) <= 0).any()
    ):
        raise ValueError("Invalid expert IDs in grid case")
    owners = array // (e // WORLD)
    counts = np.bincount(array.ravel(), minlength=e)
    per_rank = counts.reshape(WORLD, -1).sum(axis=1)
    repeats = int((np.diff(np.sort(owners, axis=-1), axis=-1) == 0).sum())
    if kind == "balanced" and (repeats or (per_rank != bs * TOPK).any()):
        raise ValueError("Unbalanced grid input")
    return dict(
        workload=kind,
        origin=(
            "ref_balanced"
            if kind == "balanced"
            else "m15_384_replay"
            if e == TRACE_EXPERTS
            else "m15_384_to_640"
        ),
        ids_sha256=digest(array.astype("<i4", copy=False).tobytes()),
        trace_sha256=ROUTES_HASH if kind == "trace" else None,
        topk=TOPK,
        assigned=per_rank.tolist(),
        max_over_mean=float(per_rank.max() / (bs * TOPK)),
        cv=float(per_rank.std() / (bs * TOPK)),
        covered=int((counts > 0).sum()),
        duplicate_rank_slots=repeats,
    )


def proof(record, clock):
    cache = record["cache"]
    if (
        cache["order"] != ["l2_flush", "cmo_prefetch_activation", "icache_flush"]
        or cache["icache"]["nop_bytes"] != 65536
        or cache["l2"]["mode"] != "l2_fill_flush"
        or cache["l2"]["read_granularity_bytes"] != 512
        or cache["icache"]["library_sha256"] != cache["l2"]["library_sha256"]
        or not all(
            clock[key]
            for key in (
                "timing_budget_pass",
                "functional_pass",
                "release_skew_budget_pass",
                "gate_overrun_budget_pass",
            )
        )
    ):
        raise RuntimeError("Grid cache conditioning or replay clock check failed")
    return dict(
        libraries=record["libraries"],
        kernels={op: item["sha256"] for op, item in record["kernels"].items()},
        cache={
            key: {k: v for k, v in cache[key].items() if k != "library"}
            for key in ("icache", "l2")
        },
        clock=clock,
    )


def attach(summary, rows, meta, version):
    if any(row[5] != meta for row in rows):
        raise ValueError("Different grid inputs on EP ranks")
    ref = rows[0][6]
    for row in rows:
        if any(ref[key] != row[6][key] for key in ("libraries", "cache", "clock")):
            raise ValueError(
                "Different libraries, cache settings or clock bounds on EP ranks"
            )
    summary.update(
        grid=meta,
        version=version,
        route_seed=SEED if meta["workload"] == "balanced" else None,
        evidence=dict(
            libraries=ref["libraries"],
            cache=ref["cache"],
            clock=ref["clock"],
            kernels=[row[6]["kernels"] for row in rows],
        ),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)
    build = sub.add_parser("prepare")
    build.add_argument("--chunks", type=Path, required=True)
    build.add_argument("--reference", type=Path, required=True)
    build.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.cmd == "prepare":
        prepare(args.chunks, args.output, args.reference)


if __name__ == "__main__":
    main()
