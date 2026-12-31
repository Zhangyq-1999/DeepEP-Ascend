"""Summarize EP32 cold graph timings and core timelines from both hosts."""

import argparse
import csv
import json
from itertools import groupby
from pathlib import Path
from statistics import mean


def slices(batch):
    return 8 if batch == 1 else 4 if batch == 2 else 2 if batch <= 4 else 1


def mixed_returns(out, row, role, core, cores, stamp, remote_first):
    """Decode the EP32 mixed workers without double-counting an SQ or a send."""
    qp = role == "remote_reduce"
    resident = role in ("remote_half", "local_half")
    late = cores == 56 and 40 <= core < 56 and row["bs"] >= 256
    early = remote_first and cores == 56 and 24 <= core < 32 and row["bs"] >= 256
    mixed = resident or late or early
    feed = row["route_post"] if mixed else 0
    relay = "remote" if 8 <= core < 16 or 40 <= core < 48 else "local"
    out.update(
        feed_packed=feed & 0xffffffff, feed_raw=feed >> 32,
        feed_first_us=stamp("first_wqe") if mixed else "",
        feed_last_us=stamp("last_wqe") if mixed else "",
        role_switches=row["rdma_packets"] if mixed else 0,
        bypass_runs=row["quiet_begin"] if mixed else 0,
        qp_wave_bypasses=row["half_sent0"] if qp else 0,
        qp_assisted_rows=row["half_sent1"] if qp else 0,
        qp_probe_count=row["half_sent2"] if qp else 0,
        qp_live_probes=row["half_sent3"] if qp else 0,
        final_ahead_tokens=row["partial_tokens"] >> 32,
        early_local_inputs=(row["partial_tokens"] >> (16 if resident else 0)) & 65535,
        first_local_fold_us=stamp("partial_first_token"),
        second_slot_fold_us=stamp("partial_last_token"),
        helper_final_tokens=row["final_tokens"] if role != "final" else 0,
        relay_role="early_feed" if early else relay if mixed else "",
    )
    if remote_first:
        # The high word counts successful slot observations, not unique inputs.
        snapshots = row["same_host_peer_mte_bytes"] if core < 32 else 0
        sender = 32 <= core < 40 and cores == 56
        out.update(
            window_probes=snapshots & 0xffffffff,
            window_ready_slots=snapshots >> 32,
            remote_helper_candidates=row["half_sent0"] if sender else 0,
        remote_helper_packed=row["half_sent1"] if sender else 0,
        remote_helper_late=row["half_sent6"] if sender else 0,
        remote_member_last_submit_us=stamp("half_sent4") if sender else "",
            local_member_first_submit_us=stamp("half_sent5") if sender else "",
        )
    # Member reads on mixed cores may belong to either role. The two
    # completion edges above identify the interval for prepared runs.
    for i in range(8):
        out.pop(f"feed_seen{i}_us", None)
    if mixed:
        out["route_post_us"] = out["quiet_begin_us"] = ""
        out["first_wqe_us"] = out["last_wqe_us"] = ""
        out["cross_host_rdma_bytes"] = out["rdma_packets"] = 0
    out["partial_first_token_us"] = out["partial_last_token_us"] = ""
    if late:
        counts = row["cross_host_rdma_bytes"]
        out["half_packed"] = counts & 65535
        out["half_raw"] = (counts >> 16) & 65535
        out["half_multimember_bytes"] = counts >> 32
        out["partial_tokens"] = row["half_sent4"] & 0xffffffff
        out["half_payload_bytes"] = row["half_sent4"] >> 32
        for i in range(5, 8):
            out[f"half_sent{i}_us"] = stamp(f"half_sent{i}")
    elif resident:
        out["partial_tokens"] = row["partial_tokens"] & 65535
        out["half_payload_bytes"] = row["clos_bytes"] - 32 * out["partial_tokens"]
    else:
        out["partial_tokens"] = 0
    out["half_single"] = out["partial_tokens"] - out["half_packed"] - out["half_raw"]


def direct_returns(out, row, role, core, cores, stamp, cycles, embedded=False):
    """R33 reuses the 128-word ABI. Interpret each word only for its writer."""
    qp = role == "remote_reduce"
    scatter = role == "scatter"
    sender = scatter and 32 <= core < 40
    late = scatter and cores == 56 and core >= 40
    remote = role == "remote_half" or (qp and cores == 56)
    local = role == "local_half" or late
    half = remote or local
    mixed = row["route_post"] if late else 0
    stats = row["cross_host_rdma_bytes"] if late else 0
    probes = row["same_host_peer_mte_bytes"] if not scatter else 0
    member_reads = row["last_wqe" if scatter else "raw_members"]
    progress = row["scatter_read_end_or_prefix_steps"] if not scatter else 0
    folds = row["expert_read_bytes"] if qp else 0
    runs = row["helper_rows"] if qp else 0
    sizes = [(runs >> (16 * i)) & 65535 for i in range(3)]
    payload = row["push_begin"] if qp else 0
    out.update(
        direct_qp=int(qp), relay_role="remote" if remote else "local" if local else "",
        route_exchange=int(qp and bool(row["route_post"])),
        routes_ready_us=stamp("route_arrive"), return_payload_bytes=payload,
        return_runs_1=sizes[0], return_runs_2=sizes[1], return_runs_3=sizes[2],
        return_nonadjacent_runs=runs >> 48,
        return_avg_bytes=payload / sum(sizes) if sum(sizes) else "",
        return_max_post_gap_us=row["reuse_ticks"] / cycles if sum(sizes) > 1 else "",
        roce_submit_ticks_us=row["udma_issue_ticks"] / cycles if qp else 0,
        window_probes=probes & 0xffffffff, window_ready_slots=probes >> 32,
        remote_helper_candidates=row["half_sent0"] if sender else 0,
        remote_helper_packed=row["half_sent1"] if sender else 0,
        remote_helper_late=row["half_sent6"] if sender else 0,
        remote_member_last_submit_us=stamp("half_sent4") if sender else "",
        local_member_first_submit_us=stamp("half_sent5") if sender else "",
        local_w0_scatter_end_us=stamp("half_sent7") if sender else "",
        solo_rows=(row["rdma_packets"] & 65535) // (1 if embedded else 2) if scatter else 0,
        solo_payload_bytes=row["rdma_packets"] >> 32 if scatter else 0,
        solo_sqs=(row["rdma_packets"] >> 16) & 65535 if scatter else 0,
        solo_first_us=stamp("partial_send_first") if scatter and row["rdma_packets"] else "",
        solo_last_us=stamp("partial_send_last") if scatter and row["rdma_packets"] else "",
        gap34_choose_us=row["udma_first_submit"] / cycles if qp and sum(sizes) >= 4 else "",
        gap34_relay_us=row["udma_last_submit"] / cycles if qp and sum(sizes) >= 4 else "",
        final_half_seen7_us=stamp("half_seen7" if scatter else "expert_first_read"),
        prefix_consumed=row["first_wqe" if scatter else "packed_members"],
        frame_consumed=member_reads & 0xffffffff, ordered_dense_reads=member_reads >> 32,
        incremental_steps=progress & 65535,
        mixed_owners=folds & 65535, paired_halves=(folds >> 16) & 65535,
        resumed_owners=(folds >> 32) & 65535, held_complete=(folds >> 48) & 65535,
        owner_prefetches=(progress >> 16) & 65535, relay_prefetches=(progress >> 32) & 65535,
        prefetch_ready=(progress >> 48) & 65535,
        early_local_inputs=(row["partial_tokens"] >> (0 if scatter else 16)) & 65535,
        final_ahead_tokens=row["partial_tokens"] >> 32, helper_final_tokens=row["final_tokens"],
        first_local_fold_us=stamp("partial_first_token"), second_slot_fold_us=stamp("partial_last_token"),
        partial_tokens=(mixed & 0xffffffff) if late else (row["partial_tokens"] & 65535 if half else 0),
        half_payload_bytes=mixed >> 32 if late else row["local_rows"] if half else 0,
        half_multimember_bytes=stats >> 32 if late else row["encoder_rows"] if half else 0,
        half_packed=stats & 65535 if late else row["total_rows"] if half else 0,
        half_raw=(stats >> 16) & 65535 if late else row["members_pushed"] if half else 0,
        half_merged_runs=row["merged_returns"] if late else 0,
        dense_payload_bytes=512 * row["half_sent2"] if sender else 0,
        dense_map_bytes=row["half_sent3"] if sender else 0,
        helper_first_publish_us=stamp("partial_send_first") if row["helper_begin"] else "",
    )
    out["half_single"] = out["partial_tokens"] - out["half_packed"] - out["half_raw"]
    out["partial_first_token_us"] = out["partial_last_token_us"] = ""
    if qp:
        out["expert_read_bytes"] = 0
        out["udma_first_submit_us"] = out["udma_last_submit_us"] = ""
        out["push_begin_us"] = out["push_end_us"] = ""
        out["udma_issue_ticks_us"] = out["reuse_ticks_us"] = out["helper_rows"] = 0
    if not scatter:
        out["local_rows"] = out["encoder_rows"] = out["packed_members"] = out["raw_members"] = 0
    else:
        out["first_wqe_us"] = out["last_wqe_us"] = out["partial_begin_us"] = out["partial_end_us"] = ""
        out["route_post_us"] = ""
        out["rdma_packets"] = (1 if embedded else 2) * out["solo_rows"]
        out["cross_host_rdma_bytes"] = out["solo_payload_bytes"] + (0 if embedded else out["solo_rows"] * 32)
        if out["solo_rows"]:
            out["streamed_first_us"] = out["streamed_last_us"] = ""
        if row["helper_begin"] or out["shared_index_bytes"]:
            out["role"] = "compressor" if row["helper_begin"] else "index"
            out["launch_rows"] = 0  # This word counts local half merges on these cores.
            out["scatter_peer"] = out["streamed_first_us"] = ""
    for i in range(8):
        out[f"half_sent{i}_us"] = stamp(f"half_sent{i}") if half else ""
        if scatter:
            out[f"member_seen{i}_us"] = stamp(f"subtotal_post{i}")
            out[f"subtotal_post{i}_us"] = ""


