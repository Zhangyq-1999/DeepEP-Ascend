"""Summarize EP32 cold graph timings and core timelines from both hosts."""

import argparse
import csv
import json
from itertools import groupby
from pathlib import Path
from statistics import mean


def slices(batch):
    return 8 if batch == 1 else 4 if batch == 2 else 2 if batch <= 4 else 1


def core_rows(path, operation, batch, tail):
    trace = json.loads(path.read_text())
    layout = trace["layout"]
    dispatch = operation == "dispatch"
    begin = "kernel_entry" if dispatch else "entry"
    end = "final_drain_end_PIPE_ALL" if dispatch else "end"
    hz = layout["clock_hz"]
    fields = layout["fields"]
    cycles = hz / 1e6
    if dispatch:
        marks = ["send_count_begin", "send_count_issue_end", "prepack_begin", "prepack_end",
                 "stripe_ready", "rdma_first_issue", "rdma_last_post", "rdma_quiet_begin", "rdma_quiet_end", "local_stripe_read",
                 "paired_stripe_arrive", "mirror_remote_arrive", "mirror_local_arrive",
                 "send_packets_issue_end", "recv_count_end", "receive_buffers_ready", "first_packet_ready",
                 "rx_last_ready", "receive_final_PIPE_ALL_end"]
        ticks = ["receive_packet_poll_accum_cycles", "receive_load_consume_submit_accum_cycles"]
        counts = ["rdma_payload_bytes", "rdma_wqes", "quantized_rows", "expanded_rows", "mirror_rows",
                  "fm_payload_bytes", "clos_payload_bytes", "mirror_payload_bytes", "self_payload_bytes"]
    else:
        marks = ["push_begin", "push_end", "route_post", "route_arrive", "first_wqe", "last_wqe",
                 "fm_first", "fm_last", "clos_first", "clos_last", "partial_begin", "partial_end",
                 "quiet_begin", "quiet_end", "source_begin", "output_done", "member_ready_first",
                 "member_ready_last", "remote_ready_first", "remote_ready_last", "partial_send_first",
                 "partial_send_last", "final_first_token", "final_last_token"]
        marks += [prefix + str(i) for prefix in ("member_seen", "half_sent", "half_seen", "subtotal_post",
                                                 "subtotal_seen", "final_end") for i in range(8)]
        ticks = ["route_wait_ticks", "encode_ticks", "member_poll_ticks", "half_wait_ticks",
                 "final_poll_ticks", "udma_quiet_ticks"]
        counts = ["rdma_packets", "cross_host_rdma_bytes", "clos_bytes", "fm_bytes", "udma_rows",
                  "udma_batches", "udma_bytes", "udma_quiets", "packed_members", "raw_members",
                  "packed_returns", "raw_returns", "merged_returns", "partial_tokens", "final_tokens"]
    if "udma_first_submit" in fields:
        marks += ["udma_first_submit", "udma_last_submit"]
        ticks.append("udma_issue_ticks")
        if dispatch:
            marks += ["udma_quiet_begin", "udma_quiet_end"]
            ticks += ["directory_wait_ticks"]
            counts += ["udma_batches", "udma_expert_rows", "udma_mirror_runs", "directory_prefetches"]
        else:
            marks += ["helper_begin", "helper_end"]
            if "udma_quiet_begin" in fields:
                marks += ["udma_quiet_begin", "udma_quiet_end"]
            ticks += ["helper_wait_ticks", "stage_fence_ticks", "reuse_ticks"]
            counts += ["local_rows", "encoder_rows", "expert_read_bytes", "local_mte_bytes", "helper_rows"]
    overlap = "scatter_read_end_or_prefix_steps" in fields
    if dispatch and "stripe_poll_begin" in fields:
        marks += ["stripe_poll_begin", "paired_first_tile", "paired_last_tile", "mirror_remote_tail_arrive"]
        ticks.append("marker_wait_ticks")
        counts += ["stripe_probes", "udma_requests"]
    samples = trace["samples"]
    if len(samples) < tail:
        raise ValueError(f"Incomplete trace in {path}")
    for iteration, raw in enumerate(samples[-tail:], len(samples) - tail):
        records = [dict(zip(fields, row)) for row in raw]
        origin = min(row[begin] for row in records)
        last = max(row[end] for row in records)
        for core, row in enumerate(records):
            if row["magic"] != layout["magic"] or row[end] < row[begin] or not row[begin]:
                raise ValueError(f"Invalid stage record in {path}, sample {iteration}, core {core}")
            if dispatch:
                role = "receive" if core >= len(records) // 2 else "stripe" if core < 8 else "expand"
            else:
                role = ("remote_reduce", "remote_half", "local_half", "final", "scatter")[row["role"]]
            if dispatch and role == "receive" and "stripe_poll_begin" in fields:
                # The receive side uses words 96..107 for task diagnostics.
                # These are neither queue timestamps nor traffic counters.
                for name in fields[96:108]:
                    row[name] = 0
            if dispatch and "mirror_remote_tail_arrive" in fields:
                sender = role != "receive"
                row["paired_last_tile"] = row[fields[30]] if sender else 0
                row["marker_wait_ticks"] = row[fields[31]] if sender else 0
                row["udma_requests"] = row[fields[37]] if sender else 0
            out = dict(bs=batch, rank=trace["rank"], iteration=iteration, core=core, role=role,
                       last_core=int(row[end] == last), entry_cycle=row[begin],
                       start_us=(row[begin] - origin) / cycles, end_us=(row[end] - origin) / cycles)
            for key in marks:
                out[key + "_us"] = (row[key] - origin) / cycles if row[key] else ""
            if not dispatch and "udma_quiet_begin" in fields:
                for i in range(8):
                    arrival = f"member_seen{i}_us"
                    out[f"member_submit{i}_us"] = out[arrival] if role == "scatter" else ""
                    if role == "scatter":
                        out[arrival] = ""
            for key in ticks:
                out[key + "_us"] = row[key] / cycles
            for key in counts:
                out[key] = row[key]
            if not dispatch and "udma_wqes" in fields:
                scatter = role == "scatter"
                # Scatter and remote reducers reuse the same trace words.
                for name, source in (("launch_rows", "merged_returns"), ("late_helper_rows", "raw_returns"),
                                     ("streamed_rows", "packed_returns")):
                    out[name] = row[source] if scatter else 0
                    if scatter:
                        out[source] = 0
                for edge in ("first", "last"):
                    source = f"partial_send_{edge}_us"
                    out[f"streamed_{edge}_us"] = out[source] if scatter else ""
                    if scatter:
                        out[source] = ""
                half = role in ("remote_half", "local_half")
                out["half_packed"] = row["total_rows"] if half else 0
                out["half_raw"] = row["members_pushed"] if half else 0
                out["half_single"] = (row["partial_tokens"] - out["half_packed"] - out["half_raw"]) if half else 0
                out["half_payload_bytes"] = row["clos_bytes"] - 32 * row["partial_tokens"] if half else 0
                out["half_multimember_bytes"] = 6144 * out["half_packed"] + (8192 // slices(batch)) * out["half_raw"]
                out["udma_wqes"] = row["udma_wqes"]
                out["member_rows"] = row["members_pushed"] if role == "scatter" else 0
                out["scatter_peer"] = ((trace["rank"] & ~7) | ((trace["rank"] + core) & 7)
                                       if role == "scatter" and row["total_rows"] > 384 else "")
                if overlap:
                    final = scatter or role == "final"
                    def stamp(name):
                        return (row[name] - origin) / cycles if row[name] else ""
                    out["index_end_us"] = stamp("partial_end") if scatter else ""
                    out["shared_index_bytes"] = row["partial_begin"] if scatter else 0
                    out["incremental_steps"] = row["scatter_read_end_or_prefix_steps"] if not final else 0
                    out["prefix_consumed"] = row["half_sent0" if scatter else "packed_members"]
                    out["frame_consumed"] = row["half_sent1" if scatter else "raw_members"]
                    out["early_local_inputs"] = row["partial_tokens"] if final else 0
                    out["first_local_fold_us"] = stamp("partial_first_token") if final else ""
                    out["second_slot_fold_us"] = stamp("partial_last_token") if final else ""
                    out["helper_final_tokens"] = row["final_tokens"] if scatter else 0
                    out["dense_payload_bytes"] = 512 * row["half_sent2"] if scatter else 0
                    out["dense_map_bytes"] = row["half_sent3"] if scatter else 0
                    out["return_payload_bytes"] = row["half_sent4"] if role == "remote_reduce" else 0
                    out["routes_ready_us"] = stamp("half_sent5") if role == "remote_reduce" else ""
                    if not half:
                        for i in range(6):
                            out[f"half_sent{i}_us"] = ""
                    out["helper_first_publish_us"] = stamp("partial_send_first") if row["helper_begin"] else ""
                    if row["helper_begin"]:
                        out["streamed_first_us"] = ""
                        out["scatter_peer"] = ""
                        out["role"] = "compressor"
                    if scatter:
                        out["partial_begin_us"] = out["partial_end_us"] = ""
                        for i in range(8):
                            out[f"member_seen{i}_us"] = stamp(f"subtotal_post{i}")
                            out[f"subtotal_post{i}_us"] = ""
                    else:
                        out["packed_members"] = out["raw_members"] = 0
                    if final:
                        out["partial_tokens"] = 0
                        out["partial_first_token_us"] = out["partial_last_token_us"] = ""
                    out["half_merged_runs"] = row["merged_returns"] if half else 0
                    if half:
                        out["half_multimember_bytes"] = row["raw_returns"]
                        out["raw_returns"] = out["merged_returns"] = 0
            yield out


def write_rows(path, rows):
    with path.open("w", newline="") as stream:
        writer = None
        for row in rows:
            if writer is None:
                writer = csv.DictWriter(stream, fieldnames=list(row))
                writer.writeheader()
            writer.writerow(row)
        if writer is None:
            raise ValueError(f"No rows for {path}")


def dispatch_tails(path):
    """Rank-local observations. Never subtract clocks from different ranks."""
    with path.open(newline="") as stream:
        batches = groupby(csv.DictReader(stream), lambda r: (r["bs"], r["rank"], r["iteration"]))
        for (bs, rank, iteration), records in batches:
            rows = list(records)
            paired = [r for r in rows if r["paired_stripe_arrive_us"]]
            mirror = [r for r in rows if r["mirror_remote_arrive_us"]]
            receivers = [r for r in rows if r["role"] == "receive"]

            def latest(group, field):
                return max((float(r[field]) for r in group if r.get(field)), default="")

            last = max(rows, key=lambda r: float(r["end_us"]))
            out = dict(bs=bs, rank=rank, iteration=iteration, last_core=last["core"],
                       mirror_last=int(last in mirror), end_us=last["end_us"],
                       paired_seen_us=latest(paired, "paired_stripe_arrive_us"),
                       first_tile_post_us=latest(paired, "paired_first_tile_us"),
                       prepack_end_us=latest(rows, "prepack_end_us"),
                       quantized_rows=sum(int(r["quantized_rows"]) for r in rows),
                       prepack_workers=sum(int(r["quantized_rows"]) > 0 for r in rows),
                       stripe_ready_us=latest(rows, "stripe_ready_us"),
                       last_rdma_post_us=latest(rows, "rdma_last_post_us"),
                       receive_count_end_us=latest(receivers, "recv_count_end_us"),
                       receive_buffers_ready_us=latest(receivers, "receive_buffers_ready_us"),
                       last_tile_post_us=latest(paired, "paired_last_tile_us"),
                       paired_submit_us=latest(paired, "udma_last_submit_us"),
                       mirror_seen_us=latest(mirror, "mirror_remote_arrive_us"),
                       mirror_tail_seen_us=latest(mirror, "mirror_remote_tail_arrive_us"),
                       mirror_submit_us=latest(mirror, "udma_last_submit_us"),
                       mirror_quiet_us=latest(mirror, "udma_quiet_end_us"),
                       mirror_end_us=latest(mirror, "end_us"), receive_end_us=latest(receivers, "end_us"))
            if mirror and out["mirror_submit_us"] != "":
                # Freeze other cores. This estimates exposed tail, not the
                # benefit of cancelling a required completion mechanism.
                other = latest([r for r in rows if not r["mirror_remote_arrive_us"]], "end_us")
                out["after_submit_exposed_us"] = max(0., float(last["end_us"]) - max(other, out["mirror_submit_us"]))
            else:
                out["after_submit_exposed_us"] = ""
            for label, group in (("paired", paired), ("mirror", mirror)):
                for name in ("marker_wait_ticks_us", "directory_wait_ticks_us", "udma_issue_ticks_us"):
                    out[f"{label}_{name}"] = latest(group, name)
                for name in ("udma_requests", "udma_batches"):
                    out[f"{label}_{name}"] = sum(int(r[name]) for r in group if r.get(name))
            yield out


def report(root, summary_csv="r20_summary.csv"):
    data = json.loads((root / "summary.json").read_text())
    if data["world_size"] != 32 or data["status"] != "completed":
        raise ValueError("Expected a complete EP32 run")
    summary, iterations, cache = [], [], []
    for op in ("dispatch", "combine"):
        def rows():
            for result in data["results"]:
                bs = result["config"]["B"]
                clean, staged = result[op], result[op + "_stages"]
                base = root / f"case_{result['case_id']:05d}" / result["route"] / "clock_graph" / op
                if result["correctness"] != "passed":
                    raise ValueError(f"Missing accuracy check for BS{bs}")
                modes = [("clean", clean), ("stages", staged)]
                if op == "combine" and "combine_unflushed" in result:
                    modes.append(("unflushed", result["combine_unflushed"]))
                timings = {}
                for kind, perf in modes:
                    if len(perf["ranks"]) != 32 or any(len(r["kernel_us"]) != 10 for r in perf["ranks"]):
                        raise ValueError("Expected ten samples on each of 32 ranks")
                    samples = [r["kernel_us"] for r in perf["ranks"]]
                    for i, values in enumerate(zip(*samples)):
                        iterations.append(dict(bs=bs, operation=op, mode=kind, iteration=i, selected=int(i >= 5),
                                               mean_us=mean(values), fastest_us=min(values), slowest_us=max(values)))
                    means = [mean(times[-5:]) for times in samples]
                    timings[kind] = mean(means)
                    summary.append(dict(bs=bs, operation=op, mode=kind, mean_us=mean(means),
                                        fastest_us=min(means), slowest_us=max(means),
                                        spread_us=max(means)-min(means)))
                if "unflushed" in timings:
                    cold, hot = timings["clean"], timings["unflushed"]
                    delta = cold - hot
                    flagged = (delta > 5 and delta > 0.2 * hot) or (bs in (1, 32) and delta > 3)
                    cache.append(dict(bs=bs, cold_us=cold, unflushed_us=hot, delta_us=delta,
                                      delta_pct=100 * delta / hot, investigate=int(flagged)))
                for rank in range(32):
                    path = base / f"rank_{rank:03d}"
                    if not all((directory / "cache.json").is_file() for directory in (path, path / "stages")):
                        raise ValueError(f"Missing cache evidence in {path}")
                    yield from core_rows(path / "stages/stages_00.json", op, bs, 5)
        write_rows(root / f"{op}_cores.csv", rows())
    write_rows(root / "dispatch_tail.csv", dispatch_tails(root / "dispatch_cores.csv"))
    write_rows(root / summary_csv, summary)
    write_rows(root / "iterations.csv", iterations)
    if cache:
        write_rows(root / "combine_cache.csv", cache)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Merged run directory holding rank 0 through 31")
    parser.add_argument("--summary-csv", default="r20_summary.csv")
    args = parser.parse_args()
    report(args.root, args.summary_csv)
