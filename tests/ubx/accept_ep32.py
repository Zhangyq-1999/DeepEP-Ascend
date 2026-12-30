"""Audit a merged cold EP32 run. Reference numbers are targets, not matched controls."""

import argparse
import csv
import json
import math
import re
from collections import defaultdict
from pathlib import Path

from report_ep32_r20 import report


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as f:
        yield from csv.DictReader(f)


def compare(clean, targets):
    points = (1, 32, 512)
    reference = {int(r["bs"]): r for r in targets}
    seen = {}
    for row in clean:
        if row["mode"] != "clean":
            continue
        key = int(row["bs"]), row["operation"]
        value = float(row["mean_us"])
        if key in seen or not math.isfinite(value) or value <= 0:
            raise ValueError(f"Invalid clean entry {key}")
        seen[key] = value
    if set(seen) != {(b, op) for b in points for op in ("dispatch", "combine")}:
        raise ValueError("Expected one clean mean per operation and BS")
    for (b, op), value in sorted(seen.items(), key=lambda item: (item[0][0], item[0][1] == "combine")):
        goal = float(reference[b][f"reference_{op}_us"])
        base = float(reference[b][f"r32_{op}_us"])
        limit = min(goal, base) if b == 512 and op == "dispatch" else goal
        yield dict(bs=b, operation=op, clean_us=value, target_us=goal, r32_us=base,
                   delta_target_us=value - goal, delta_r32_us=value - base,
                   limit_us=limit, passed=value <= limit)


def check_cores(path):
    groups = defaultdict(set)
    for row in read(path):
        key = int(row["bs"]), int(row["rank"]), int(row["iteration"])
        core = int(row["core"])
        if core in groups[key] or not 0 <= core < 56:
            raise ValueError(f"Invalid core in {path}: {key} {core}")
        groups[key].add(core)
    for b in (1, 32, 512):
        for r in range(32):
            records = [cores for (bs, rank, _), cores in groups.items() if (bs, rank) == (b, r)]
            if len(records) != 5 or any(len(cores) != 56 for cores in records):
                raise ValueError(f"Incomplete core traces in {path}: BS{b} rank {r}")


def check_run(data):
    """Reject isolated diagnostics, mixed builds, and incompatible sampling."""
    if data["status"] != "completed" or data["world_size"] != 32:
        raise ValueError("A complete two-host EP32 run is required")
    if [r["config"]["B"] for r in data["results"]] != [1, 32, 512]:
        raise ValueError("Unexpected case order")
    revision = data["results"][0]["comparison"]["source_revision"]
    if not re.fullmatch("[0-9a-f]{40}", revision):
        raise ValueError("Missing full source revision")
    required = dict(active_aiv=56, cold_cache=True, ep32_udma=True, local_world_size=16,
                    route="normal", seed=0, warmup=5, num_iters=10, perf_tail=5, skip_check=False,
                    source_revision=revision, source_dirty="0", do_handle_copy=0,
                    sampling_protocol="tilexr-graph-wait-table-v1")
    shape = dict(H=4096, M=512, num_experts=640, num_topk=8, smooth="shared", dtype="bf16", do_cpu_sync=False)
    for result in data["results"]:
        if result["correctness"] != "passed" or result.get("combine_input") == "isolated":
            raise ValueError("Requires successful connected Dispatch and Combine")
        for record, expected in ((result["config"], shape), (result["comparison"], required)):
            for key, value in expected.items():
                if record.get(key) != value:
                    raise ValueError(f"Unexpected {key}: {record.get(key)!r}")
        for op in ("dispatch", "combine", "dispatch_stages", "combine_stages"):
            sample = result[op]
            # Combine pools five per-iteration rank means, Dispatch pools
            # 160 rank samples. Audit the 32 x 10 raw records in both cases.
            raw = [r["kernel_us"] for r in sample["ranks"]]
            if (sample["waits_verified"] != 10 or len(raw) != 32
                    or any(len(x) != 10 or any(not math.isfinite(v) or v <= 0 for v in x) for x in raw)):
                raise ValueError(f"Incomplete aligned samples for {op}")
            if {r["rank"] for r in sample["ranks"]} != set(range(32)):
                raise ValueError(f"Rank coverage mismatch in {op}")
    return revision


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    root = args.root
    data = json.loads((root / "summary.json").read_text())
    print("Revision", check_run(data))
    split = [r["comparison"].get("split_retirement", False) for r in data["results"]]
    if any(split):
        if not all(split):
            raise ValueError("Mixed kernel boundaries")
        print("Target-only comparison. Retirement runs as a separate kernel on the same stream.")
        import statistics
        costs = []
        for item in data["results"]:
            for op in ("dispatch", "combine"):
                for mode in ("clean", "stages"):
                    samples = []
                    for rank in range(32):
                        path = root / f"case_{item['case_id']:05d}" / item["route"] / "clock_graph" / op / f"rank_{rank:03d}"
                        if mode == "stages":
                            path /= mode
                        rows = json.loads((path / "retirement.json").read_text())
                        raw = item[op + ("_stages" if mode == "stages" else "")]["ranks"][rank]["kernel_us"]
                        if [r["target_us"] for r in rows] != raw or len(rows) != 10:
                            raise ValueError(f"Retirement evidence does not match target in {path}")
                        samples.extend(rows[-5:])
                    cost = dict(bs=item["config"]["B"], operation=op, mode=mode,
                                **{key: statistics.mean(r[key] for r in samples)
                                   for key in ("target_us","retirement_us","span_us")})
                    costs.append(cost)
                    if mode == "clean":
                        print(cost)
        with (root / "retirement.csv").open("w", newline="") as f:
            w = csv.DictWriter(f, list(costs[0]))
            w.writeheader()
            w.writerows(costs)
    report(root, "clean.csv")
    for op in ("dispatch", "combine"):
        check_cores(root / f"{op}_cores.csv")
    for row in read(root / "combine_tail.csv"):
        if int(row["route_exchanges"]):
            raise ValueError(f"Unexpected Combine route exchange at BS{row['bs']} rank {row['rank']}")
    for rank in range(32):
        live = json.loads((root / f"loaded_rank_{rank:03d}.json").read_text())
        if live["rank"] != rank or not live["libraries"]:
            raise ValueError(f"Missing library evidence for rank {rank}")
    results = list(compare(read(root / "clean.csv"), read(Path(__file__).with_name("ep32_targets.csv"))))
    with (root / "acceptance.csv").open("w", newline="") as out:
        writer = csv.DictWriter(out, list(results[0]))
        writer.writeheader()
        writer.writerows(results)
    for item in results:
        print("BS{bs:<3} {operation:8} {clean_us:8.3f} us  limit {limit_us:8.3f}  pass={passed}".format(**item))
    return 0 if all(item["passed"] for item in results) else 2


if __name__ == "__main__":
    raise SystemExit(main())