# Gather and scatter are disjoint. Decode the Gather-only record before
# normalizing timestamps so the packed bits never count as FM traffic.
RETURN_SLOTS = (
    "helper_begin", "helper_end", "udma_quiet_begin", "udma_quiet_end",
    "helper_wait_ticks", "udma_wqes", "fm_bytes", "udma_batches",
    "udma_rows", "udma_quiets", "udma_quiet_ticks", "fm_first",
    "fm_last", "clos_first", "clos_last", "udma_bytes",
)


def decode_posts(row, cycles, origin, bs, rank, iteration, qp):
    unit = 16 / cycles
    base = (row["init_done"] - origin) / cycles
    previous = None
    for seq, name in enumerate(RETURN_SLOTS):
        word, row[name] = row[name] & ((1 << 64) - 1), 0
        if not word:
            continue
        at = word & 131071
        payload = ((word >> 17) & 1023) * 32
        prepare, wait, issue = (word >> 27) & 8191, (word >> 40) & 2047, (word >> 51) & 2047
        post = base + at * unit
        yield dict(bs=bs, rank=rank, iteration=iteration, qp=qp, seq=seq,
                   wave=((row.get("push_end", 0) >> (4 * seq)) & 15) - 1 if not row.get("route_post") else -1,
                   gap_us=post - previous if previous is not None else "",
                   before_prepare_us=post - previous - (prepare + issue) * unit if previous is not None else "",
                   rows=word >> 62, payload_bytes=payload, post_us=post,
                   prepare_begin_us=post - (prepare + issue) * unit, issue_begin_us=post - issue * unit,
                   prepare_us=prepare * unit, codec_stall_us=wait * unit, issue_us=issue * unit,
                   clipped=int(at == 131071 or prepare == 8191 or wait == 2047 or issue == 2047))
        previous = post


def match_relay_pairs(posts, cores):
    # For a long source the other half keeps the same core number as
    # the RoCE owner. Match by identity, never by clocks across ranks.
    masks = {(int(r["bs"]), int(r["rank"]) ^ 8, int(r["iteration"]), int(r["core"])):
             int(r["relay_pair_waves"]) for r in cores
             if "relay_pair_waves" in r and r["role"] == "remote_reduce"}
    if not masks:
        return
    for p in posts:
        bits = masks.get((p["bs"], p["rank"], p["iteration"], p["qp"]))
        wave = p["wave"]
        p["from_relay_pair"] = (bits >> wave) & 1 if bits is not None and 0 <= wave < 8 else ""


