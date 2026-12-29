"""Audit a merged cold EP32 run. Reference numbers are targets, not matched controls."""

import argparse
import csv
import json
import math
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    root = args.root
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
