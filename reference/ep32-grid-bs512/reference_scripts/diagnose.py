# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""Correlate one node's worker PIDs, CANN launch records and validated paired results."""

import argparse
import json
import re
from pathlib import Path

import powers
from bench import ROCE_COMBINE_KEY, ROCE_DISPATCH_KEYS
from reference import LOCAL

OPS = ("MoeDistributeDispatchV3", "MoeDistributeCombineV3")
KEY = re.compile(r"tilingKey is (\d+)")


def inspect_rank(root, rank, bs):
    work = root / f"bs{bs}" / f"rank{rank:02d}"
    row = {"rank": rank}
    if not (work / "pid").is_file():
        return row
    pid = int((work / "pid").read_text())
    row["pid"] = pid
    files = sorted((root / "cann/debug/plog").glob(f"plog-{pid}_*.log"))
    row["plogs"] = [p.name for p in files]
    keys = {op: set() for op in OPS}
    sizes = {op: set() for op in OPS}
    hits = {op: 0 for op in OPS}
    for path in files:
        with path.open(errors="replace") as log:
            for number, line in enumerate(log, 1):
                if "MoeDistribute" not in line:
                    continue
                if "[ERROR]" in line and "error_at" not in row:
                    row["error_at"] = f"{path.name}:{number}"
                for op in OPS:
                    if op not in line:
                        continue
                    size = re.search(r"Tiling data size is (\d+)", line)
                    if size:
                        sizes[op].add(int(size[1]))
                    if (
                        f"OpName:[{op}]" in line
                        or f"dynamic kernel {op} task" in line
                        or f"dynamic func handle of op {op} " in line
                    ):
                        match = KEY.search(line)
                        if match:
                            keys[op].add(int(match[1]))
                    if (
                        f"Launch static kernel {op} task" in line
                        or f"Get static func handle of op {op} by kernel name" in line
                    ):
                        hits[op] += 1
    row["tiling_keys"] = {op: sorted(values) for op, values in keys.items()}
    row["static_launch_records"] = hits
    row["tiling_buffer_bytes"] = {op: sorted(values) for op, values in sizes.items()}

    # rank.json is written only after clock, accuracy, op_summary and binding checks.
    directory = work / f"h{powers.HIDDEN}_e{powers.EXPERTS}_bs{bs}"
    warm = directory / "intra-warm.json"
    if warm.is_file():
        row["warm_intra"] = json.loads(warm.read_bytes())
    result = directory / "rank.json"
    if result.is_file():
        data = json.loads(result.read_bytes())
        row["libraries"] = data["libraries"]
        row["intra"] = data["intra"]
        row["route_opportunities"] = data["route_opportunities"]
        row["kernels"] = {
            op: {k: data["kernels"][op][k] for k in ("entry", "sha256", "blocks")}
            for op in OPS
        }
        row["checked"] = (
            data["rank"] == rank
            and data["bs"] == bs
            and data["checks"]
            and row.get("warm_intra") == row["intra"]
            and data["clock"] == "PASS_CONDITIONAL"
            and len(data["D"]) == len(data["C"]) == powers.PAIRS
        )
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("node", type=int, choices=(0, 1))
    parser.add_argument("bs", type=int, choices=powers.BATCHES)
    parser.add_argument("quant", choices=("mx", "int8"))
    args = parser.parse_args()
    rows = []
    for local in range(LOCAL):
        rank = args.node * LOCAL + local
        try:
            rows.append(inspect_rank(args.results, rank, args.bs))
        except (ValueError, KeyError, OSError, TypeError) as error:
            rows.append(dict(rank=rank, read_error=str(error)))
    expected = {OPS[0]: [ROCE_DISPATCH_KEYS[args.quant]], OPS[1]: [ROCE_COMBINE_KEY]}
    counts = dict(
        checked=sum(bool(row.get("checked")) for row in rows),
        roce_keys=sum(row.get("tiling_keys") == expected for row in rows),
        static_launch=sum(
            "static_launch_records" in row
            and all(row["static_launch_records"].values())
            for row in rows
        ),
    )
    path = args.results / "diagnosis.json"
    report = dict(
        node=args.node, bs=args.bs, quant=args.quant, counts=counts, ranks=rows
    )
    path.write_text(json.dumps(report, indent=2) + "\n")
    print(f"EP32 diagnostic {path} {counts} of {LOCAL}")
    if any(value != LOCAL for value in counts.values()):
        raise SystemExit(
            "Incomplete EP32 evidence. Inspect diagnosis.json and the per-PID plogs."
        )


if __name__ == "__main__":
    main()