def supply_report(posts):
    """A work-conserving 25 GB/s payload model across all QPs on one card.

    The device API does not expose NIC SQ occupancy. Only modeled gaps
    between posts are charged, never the initial wait or the final drain.
    """
    for key, group in groupby(posts, lambda p: (p["bs"], p["rank"], p["iteration"])):
        ordered = sorted(group, key=lambda p: p["post_us"])
        first, last = ordered[0]["post_us"], ordered[-1]["post_us"]
        finish = previous = first
        payload = 0
        total = sum(p["payload_bytes"] for p in ordered)
        starts, ends, quartiles = {}, {}, []
        # Submitted payload per 20 us bin, not link throughput. Keep
        # sparse point-to-point returns separate from paired Gather.
        traffic = {f"posted_{t}_{t+20}_bytes": 0 for t in range(0, 300, 20)}
        longest = idle = idle_to_q1 = gap = 0.0
        peak = ordered[0]
        row_quartiles, row_count = [], 0
        total_rows = sum(p["rows"] for p in ordered)
        wait = prepare = issue = 0.0
        for p in ordered:
            now = p["post_us"]
            start = int(now // 20) * 20
            if 0 <= start < 300:
                traffic[f"posted_{start}_{start+20}_bytes"] += p["payload_bytes"]
            gap = max(gap, now - previous)
            starved = max(0.0, now - finish)
            if starved > longest:
                peak, longest = p, starved
            idle += starved
            if not row_quartiles:
                idle_to_q1 += starved
            # Only the next QP's own interval. Other producers can be
            # working concurrently. Exposed VF waits are nested in prepare.
            issue += min(starved, p["issue_us"])
            prepare += min(max(0.0, starved - p["issue_us"]), p["prepare_us"])
            wait += p["codec_stall_us"]
            starts.setdefault(p["qp"], now)
            ends[p["qp"]] = now
            row_count += p["rows"]
            while len(row_quartiles) < 3 and 4 * row_count >= total_rows * (len(row_quartiles) + 1):
                row_quartiles.append(now)
            payload += p["payload_bytes"]
            while len(quartiles) < 3 and 4 * payload >= total * (len(quartiles) + 1):
                quartiles.append(now)
            finish = max(now, finish) + p["payload_bytes"] / 25000.0
            previous = now
        if "from_relay_pair" in ordered[0]:
            # Two successive single posts from one pair count as one split.
            matched = [p for p in ordered if p["from_relay_pair"] == 1]
            traffic["relay_pairs_merged"] = sum(p["rows"] == 2 for p in matched)
            traffic["relay_pairs_split"] = len({(p["qp"], p["wave"]) for p in matched if p["rows"] == 1})
        yield dict(bs=key[0], rank=key[1], iteration=key[2], active_qps=len(starts),
                   **traffic, all_active_started_us=max(starts.values()), first_qp_span_us=max(starts.values()) - first,
                   last_qp_span_us=last - min(ends.values()),
                   payload25_post_us=quartiles[0], payload50_post_us=quartiles[1], payload75_post_us=quartiles[2],
                   rows25_post_us=row_quartiles[0], rows50_post_us=row_quartiles[1], rows75_post_us=row_quartiles[2],
                   runs=len(ordered), rows=total_rows, payload_bytes=payload,
                   first_post_us=first, last_post_us=last, max_card_post_gap_us=gap,
                   prep_core_us=sum(p["prepare_us"] for p in ordered), codec_stall_core_us=wait,
                   issue_core_us=sum(p["issue_us"] for p in ordered),
                   model_service_us=payload / 25000.0, model_idle_us=idle, model_max_idle_us=longest,
                   model_idle_to_rows25_us=idle_to_q1, model_idle_after_rows25_us=idle - idle_to_q1,
                   idle_overlap_next_prep_us=prepare, idle_overlap_next_issue_us=issue,
                   max_idle_next_qp=peak["qp"] if longest else "", max_idle_end_us=peak["post_us"] if longest else "",
                   clipped_runs=sum(p["clipped"] for p in ordered))


def core_rows(path, operation, batch, tail, posts=None):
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
        marks += ["stripe_poll_begin", "paired_mirror_post", "local_mirror_post"]
        counts += ["stripe_probes", "udma_requests"]
    if dispatch and "route_first_post" in fields:
        marks += ["route_first_post", "stream_first_arrive", "stream_last_arrive", "mirror_first_post",
                  "rx_last_output"]
        marks += [name.format(i) for i in range(3) for name in
                  ("rdma_phase{}_post", "quant_phase{}_ready", "phase{}_ticket_issue")]
        counts += ["route_directory_bytes", "stream_probes", "stream_chunks"]
    if dispatch and "pair_count_post" in fields:
        marks += ["pair_count_post", "pair_count_forward"]
        counts += ["pair_count_bytes"]
    if dispatch and "udma_request_bytes" in fields:
        counts += ["udma_request_bytes", "contiguous_merges", "sge_candidates"]
    if dispatch and "sge_wqes" in fields:
        counts += ["sge_wqes", "sge_rows"]
    if dispatch and layout.get("direct_stripes"):
        marks += ["paired_route_seen", "direct_fanout_end"]
        counts.append("local_route_bytes")
        ticks += [f"fold_issue{i}_ticks" for i in range(4)]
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
                # The flag comes from the actual kernel role, even on unequal batches.
                joint = layout.get("joint_receive") and bool(row[fields[49]] & 256)
                receiver = joint or role == "receive"
                # Shared-frame tickets carry a source mode and group size.
                frame = row[fields[49]] if layout.get("joint_receive") else 0
                mode = (frame >> 30) & 3
            else:
                role = ("remote_reduce", "remote_half", "local_half", "final", "scatter")[row["role"]]
            if layout.get("return_supply") and role == "remote_reduce" and len(records) == 56:
                run = list(decode_posts(row, cycles, origin, batch, trace["rank"], iteration, core))
                if posts is not None:
                    if (sum(p["payload_bytes"] for p in run) != row["push_begin"] or
                            sum(p["rows"] for p in run) != row["packed_returns"] + row["raw_returns"]):
                        raise ValueError(f"Inconsistent RoCE trace in {path}, sample {iteration}, QP {core}")
                    if layout.get("ready_pairs") and (
                        len(run) != row["rdma_packets"]
                        or (run and core < layout.get("prime_qps", 32) and run[0]["rows"] != 1)
                        or (batch < 256 and any(p["rows"] != 1 for p in run))
                        or any(p["rows"] not in (1, 2) for p in run)
                        or sum(p["rows"] == 2 for p in run) != (row["helper_rows"] >> 16) & 65535
                    ):
                        raise ValueError(f"Inconsistent ready pair counts in {path}, sample {iteration}, QP {core}")
                    posts.extend(run)
            if dispatch and role == "receive" and "stripe_poll_begin" in fields:
                # The receive side uses words 96..107 for task diagnostics.
                # These are neither queue timestamps nor traffic counters.
                first = 89 if layout.get("direct_stripes") else 96
                if mode and joint and 40 <= core < 56:
                    first = 96  # These cores also publish folds / paired counts.
                for name in fields[first:108]:
                    row[name] = 0
            if dispatch and "paired_mirror_post" in fields:
                sender = role != "receive"
                row["local_mirror_post"] = row[fields[30]] if sender and not joint else 0
                row["udma_requests"] = row[fields[26 if joint else 37]] if sender else 0
            out = dict(bs=batch, rank=trace["rank"], iteration=iteration, core=core, role=role,
                       last_core=int(row[end] == last), entry_cycle=row[begin],
                       start_us=(row[begin] - origin) / cycles, end_us=(row[end] - origin) / cycles)
            if not dispatch and "first_relay_frame" in fields:
                # R48 uses the empty begin word and the upper bits of
                # disjoint per-role counters. Keep R43..R47 archives readable.
                seen = row["first_relay_frame"]
                row["quiet_begin"] = 0
                misses = 0
                if role == "remote_reduce" and len(records) == 56:
                    misses = row["merged_returns"] & ((1 << 64) - 1)
                    row["merged_returns"] &= 65535
                out.update(w0_relay_member_misses=(misses >> 16) & 65535,
                           w0_owner_member_misses=(misses >> 32) & 65535, w0_half_misses=misses >> 48)
                tx = row["local_mte_bytes"]
                row["local_mte_bytes"] &= 0xffffffff
                scatter = role == "scatter"
                frame_key = "last_wqe" if scatter else "raw_members"
                frames = row[frame_key]
                row[frame_key] &= 0x0000ffff0000ffff
                prefix = row["packed_members"] if not scatter else 0
                leads = row["packed_returns"] >> 32 if scatter else 0
                if scatter:
                    row["packed_returns"] &= 0xffffffff
                else:
                    row["packed_members"] &= 65535
                if layout.get("relay_pair_waves"):
                    pairs = (frames >> 56) & 255
                    out.update(relay_pair_waves=pairs, relay_pair_batches=bin(pairs).count("1"))
                out.update(witness_sent=(tx >> 32) & 65535, witness_escapes=(tx >> 48) & 65535,
                           witness_received=(frames >> 16) & 65535, relay_frame_rows=(frames >> 48) & 255,
                           first_relay_frame_us=(seen - origin) / cycles if seen else "",
                           remote_map_leads=leads, remote_prefix_reads=(prefix >> 48) & 65535,
                           lookahead_windows=(prefix >> 16) & 65535, lookahead_hits=(prefix >> 32) & 65535)
            if not dispatch and layout.get("short_probes"):
                # Only wave 0 can produce output for <=32 local tokens. In
                # those launches the remaining seven words describe probes.
                short = [0] * 7
                if batch <= 32:
                    for i in range(7):
                        key = f"final_end{i + 1}"
                        short[i], row[key] = row[key], 0
                out.update(short_polls=short[0], short_inputs=short[1])
                labels = ("short_first_probe", "short_owner_ready", "short_half_ready")
                if layout.get("split_member_posts"):
                    if layout.get("relay_priority"):
                        held = short[5] if role == "remote_reduce" else 0
                        out["short_owner_held_us"] = (held - origin) / cycles if held else ""
                        if held:
                            short[5] = 0
                    labels += ("relay_member_post", "direct_member_post")
                else:
                    out.update(short_forwarded=short[5], short_prefetches=short[6])
                for key, value in zip(labels, short[2:]):
                    out[key + "_us"] = (value - origin) / cycles if value else ""
            for key in marks:
                out[key + "_us"] = (row[key] - origin) / cycles if row[key] else ""
            if not dispatch and "udma_quiet_begin" in fields:
                for i in range(8):
                    arrival = f"member_seen{i}_us"
                    out[f"member_submit{i}_us"] = out[arrival] if role == "scatter" else ""
                    if role == "scatter":
                        out[arrival] = ""
            if dispatch and layout.get("inline_prefix"):
                out["inline_prefix_rows"] = int(receiver and row[fields[12]] == 1)
                out["receive_tasks"] = row[fields[37]] if receiver else 0
            if dispatch and layout.get("joint_receive"):
                helper = layout.get("fanout32") and (36 <= core < 40 or (mode and joint and core >= 48))
                dual = row[fields[62]] if role != "receive" or helper else 0
                ahead = row[fields[48]] if joint else 0
                out.update(rx_participant=int(receiver), rx_initial_groups=frame & 255 if joint else "",
                           rx_layout=("legacy", "mixed", "shared", "unknown")[mode],
                           inline_map=int(bool(mode and frame & 512)),
                           count_reads=(frame >> 10) & 65535 if mode else 0,
                           frame_map_rows=(frame >> 32) & 0x1ffff if mode else 0,
                           spill_quads=(frame >> 49) & 63 if mode else 0,
                           paired_count_worker=int(bool(mode and joint and 40 <= core < 48)),
                           local_fold_worker=int(bool(mode and joint and 48 <= core < 56)),
                           rx_early_rows=ahead >> 32, rx_prefetch_batches=ahead & 0xffffffff,
                           rx_grouped_rows=row[fields[13]] if receiver else 0,
                           rx_write_runs=row[fields[14]] if receiver else 0,
                           strided_rows=dual & 65535, peer_before_local_end=(dual >> 16) & 65535,
                           self_frame_rows=(dual >> 32) & 65535, fanout_prefetches=dual >> 48,
                           strided_first_seen_us=(row[fields[46]] - origin) / cycles if dual & 65535 else "",
                           strided_last_issue_us=(row[fields[47]] - origin) / cycles if dual & 65535 else "")
            if dispatch and layout.get("stripe_prefix") and not layout.get("joint_receive"):
                # Older layouts used the stripe owner or the mirror worker.
                first = 0 if layout.get("local_prefix_worker") else 8
                limit = 24 if layout.get("mirror_prefix") else 16
                n = row[fields[14]] if first <= core < limit else 0
                if layout.get("local_prefix_worker"):
                    # The stripe owner's probe counts the whole first
                    # window, including the prefix assigned to its peer.
                    if 8 <= core < 16 and n:
                        n -= records[core - 8][fields[14]]
                    out["prefix_helper_rows"] = n if core < 8 else 0
                    out["rx_grouped_rows"] = row[fields[13]] if role == "receive" else 0
                    out["rx_write_runs"] = row[fields[14]] if role == "receive" else 0
                out.update(prefix_fanout_rows=n,
                           prefix_fanout_seen_us=(row[fields[12]] - origin) / cycles if n else "",
                           prefix_fanout_issue_us=(row[fields[13]] - origin) / cycles if n else "")
            if dispatch and "remote_row_work" in fields:
                # Only the sharded prefix leaves words 12..14 free.
                # A task owns first + 3*i before the stripe owner's tail row.
                work = row["remote_row_work"]
                n = (work >> 8) & 15 if work < (1 << 28) else 0
                out.update(remote_first_token=work & 255 if n else "", remote_tokens=n,
                           remote_fm=(work >> 12) & 63 if n else 0, remote_clos=(work >> 18) & 63 if n else 0,
                           remote_self=(work >> 24) & 15 if n else 0,
                           remote_row_seen_us=(row["remote_row_seen"] - origin) / cycles if n else "",
                           remote_row_issue_us=(row["remote_row_issue"] - origin) / cycles if n else "")
            if dispatch and layout.get("direct_stripes"):
                # Word 30 doubles as a mirror timestamp on non-receivers.
                recv = receiver
                for name, pos in (("prefix_join_end", 27), ("prefix_ready", 29),
                                  ("prefix_loaded", 30), ("tasks_built", 31)):
                    value = row[fields[pos]] if recv else 0
                    out[name + "_us"] = (value - origin) / cycles if value else ""
                for key, pos in (("count_poll_begin", 24), ("count_poll_end", 25)):
                    val = row[fields[pos]] if recv and mode and row[fields[24]] else 0
                    out[key + "_us"] = (val - origin) / cycles if val else ""
                out["task_build_us"] = ((row[fields[31]] - row[fields[30]]) / cycles
                                        if recv and row[fields[31]] and row[fields[30]] else "")
            for key in ticks:
                out[key + "_us"] = row[key] / cycles
            for key in counts:
                out[key] = row[key]
            if dispatch and "udma_request_bytes" in fields:
                out["bytes_per_udma_request"] = (row["udma_request_bytes"] / row["udma_requests"]
                                                  if row["udma_requests"] else "")
                # Auto-reclaimed SQs already include the histogram in the device count.
                extra = not (layout.get("auto_roce") or layout.get("tail_roce")) and row["pair_count_bytes"] != 0
                out["paired_rdma_wqes"] = row["rdma_wqes"] + int(extra)
                if layout.get("embedded_count"):
                    # Old records used a separate 32 B ticket for every
                    # active QP. New records report the actual extra bytes.
                    ticket = row.get("stripe_ticket_bytes", 32 * int(row["rdma_wqes"] > 0))
                    out["stripe_ticket_bytes"] = ticket if role == "stripe" else 0
                    out["paired_wire_bytes"] = (row["rdma_payload_bytes"] + row["route_directory_bytes"] +
                                                row["pair_count_bytes"] + out["stripe_ticket_bytes"])
            if not dispatch and layout.get("wire_reference"):
                if layout.get("wire_stream"):
                    # The framed path doesn't exchange routes. Count complete
                    # register pairs separately from cross-host WRITE runs.
                    read = row["expert_first_read"] if role == "scatter" else 0
                    out["expert_first_read_us"] = (read - origin) / cycles if read else ""
                    word = row["route_wait_ticks"]
                    out.update(fused_pairs=word & 65535, single_inputs=(word >> 16) & 65535,
                               posts_after_prefetch=word >> 32, route_wait_ticks_us=0,
                               local_half_begin_us=out["member_ready_first_us"],
                               local_half_end_us=out["member_ready_last_us"])
                    out["member_ready_first_us"] = out["member_ready_last_us"] = ""
                qp = role == "remote_reduce"
                # Gather owns the timestamp slots and the two repurposed push words.
                out.update(direct_qp=int(qp), return_runs_1=row["rdma_packets"], return_runs_2=0,
                           return_payload_bytes=row["cross_host_rdma_bytes"],
                           return_max_post_gap_us=row["reuse_ticks"] / cycles if qp else 0,
                           roce_submit_ticks_us=row["udma_issue_ticks"] / cycles if qp else 0,
                           member_rows=row["members_pushed"], half_payload_bytes=row["same_host_peer_mte_bytes"],
                           half_single=row["local_mte_bytes"], partial_spills=row["merged_returns"],
                           mixed_owners=row["expert_read_bytes"] if qp else 0,
                           incremental_steps=row["scatter_read_end_or_prefix_steps"],
                           remote_member_last_submit_us=out["udma_last_submit_us"] if not qp else "",
                           local_member_first_submit_us=out["udma_first_submit_us"] if not qp else "",
                           first_local_fold_us=(row["partial_first_token"] - origin) / cycles
                           if row["partial_first_token"] else "", helper_rows=0)
                out["clos_bytes"] += out["half_payload_bytes"]
                if qp:
                    out["push_begin_us"] = out["push_end_us"] = ""
                out["udma_first_submit_us"] = out["udma_last_submit_us"] = ""
                out["expert_read_bytes"] = out["local_mte_bytes"] = out["merged_returns"] = 0
                out["reuse_ticks_us"] = out["udma_issue_ticks_us"] = 0
                yield out
                continue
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
                                       if scatter and row["udma_rows"] else "")
                if overlap:
                    final = scatter or role == "final"
                    def stamp(name):
                        return (row[name] - origin) / cycles if row[name] else ""
                    out["index_end_us"] = stamp("partial_end") if scatter else ""
                    out["shared_index_bytes"] = row["partial_begin"] if scatter else 0
                    if layout.get("overlap_returns"):
                        direct_returns(out, row, role, core, len(records), stamp, cycles, layout.get("embedded_epoch"))
                        out["borrowed_rows"] = out["member_rows"] if scatter and core < 24 else 0
                        ahead = layout.get("single_returns") and role == "remote_reduce"
                        out["return_input_prefetches"] = row["merged_returns"] if ahead else 0
                        if ahead:
                            out["merged_returns"] = 0
                        yield out
                        continue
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
                    if layout.get("return_pipeline"):
                        qp = role == "remote_reduce"
                        feeder = scatter and 40 <= core < 48 and len(records) == 56 and batch >= 256
                        runs = 0
                        for size, name in enumerate(("total_rows", "members_pushed", "local_rows"), 1):
                            number = row[name] if qp else 0
                            out[f"return_runs_{size}"] = number
                            runs += number
                        if qp:
                            out["local_rows"] = 0
                        out["return_nonadjacent_runs"] = row["helper_rows"] if qp else 0
                        if qp:
                            out["helper_rows"] = 0
                        if scatter and out["shared_index_bytes"]:
                            out["role"] = "index"
                            out["scatter_peer"] = ""
                        out["return_avg_bytes"] = out["return_payload_bytes"] / runs if runs else ""
                        out["return_max_post_gap_us"] = row["half_sent6"] / cycles if qp else ""
                        out["return_ticket_probe_us"] = row["half_sent7"] / cycles if qp else ""
                        out["feed_packed"] = row["half_sent4"] if feeder else 0
                        out["feed_raw"] = row["half_sent5"] if feeder else 0
                        out["feed_first_us"] = stamp("half_sent6") if feeder else ""
                        out["feed_last_us"] = stamp("half_sent7") if feeder else ""
                        if feeder:
                            out["scatter_peer"] = ""
                        for i in range(8):
                            out[f"feed_seen{i}_us"] = stamp(f"member_seen{i}") if feeder else ""
                    if not half:
                        for i in range(8 if layout.get("return_pipeline") else 6):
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
                    if layout.get("mixed_returns"):
                        mixed_returns(out, row, role, core, len(records), stamp, layout.get("remote_first", False))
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
            receivers = [r for r in rows if int(r.get("rx_participant", r["role"] == "receive"))]

            def latest(group, field):
                return max((float(r[field]) for r in group if r.get(field)), default="")

            last = max(rows, key=lambda r: float(r["end_us"]))
            out = dict(bs=bs, rank=rank, iteration=iteration, last_core=last["core"],
                       mirror_last=int(last in mirror), end_us=last["end_us"],
                       paired_seen_us=latest(paired, "paired_stripe_arrive_us"),
                       local_mirror_post_us=latest(rows, "local_mirror_post_us"),
                       prepack_end_us=latest(rows, "prepack_end_us"),
                       quantized_rows=sum(int(r["quantized_rows"]) for r in rows),
                       prepack_workers=sum(int(r["quantized_rows"]) > 0 for r in rows),
                       stripe_ready_us=latest(rows, "stripe_ready_us"),
                       last_rdma_post_us=latest(rows, "rdma_last_post_us"),
                       receive_count_end_us=latest(receivers, "recv_count_end_us"),
                       receive_buffers_ready_us=latest(receivers, "receive_buffers_ready_us"),
                       paired_mirror_post_us=latest(paired, "paired_mirror_post_us"),
                       paired_submit_us=latest(paired, "udma_last_submit_us"),
                       mirror_seen_us=latest(mirror, "mirror_remote_arrive_us"),
                       mirror_submit_us=latest(mirror, "udma_last_submit_us"),
                       mirror_quiet_us=latest(mirror, "udma_quiet_end_us"),
                       mirror_end_us=latest(mirror, "end_us"), receive_end_us=latest(receivers, "end_us"))
            if "tasks_built_us" in rows[0]:
                for name in ("prefix_join_end_us", "prefix_ready_us", "prefix_loaded_us", "tasks_built_us"):
                    out[name] = latest(receivers, name)
                out["max_task_build_us"] = latest(receivers, "task_build_us")
                # Compare matched cores. Subtracting two rank maxima can
                # silently compare the count time and task time of different cores.
                for label, begin, end in (("count_to_tasks_max_us", "recv_count_end_us", "tasks_built_us"),
                                          ("ready_to_scan_max_us", "prefix_ready_us", "prefix_loaded_us")):
                    out[label] = max((float(r[end]) - float(r[begin]) for r in receivers
                                      if r.get(begin) and r.get(end)), default="")
            # Small sources can post their directory from a non-stripe QP.
            # Count its traffic once and keep the activation QP count separate.
            directory = [r for r in rows if int(r["core"]) >= 8 and int(r.get("route_directory_bytes") or 0)]
            paired_senders = [r for r in rows if int(r["core"]) < 8] + directory
            if "paired_route_seen_us" in rows[0]:
                out.update(paired_route_seen_us=latest(rows, "paired_route_seen_us"),
                           direct_fanout_end_us=latest(rows, "direct_fanout_end_us"),
                           active_qps=sum(int(r["rdma_wqes"]) > 0 for r in rows if int(r["core"]) < 8),
                           directory_qps=sum(int(r["rdma_wqes"]) > 0 for r in directory),
                           paired_wqes=sum(int(r["rdma_wqes"]) for r in paired_senders),
                           explicit_roce_quiets=sum(bool(r["rdma_quiet_end_us"]) for r in rows),
                           local_route_bytes=sum(int(r["local_route_bytes"]) for r in rows),
                           fold_issue_max_us=max(sum(float(r[f"fold_issue{i}_ticks_us"]) for i in range(4))
                                                 for r in rows))
            if "rdma_quiet_end_us" in rows[0]:
                completed = [r for r in rows if r["rdma_quiet_end_us"] and r["rdma_quiet_begin_us"]]
                finish = latest(completed, "rdma_quiet_end_us")
                output = latest(receivers, "rx_last_output_us")
                out.update(count_poll_end_us=latest(receivers, "count_poll_end_us"),
                           roce_quiet_last_us=finish,
                           roce_quiet_max_us=max((float(r["rdma_quiet_end_us"]) - float(r["rdma_quiet_begin_us"])
                                                  for r in completed), default=""),
                           roce_after_output_us=max(0.0, finish - output) if finish and output else "",
                           last_core_has_quiet=int(bool(last["rdma_quiet_end_us"])))
            if "inline_prefix_rows" in rows[0]:
                out["inline_prefix_rows"] = sum(int(r["inline_prefix_rows"]) for r in receivers)
            if "strided_rows" in rows[0]:
                dual = [r for r in rows if int(r["strided_rows"])]
                grouped = sum(int(r["rx_grouped_rows"]) for r in receivers)
                runs = sum(int(r["rx_write_runs"]) for r in receivers)
                out.update(rx_cores=len(receivers), rx_active=sum(int(r["receive_tasks"]) > 0 for r in receivers),
                           inline_map_cores=sum(int(r.get("inline_map", 0)) for r in receivers),
                           count_reads=sum(int(r.get("count_reads", 0)) for r in receivers),
                           shared_frame_cores=sum(r.get("rx_layout") == "shared" for r in receivers),
                           mixed_frame_cores=sum(r.get("rx_layout") == "mixed" for r in receivers),
                           frame_map_rows=sum(int(r.get("frame_map_rows", 0)) for r in receivers),
                           spill_quads=sum(int(r.get("spill_quads", 0)) for r in receivers),
                           paired_count_end_us=latest(rows, "pair_count_forward_us"),
                           rx_rows=sum(int(r["receive_tasks"]) for r in receivers),
                           rx_early_rows=sum(int(r["rx_early_rows"]) for r in receivers),
                           rx_prefetch_batches=sum(int(r["rx_prefetch_batches"]) for r in receivers),
                           rx_grouped_rows=grouped, rx_write_runs=runs,
                           rx_output_dma_saved=4 * (grouped - runs) + 2 * sum(
                               max(0, int(r["rx_write_runs"]) - 1) for r in receivers if int(r.get("inline_map", 0))),
                           strided_cores=len(dual), strided_rows=sum(int(r["strided_rows"]) for r in dual),
                           peer_before_local_end=sum(int(r["peer_before_local_end"]) for r in dual),
                           self_frame_rows=sum(int(r.get("self_frame_rows", 0)) for r in rows),
                           fanout_prefetches=sum(int(r.get("fanout_prefetches", 0)) for r in rows),
                           strided_first_seen_us=min((float(r["strided_first_seen_us"]) for r in dual), default=""),
                           strided_last_issue_us=latest(dual, "strided_last_issue_us"))
            if "prefix_fanout_rows" in rows[0]:
                early = [r for r in rows if int(r["prefix_fanout_rows"])]
                if "prefix_helper_rows" in rows[0]:
                    grouped = sum(int(r["rx_grouped_rows"]) for r in receivers)
                    runs = sum(int(r["rx_write_runs"]) for r in receivers)
                    out.update(rx_grouped_rows=grouped, rx_write_runs=runs,
                               rx_output_dma_saved=4 * (grouped - runs))
                    helpers = [r for r in early if int(r["core"]) < 8]
                    out.update(prefix_helper_rows=sum(int(r["prefix_helper_rows"]) for r in helpers),
                               prefix_helper_last_us=latest(helpers, "prefix_fanout_issue_us"))
                out.update(prefix_fanout_lanes=len(early),
                           prefix_fanout_rows=sum(int(r["prefix_fanout_rows"]) for r in early),
                           prefix_fanout_first_us=min((float(r["prefix_fanout_seen_us"]) for r in early), default=""),
                           prefix_fanout_last_us=latest(early, "prefix_fanout_issue_us"))
            if "remote_tokens" in rows[0]:
                lanes = [r for r in rows if int(r["remote_tokens"])]
                first = [float(r["remote_row_seen_us"]) for r in lanes]
                issued = [float(r["remote_row_issue_us"]) for r in lanes]
                out.update(remote_lanes=len(lanes), remote_tokens=sum(int(r["remote_tokens"]) for r in lanes),
                           remote_row_first_seen_us=min(first, default=""),
                           remote_row_last_seen_us=max(first, default=""),
                           remote_row_first_issue_us=min(issued, default=""),
                           remote_row_last_issue_us=max(issued, default=""),
                           remote_early_lanes=sum(t < max(first) for t in issued))
            if "paired_wire_bytes" in rows[0]:
                out["paired_wire_bytes"] = sum(int(r["paired_wire_bytes"]) for r in paired_senders)
                out["stripe_ticket_bytes"] = sum(int(r["stripe_ticket_bytes"]) for r in rows if int(r["core"]) < 8)
            if "pair_count_post_us" in rows[0]:
                out.update(pair_count_post_us=latest(rows, "pair_count_post_us"),
                           pair_count_bytes=sum(int(r["pair_count_bytes"]) for r in rows),
                           pair_count_forward_us=latest(paired, "pair_count_forward_us"))
            if "stream_first_arrive_us" in rows[0]:
                def earliest(group, field):
                    return min((float(r[field]) for r in group if r.get(field)), default="")
                out.update(route_first_post_us=earliest(rows, "route_first_post_us"),
                           paired_first_arrive_us=earliest(paired, "stream_first_arrive_us"),
                           paired_last_arrive_us=latest(paired, "stream_last_arrive_us"),
                           mirror_first_post_us=earliest(rows, "mirror_first_post_us"),
                           mirror_first_arrive_us=earliest(mirror, "stream_first_arrive_us"),
                           mirror_last_arrive_us=latest(mirror, "stream_last_arrive_us"),
                           rx_last_output_us=latest(receivers, "rx_last_output_us"))
                for phase in range(3):
                    name = f"rdma_phase{phase}_post_us"
                    out[name] = latest(rows, name)
                    out[f"first_{name}"] = earliest(rows, name)
            if mirror and out["mirror_submit_us"] != "":
                # Freeze other cores. This estimates exposed tail, not the
                # benefit of cancelling a required completion mechanism.
                other = latest([r for r in rows if not r["mirror_remote_arrive_us"]], "end_us")
                out["after_submit_exposed_us"] = max(0., float(last["end_us"]) - max(other, out["mirror_submit_us"]))
            else:
                out["after_submit_exposed_us"] = ""
            for label, group in (("paired", paired), ("mirror", mirror)):
                for name in ("directory_wait_ticks_us", "udma_issue_ticks_us"):
                    out[f"{label}_{name}"] = latest(group, name)
                for name in ("udma_requests", "udma_batches"):
                    out[f"{label}_{name}"] = sum(int(r[name]) for r in group if r.get(name))
            yield out


