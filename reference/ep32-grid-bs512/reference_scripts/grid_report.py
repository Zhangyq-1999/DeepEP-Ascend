# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""Check one host's EP32 evidence or recompute a joint summary from the two receipts."""

import argparse
import csv
import gzip
import json
import math
import os
from pathlib import Path
import statistics

import grid
import powers
from reference import LOCAL, WORLD, TOPK, SEED, intra_path, intra_mode

OPS = ("D", "C")
KERNELS = ("MoeDistributeDispatchV3", "MoeDistributeCombineV3")
LIBS = ("libcust_opapi.so", "libcust_opmaster_rt2.0.so", "libcust_opsproto_rt2.0.so")
FLUSH_SHA = "3e95c2b2e44201c86f26f5d3a426b5b755551368b515b496c37987a39bcaece1"
FORMAT = "ep32-paired-grid-v1"


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha256(value):
    return (
        isinstance(value, str)
        and len(value) == 64
        and all(c in "0123456789abcdef" for c in value)
    )


def compact(value):
    return json.dumps(
        value, sort_keys=True, separators=(",", ":"), allow_nan=False
    ).encode()


def verify_summary(row, shape, version, plan):
    bs, h, e, load = shape
    values = dict(
        bs=bs,
        hidden=h,
        experts=e,
        checks=WORLD,
        version=version,
        seed=powers.SEED,
        route_seed=SEED if load == "balanced" else None,
        smooth="matrix",
        quant_mode=2,
        comm_quant_mode=0,
        enable_pre_reduce=True,
        phase="paired",
        sweep="shared",
        window_mib=grid.WINDOW,
        warmup=1,
        pairs=powers.PAIRS,
        drop_per_rank=powers.DROP,
        metric="Task Duration(us)",
        clock="PASS_CONDITIONAL",
    )
    for k, expected in values.items():
        need(k in row and row[k] == expected, f"{shape} unexpected {k}")
    path = row["intra"]
    need(path["aiv"] == 56 and path["capacity"] == 32, f"{shape} hardware changed")
    need(
        path
        == intra_path(intra_mode(), bs, path["tag"], path["aiv"], path["capacity"]),
        f"{shape} different transport",
    )
    meta = row["grid"]
    need(grid.stable(meta) == plan[shape], f"{shape} different input")
    loads = meta["assigned"]
    need(
        meta["max_over_mean"] == max(loads) / (bs * TOPK)
        and math.isclose(meta["cv"], statistics.pstdev(loads) / (bs * TOPK)),
        f"{shape} imbalance mismatch",
    )
    ev = row["evidence"]
    need(
        set(ev["libraries"]) == set(LIBS)
        and all(map(sha256, ev["libraries"].values())),
        f"{shape} missing libraries",
    )
    need(
        len(ev["kernels"]) == WORLD
        and all(
            set(z) == set(KERNELS) and all(map(sha256, z.values()))
            for z in ev["kernels"]
        ),
        f"{shape} missing rank kernels",
    )
    timing = ev["clock"]
    need(
        timing["validation"] == row["clock"]
        and all(
            timing[k] is True
            for k in (
                "functional_pass",
                "timing_budget_pass",
                "release_skew_budget_pass",
                "gate_overrun_budget_pass",
            )
        )
        and 0 <= timing["max_root_release_skew_bound_ns"]
        and 0 <= timing["max_gate_overrun_ns"],
        f"{shape} invalid cross-node clock",
    )
    i, l = ev["cache"]["icache"], ev["cache"]["l2"]
    need(
        i["library_sha256"] == l["library_sha256"] == FLUSH_SHA
        and i["mode"] == "nop_64k_icache_flush"
        and i["nop_bytes"] == 65536
        and l["mode"] == "l2_fill_flush"
        and l["steps"] == ["aic_512B_read", "d2d_copy", "cmo_prefetch"]
        and l["read_granularity_bytes"] == 512,
        f"{shape} unexpected cache conditioning",
    )
    for op in OPS:
        series = row["ranks"][op]
        need(row[op] == powers.stats(series), f"{shape} {op} sample statistics differ")
    return row


def verify_local(row, path, rank):
    raw = path.read_bytes()
    record = json.loads(raw)
    need(
        record["rank"] == rank and record["checks"] is True,
        f"{path} rank checks missing",
    )
    for k in ("version", "grid", "intra", "bs", "experts", "hidden", "clock"):
        need(record[k] == row[k], f"{path} different {k}")
    for op in OPS:
        need(record[op] == row["ranks"][op][rank], f"{path} {op} sample discrepancy")
    need(
        record["prefetch_rows"] == {"D": row["bs"], "C": row["grid"]["assigned"][rank]},
        f"{path} wrong activation prefetch length",
    )
    proof = grid.proof(record, record["timing"])
    for k, v in proof.items():
        expected = row["evidence"][k]
        need(
            v == (expected[rank] if k == "kernels" else expected),
            f"{path} different {k}",
        )
    for name in KERNELS:
        attrs = record["kernels"][name]["attrs"]
        fields = dict(
            ep_rank_id=rank,
            ep_world_size=WORLD,
            global_bs=WORLD * row["bs"],
            moe_expert_num=row["experts"],
            rank_size_per_server=LOCAL,
            comm_alg="hierarchy",
        )
        if name == KERNELS[0]:
            fields.update(quant_mode=2)
        else:
            fields.update(comm_quant_mode=0, enable_pre_reduce=True)
        need(
            all(attrs.get(k) == v for k, v in fields.items()),
            f"{path} invalid {name} metadata",
        )
    return grid.digest(raw), record["route_opportunities"]