def local_combine_tails(path):
    """Separate local supply, QP completion and receive-side observation on each rank."""
    with path.open(newline="") as stream:
        batches = groupby(csv.DictReader(stream), lambda r: (r["bs"], r["rank"], r["iteration"]))
        for (bs, rank, iteration), records in batches:
            rows = list(records)
            owners = [r for r in rows if int(r.get("direct_qp", int(r["core"]) < 8))]
            early = [r for r in rows if r.get("relay_role") == "early_feed"]
            last = max(rows, key=lambda r: float(r["end_us"]))

            def edge(group, field, select=max):
                return select((float(r[field]) for r in group if r.get(field)), default="")

            def total(group, field):
                return sum(int(r.get(field) or 0) for r in group)

            out = dict(bs=bs, rank=rank, iteration=iteration, last_core=last["core"],
                       end_us=last["end_us"], last_role=last["role"],
                       active_qps=sum(int(r["rdma_packets"]) > 0 for r in owners),
                       explicit_roce_quiets=sum(bool(r["quiet_end_us"]) for r in rows),
                       return_qps=sum(bool(r["partial_send_first_us"]) for r in owners),
                       route_exchanges=total(owners, "route_exchange"),
                       last_lane_load_us=edge(owners, "route_arrive_us"),
                       last_core_half7_us=last.get("final_half_seen7_us", ""),
                       last_core_remote7_us=last.get("subtotal_seen7_us", ""),
                       last_core_output_us=last["output_done_us"],
                       last_core_quiet_us=last["quiet_end_us"],
                       remote_last_submit_us=edge(rows, "remote_member_last_submit_us"),
                       local_first_submit_us=edge(rows, "local_member_first_submit_us", min),
                       return_input_prefetches=total(owners, "return_input_prefetches"),
                       gather_cores=len(owners),
                       borrowed_senders=sum(int(r.get("borrowed_rows") or 0) > 0 for r in rows),
                       borrowed_rows=total(rows, "borrowed_rows"),
                       borrowed_end_us=edge([r for r in rows if int(r.get("borrowed_rows") or 0)], "push_end_us"),
                       return_wqes=total(rows, "rdma_packets"),
                       single_posts=total(owners, "return_runs_1"), pair_posts=total(owners, "return_runs_2"),
                       solo_rows=total(rows, "solo_rows"),
                       solo_first_us=edge(rows, "solo_first_us", min),
                       solo_last_us=edge(rows, "solo_last_us"),
                       solo_payload_bytes=total(rows, "solo_payload_bytes"),
                       solo_sqs=total(rows, "solo_sqs"),
                       solo_quiet_end_us=edge([r for r in rows if int(r.get("solo_rows") or 0)], "quiet_end_us"),
                       combined_payload_bytes=total(rows, "solo_payload_bytes") + total(owners, "return_payload_bytes"),
                       combined_first_us=min((v for v in (edge(rows, "solo_first_us", min),
                           edge(owners, "partial_send_first_us", min)) if v != ""), default=""),
                       combined_last_us=max((v for v in (edge(rows, "solo_last_us"),
                           edge(owners, "partial_send_last_us")) if v != ""), default=""),
                       first_return_us=edge(owners, "partial_send_first_us", min),
                       last_return_us=edge(owners, "partial_send_last_us"),
                       max_post_gap_us=edge(owners, "return_max_post_gap_us"),
                       last_quiet_us=edge(owners, "quiet_end_us"),
                       return_bytes=total(owners, "return_payload_bytes"),
                       owner_rows=total(owners, "packed_returns") + total(owners, "raw_returns"),
                       # Member compression and cross-host subtotal assistance are independent.
                       member_helper_packed_rows=total(rows, "helper_rows"),
                       member_helper_late_rows=total(rows, "late_helper_rows"),
                       remote_helper_candidates=total(rows, "remote_helper_candidates"),
                       remote_helper_packed=total(rows, "remote_helper_packed"),
                       remote_helper_late=total(rows, "remote_helper_late"),
                       ordered_dense_reads=total(rows, "ordered_dense_reads"),
                       framed_reads=total(rows, "frame_consumed"),
                       prefix_reads=total(rows, "prefix_consumed"),
                       owner_prefetches=total(owners, "owner_prefetches"),
                       relay_prefetches=total(owners, "relay_prefetches"),
                       prefetch_ready=total(owners, "prefetch_ready"),
                       mixed_owners=total(owners, "mixed_owners"), paired_halves=total(owners, "paired_halves"),
                       resumed_owners=total(owners, "resumed_owners"), held_complete=total(owners, "held_complete"),
                       gather_member_poll_max_us=edge(owners, "member_poll_ticks_us"),
                       gather_half_tail_us=edge(owners, "half_sent7_us"),
                       last_member_helper_us=edge(rows, "helper_end_us"),
                       first_final_worker_us=edge(rows, "source_begin_us", min),
                       last_core_quiet_begin_us=last.get("quiet_begin_us", ""),
                       helper_rows=total(rows, "feed_packed") + total(rows, "feed_raw"),
                       posted_helper_rows=total(owners, "qp_assisted_rows"),
                       early_rows=total(early, "feed_packed") + total(early, "feed_raw"),
                       early_last_us=edge(early, "feed_last_us"),
                       last_observed_us=edge(rows, "remote_ready_last_us"),
                       final_first_us=edge(rows, "final_first_token_us", min),
                       final_last_us=edge(rows, "final_last_token_us"),
                       output_done_us=edge(rows, "output_done_us"))
            # Include overlapped loads, SIMD/SIMT and writeback. encode_ticks alone
            # only measures the exposed wait when the scalar reads the lengths.
            helpers = [r for r in rows if r["role"] == "compressor"
                       and r.get("helper_end_us") and r.get("index_end_us")]
            attempts = total(helpers, "encoder_rows")
            core_us = sum(float(r["helper_end_us"]) - float(r["index_end_us"]) for r in helpers)
            out.update(member_helper_cores=len(helpers), member_helper_encoder_rows=attempts,
                       member_helper_window_core_us=core_us,
                       member_helper_ns_per_row=1000 * core_us / attempts if attempts else "",
                       member_helper_first_publish_us=edge(helpers, "helper_first_publish_us", min),
                       udma_wqes=total(rows, "udma_wqes"), udma_bytes=total(rows, "udma_bytes"))
            if "fused_pairs" in rows[0]:
                for field in ("fused_pairs", "single_inputs", "posts_after_prefetch"):
                    out[field] = total(rows, field)
                out["local_half_begin_us"] = edge(rows, "local_half_begin_us", min)
                out["local_half_end_us"] = edge(rows, "local_half_end_us")
            if "partial_spills" in rows[0]:
                for field in ("partial_spills", "incremental_steps", "member_rows", "partial_tokens",
                              "half_single", "half_payload_bytes", "fm_bytes", "clos_bytes"):
                    out[field] = total(rows, field)
                out["first_local_fold_us"] = edge(rows, "first_local_fold_us", min)
            if "witness_sent" in rows[0]:
                for field in ("witness_sent", "witness_escapes", "witness_received", "relay_frame_rows",
                              "remote_map_leads", "remote_prefix_reads", "lookahead_windows", "lookahead_hits",
                              "w0_relay_member_misses", "w0_owner_member_misses", "w0_half_misses"):
                    out[field] = total(rows, field)
                out["first_relay_frame_us"] = edge(owners, "first_relay_frame_us", min)
            if "relay_pair_batches" in rows[0]:
                out["relay_pair_batches"] = total(rows, "relay_pair_batches")
            if "short_polls" in rows[0]:
                for field in ("short_polls", "short_inputs"):
                    out[field] = total(rows, field)
                if "relay_member_post_us" in rows[0]:
                    for field in ("relay_member_post_us", "direct_member_post_us"):
                        out[field] = edge(rows, field, max)
                else:
                    for field in ("short_forwarded", "short_prefetches"):
                        out[field] = total(rows, field)
                for field in ("short_first_probe_us", "short_owner_ready_us", "short_half_ready_us"):
                    out[field] = edge(owners, field, min)
            writers = [r for r in rows if int(r.get("final_tokens") or 0)]
            out["final_workers"] = len(writers)
            out["final_rows"] = total(writers, "final_tokens")
            out["max_final_tokens"] = max((int(r["final_tokens"]) for r in writers), default=0)
            out["end_after_output_us"] = (float(last["end_us"]) - out["output_done_us"]
                                           if out["output_done_us"] != "" else "")
            # Separate member sends from half returns. A core can enter
            # Final but get no ticket. Only credit tokens when the entire
            # core finished output before Quiet. Partial overlap has no per-token timestamps.
            # With 56 cores, 32..39 own the member SQs. The other 16
            # may relay a half even if they did no indexing or encoding.
            queues = [r for r in rows if not int(r.get("direct_qp") or 0) and int(r.get("udma_batches") or 0)]
            for label, senders in (("scatter", [r for r in queues if 32 <= int(r["core"]) < 40]),
                                   ("half", [r for r in queues if int(r["core"]) >= 40])):
                overlap = [r for r in senders if r.get("output_done_us") and r.get("udma_quiet_begin_us")
                           and float(r["output_done_us"]) <= float(r["udma_quiet_begin_us"])]
                out[f"{label}_active_sqs"] = len(senders)
                out[f"{label}_drains"] = total(senders, "udma_quiets")
                out[f"{label}_last_so_us"] = edge(senders, "udma_last_submit_us")
                out[f"{label}_first_final_us"] = edge(senders, "source_begin_us", min)
                out[f"{label}_tokens_before_quiet"] = total(overlap, "final_tokens")
                out[f"{label}_early_drains"] = sum(1 for r in senders if r.get("output_done_us")
                    and r.get("udma_quiet_end_us") and float(r["udma_quiet_end_us"]) < float(r["output_done_us"]))
                out[f"{label}_quiet_max_us"] = edge(senders, "udma_quiet_ticks_us")
                out[f"{label}_last_quiet_us"] = edge(senders, "udma_quiet_end_us")
            for i in range(8):
                name = f"subtotal_post{i}_us"
                out[name] = edge(owners, name)
            yield out