def pack(args):
    grid.configure(args)
    plan = grid.read_plan(Path(os.environ["EP32_GRID_ROUTES"]))
    records = []
    for shape in args.matrix:
        bs, h, e, load = shape
        case = args.root / load / f"bs{bs}"
        name = f"h{h}_e{e}_bs{bs}"
        path = case / f"{name}.json"
        row = verify_summary(json.loads(path.read_bytes()), shape, args.version, plan)
        results = [
            verify_local(row, case / f"rank{rank:02d}" / name / "rank.json", rank)
            for rank in range(args.node * LOCAL, (args.node + 1) * LOCAL)
        ]
        local = {k: sum(x[1][k] for x in results) for k in row["route_opportunities"]}
        records.append(
            dict(
                shape=shape,
                sha256=grid.digest(compact(row)),
                rank_files=[x[0] for x in results],
                route_counts=local,
                summary=row if args.node == 0 else None,
            )
        )
    body = compact(dict(format=FORMAT, node=args.node, records=records))
    target = args.root / f"grid-node{args.node}.json.gz"
    packed = gzip.compress(body, compresslevel=6, mtime=0)
    if target.exists():
        need(
            gzip.decompress(target.read_bytes()) == body,
            f"Conflicting existing receipt {target}",
        )
    else:
        with target.open("xb") as f:
            f.write(packed)
    print(
        f"GRID_PACK_OK {target} cases={len(records)} ranks={LOCAL} sha256={grid.digest(target.read_bytes())}",
        flush=True,
    )


def collect(directory, plan, version):
    halves = {}
    for p in sorted(directory.rglob("grid-node?.json.gz")):
        data = json.loads(gzip.decompress(p.read_bytes()))
        node = data["node"]
        need(
            data["format"] == FORMAT
            and node in (0, 1)
            and p.name == f"grid-node{node}.json.gz",
            f"Bad receipt {p}",
        )
        for entry in data["records"]:
            shape = tuple(entry["shape"])
            need(
                shape in plan and (node, shape) not in halves,
                f"{p} duplicate or unexpected {shape}",
            )
            need(
                len(entry["rank_files"]) == LOCAL
                and all(map(sha256, entry["rank_files"])),
                f"{p} incomplete rank evidence",
            )
            halves[node, shape] = entry
    rows = {}
    for shape in grid.every_case():
        if any((i, shape) not in halves for i in (0, 1)):
            continue
        a, b = halves[0, shape], halves[1, shape]
        row = a["summary"]
        need(
            a["sha256"] == b["sha256"] == grid.digest(compact(row))
            and b["summary"] is None,
            f"{shape} different summaries on hosts",
        )
        counts = row["route_opportunities"]
        need(
            a["route_counts"].keys() == b["route_counts"].keys() == counts.keys()
            and all(
                a["route_counts"][k] + b["route_counts"][k] == v
                for k, v in counts.items()
            ),
            f"{shape} route counts differ",
        )
        rows[shape] = verify_summary(row, shape, version, plan)
    need(
        len({compact(x["evidence"]["libraries"]) for x in rows.values()}) <= 1,
        "Mixed libraries in run",
    )
    return rows


def report_row(row):
    meta = row["grid"]
    cost = dict(
        hidden=row["hidden"],
        experts=row["experts"],
        top_k=meta["topk"],
        bs=row["bs"],
        workload=meta["workload"],
        origin=meta["origin"],
        max_over_mean=meta["max_over_mean"],
        cv=meta["cv"],
        min_assignments=min(meta["assigned"]),
        max_assignments=max(meta["assigned"]),
        covered_experts=meta["covered"],
        duplicate_rank_slots=meta["duplicate_rank_slots"],
        dispatch=row["intra"]["dispatch"],
        combine=row["intra"]["combine"],
        tag=hex(row["intra"]["tag"]),
    )
    for op in OPS:
        cost.update({f"{op}_{k}_us": row[op][k] for k in powers.METRICS})
        cost[f"{op}_last5_us"] = statistics.mean(
            v for seq in row["ranks"][op] for v in seq[-5:]
        )
    ev = row["evidence"]
    cost.update(
        dc_mean_sum_us=row["D"]["mean"] + row["C"]["mean"],
        clock=row["clock"],
        gate_overrun_ns=ev["clock"]["max_gate_overrun_ns"],
        skew_bound_ns=ev["clock"]["max_root_release_skew_bound_ns"],
        ids_sha256=meta["ids_sha256"],
        **row["version"],
    )
    return cost


def report(args):
    plan = grid.read_plan(Path(os.environ["EP32_GRID_ROUTES"]))
    rows = collect(args.root, plan, grid.version())
    missing = [case for case in grid.every_case() if case not in rows]
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "missing.json").write_bytes(compact(missing))
    with (args.output / "grid.csv").open("w", newline="", encoding="utf-8") as f:
        writer = None
        for row in rows.values():
            data = report_row(row)
            if writer is None:
                writer = csv.DictWriter(f, fieldnames=list(data))
                writer.writeheader()
            writer.writerow(data)
    print(f"GRID_VALIDATED {len(rows)}/{len(plan)} missing={len(missing)}")
    need(not missing or args.partial, "Incomplete EP32 sweep")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest="command", required=True)
    one = sub.add_parser("pack")
    one.add_argument("--root", type=Path, required=True)
    one.add_argument("--node", type=int, required=True, choices=[0, 1])
    all_nodes = sub.add_parser("report")
    all_nodes.add_argument("--root", type=Path, required=True)
    all_nodes.add_argument("--output", type=Path, required=True)
    all_nodes.add_argument("--partial", action="store_true")
    args = cli.parse_args()
    if args.command == "pack":
        pack(args)
    else:
        report(args)


if __name__ == "__main__":
    main()