def combine_tails(path):
    """Report sender progress separately from what the matching receiver observed."""
    tails = list(local_combine_tails(path))
    lookup = {(r["bs"], r["iteration"], int(r["rank"])): r for r in tails}
    for row in tails:
        peer = int(row["rank"]) ^ 16
        other = lookup.get((row["bs"], row["iteration"], peer), {})
        # last_return_us is a sender timestamp. Never substitute it for a
        # missing receiver observation, or pair different profile iterations.
        row["paired_rank"] = peer
        row["paired_last_observed_us"] = other.get("last_observed_us", "")
        row["paired_output_done_us"] = other.get("output_done_us", "")
        yield row


def combine_cache_stages(cold, warm):
    """Keep each rank and iteration local. Compare distributions across captures."""
    for mode, path in (("full", cold), ("unflushed", warm)):
        with path.open(newline="") as stream:
            batches = groupby(csv.DictReader(stream), lambda r: (r["bs"], r["rank"], r["iteration"]))
            for (bs, rank, iteration), records in batches:
                if int(bs) not in (1, 32):
                    continue
                rows = list(records)
                senders = [r for r in rows if r["quiet_end_us"] and int(r.get("direct_qp", int(r["core"]) < 8))]
                if not senders:
                    continue
                last = max(rows, key=lambda r: float(r["end_us"]))
                tail = max(senders, key=lambda r: float(r["quiet_end_us"]))
                out = dict(bs=bs, rank=rank, iteration=iteration, mode=mode,
                           last_core=last["core"], end_us=last["end_us"], last_qp=tail["core"])
                for name in ("route_post", "route_arrive", "partial_send_first", "partial_send_last",
                             "quiet_begin", "quiet_end"):
                    field = name + "_us"
                    out["last_qp_" + field] = tail[field]
                    out["latest_" + field] = max((float(r[field]) for r in senders if r[field]), default="")
                out["last_qp_quiet_us"] = float(tail["quiet_end_us"]) - float(tail["quiet_begin_us"])
                out["after_quiet_us"] = float(last["end_us"]) - float(tail["quiet_end_us"])
                yield out


def dc_totals(results):
    """Sum separately timed kernels on each rank. This is not end-to-end wall time."""
    for result in results:
        if result.get("tested_operations") == ["dispatch"] or result.get("combine_input") == "isolated" or result.get("errors"):
            continue
        d, c = ([mean(r["kernel_us"][-5:]) for r in result[op]["ranks"]] for op in ("dispatch", "combine"))
        sums = [x + y for x, y in zip(d, c)]
        yield dict(bs=result["config"]["B"], dispatch_us=mean(d), combine_us=mean(c),
                   dc_us=mean(sums), fastest_rank_sum_us=min(sums), slowest_rank_sum_us=max(sums))


def dispatch_boundary(path, summary):
    """Identify observed paths from the directory, tickets and phased posts, independent of BS."""
    with path.open(newline="") as stream:
        traces = list(csv.DictReader(stream))
    clean = {r["bs"]: r for r in summary if r["operation"] == "dispatch" and r["mode"] == "clean"}
    for bs in sorted(clean):
        rows = [r for r in traces if int(r["bs"]) == bs]
        direct = all(int(r["local_route_bytes"]) > 0 and not int(r["stripe_ticket_bytes"]) for r in rows)
        stream = all(int(r["pair_count_bytes"]) > 0 and int(r["stripe_ticket_bytes"]) > 0 and
                     r["rdma_phase0_post_us"] != "" for r in rows)
        name = "UBMem" if direct and not stream else "URMA" if stream and not direct else "mixed_or_unknown"
        out = dict(clean[bs], num_tokens=bs, observed_path=name, direct_stripe=int(direct), stream=int(stream),
                   matches_cutover=int((direct, stream) == (bs <= 128, bs > 128)))
        for key in ("paired_wqes", "active_qps", "directory_qps", "paired_wire_bytes", "local_route_bytes",
                    "explicit_roce_quiets", "roce_quiet_last_us", "roce_quiet_max_us", "roce_after_output_us",
                    "last_core_has_quiet", "count_poll_end_us",
                    "stripe_ticket_bytes", "pair_count_bytes", "inline_prefix_rows", "prefix_fanout_lanes",
                    "prefix_fanout_rows", "prefix_fanout_first_us", "prefix_fanout_last_us", "mirror_last",
                    "prefix_helper_rows", "prefix_helper_last_us", "rx_grouped_rows", "rx_write_runs",
                    "rx_output_dma_saved", "rx_cores", "rx_active", "rx_rows", "rx_early_rows", "rx_prefetch_batches",
                    "strided_cores", "strided_rows", "peer_before_local_end", "strided_first_seen_us",
                    "self_frame_rows", "fanout_prefetches", "shared_frame_cores", "mixed_frame_cores",
                    "frame_map_rows", "spill_quads", "inline_map_cores", "count_reads", "paired_count_end_us",
                    "strided_last_issue_us", "prefix_ready_us", "tasks_built_us",
                    "mirror_first_post_us", "mirror_first_arrive_us", "mirror_last_arrive_us", "mirror_end_us",
                    "mirror_udma_requests", "mirror_udma_batches", "mirror_udma_issue_ticks_us",
                    "fold_issue_max_us", "rx_last_output_us", "receive_end_us", "end_us"):
            values = [float(r[key]) for r in rows if r.get(key, "") != ""]
            out[key] = mean(values) if values else ""
        yield out


def report(root, summary_csv="r20_summary.csv"):
    data = json.loads((root / "summary.json").read_text())
    if data["world_size"] != 32 or data["status"] not in ("completed", "partial"):
        raise ValueError("Expected an EP32 run")
    partial = data["status"] == "partial"
    if partial:
        write_rows(root / "admission.csv", (
            dict(bs=r["config"]["B"], operation=op, status=r["operator_status"][op],
                 source=r["combine_input"] if op == "combine" else "activation")
            for r in data["results"] for op in r.get("tested_operations", ("dispatch", "combine"))))
    summary, iterations, cache, posts = [], [], [], []
    for op in ("dispatch", "combine"):
        requested = [r for r in data["results"] if op in r.get("tested_operations", ("dispatch", "combine"))]
        admitted = [r for r in requested if r.get("operator_status", {}).get(op, r["correctness"]) == "passed"]
        if not partial and len(admitted) != len(requested):
            raise ValueError(f"Missing {op} accuracy check")
        if not admitted:
            continue

        def rows():
            for result in admitted:
                bs = result["config"]["B"]
                source = result.get("combine_input", "dispatch") if op == "combine" else "activation"
                clean, staged = result[op], result[op + "_stages"]
                base = root / f"case_{result['case_id']:05d}" / result["route"] / "clock_graph" / op
                modes = [("clean", clean), ("stages", staged)]
                if op == "combine":
                    modes.extend((kind, result["combine_" + kind]) for kind in
                                 ("unflushed", "stages_unflushed", "l2_only", "icache_only")
                                 if "combine_" + kind in result)
                timings = {}
                for kind, perf in modes:
                    if len(perf["ranks"]) != 32 or any(len(r["kernel_us"]) != 10 for r in perf["ranks"]):
                        raise ValueError("Expected ten samples on each of 32 ranks")
                    samples = [r["kernel_us"] for r in perf["ranks"]]
                    for i, values in enumerate(zip(*samples)):
                        iterations.append(dict(bs=bs, operation=op, input_source=source, mode=kind, iteration=i, selected=int(i >= 5),
                                               mean_us=mean(values), fastest_us=min(values), slowest_us=max(values)))
                    means = [mean(times[-5:]) for times in samples]
                    timings[kind] = mean(means)
                    summary.append(dict(bs=bs, operation=op, input_source=source, mode=kind, mean_us=mean(means),
                                        fastest_us=min(means), slowest_us=max(means),
                                        spread_us=max(means)-min(means)))
                if "unflushed" in timings:
                    cold, hot = timings["clean"], timings["unflushed"]
                    delta = cold - hot
                    flagged = (delta > 5 and delta > 0.2 * hot) or (bs in (1, 32) and delta > 3)
                    l2, ic = timings.get("l2_only"), timings.get("icache_only")
                    cache.append(dict(bs=bs, cold_us=cold, unflushed_us=hot, delta_us=delta,
                                      delta_pct=100 * delta / hot, investigate=int(flagged),
                                      l2_only_us=l2, icache_only_us=ic,
                                      l2_only_minus_hot_us=l2 - hot if l2 is not None else None,
                                      icache_only_minus_hot_us=ic - hot if ic is not None else None,
                                      interaction_us=cold - l2 - ic + hot if None not in (l2, ic) else None))
                for rank in range(32):
                    path = base / f"rank_{rank:03d}"
                    directories = [path, path / "stages"]
                    directories.extend(path / name for name in ("l2_only", "icache_only") if name in timings)
                    if not all((directory / "cache.json").is_file() for directory in directories):
                        raise ValueError(f"Missing cache evidence in {path}")
                    yield from core_rows(path / "stages/stages_00.json", op, bs, 5, posts)
        write_rows(root / f"{op}_cores.csv", rows())
        tails = dispatch_tails if op == "dispatch" else combine_tails
        write_rows(root / f"{op}_tail.csv", tails(root / f"{op}_cores.csv"))
    if any(r["operation"] == "dispatch" for r in summary):
        write_rows(root / "dispatch_boundary.csv", dispatch_boundary(root / "dispatch_tail.csv", summary))
    if posts:
        posts.sort(key=lambda p: (p["bs"], p["rank"], p["iteration"], p["post_us"]))
        with (root / "combine_cores.csv").open(newline="") as stream:
            match_relay_pairs(posts, csv.DictReader(stream))
        write_rows(root / "roce_posts.csv", posts)
        write_rows(root / "roce_supply.csv", supply_report(posts))
    totals = list(dc_totals(data["results"]))
    if totals:
        write_rows(root / "dc_total.csv", totals)
    if not summary:
        raise ValueError("No validated operator timing. See admission.csv")
    write_rows(root / summary_csv, summary)
    write_rows(root / "iterations.csv", iterations)
    if cache:
        write_rows(root / "combine_cache.csv", cache)
    controls = [r for r in data["results"] if "combine_stages_unflushed" in r]
    if controls:
        def hot_rows():
            for result in controls:
                base = root / f"case_{result['case_id']:05d}" / result["route"] / "clock_graph/combine"
                for rank in range(32):
                    trace = base / f"rank_{rank:03d}/stages/unflushed/stages_00.json"
                    yield from core_rows(trace, "combine", result["config"]["B"], 5)
        hot_path = root / "combine_unflushed_cores.csv"
        write_rows(hot_path, hot_rows())
        write_rows(root / "combine_cache_stages.csv", combine_cache_stages(root / "combine_cores.csv", hot_path))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Merged run directory holding rank 0 through 31")
    parser.add_argument("--summary-csv", default="r20_summary.csv")
    args = parser.parse_args()
    report(args.root, args.summary_csv)
