# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""Reproduce the paired EP32 Task Duration sweep. No node management or SSH."""

import csv
import hashlib
import json
import os
import statistics
from contextlib import ExitStack, contextmanager
from decimal import Decimal

from reference import (
    LOCAL,
    INTRA_MODES,
    intra_mode,
    intra_path,
    read_intra,
    TOPK,
    WORLD,
    combine_reference,
    expect_bits,
    mx_reference,
    verify_dispatch,
    window_mib,
)

BATCHES = (1, 32, 512)
HIDDEN = 4096
EXPERTS = 640
SEED = 42
ROUTE_SEED = 0
PAIRS = 100
DROP = 50
BASELINE_SHA = "2a7da569c093a65e3a68eefa39aa0ebf37f8fb24b787fcc18c5566bcef4ce123"
INT8_SHA = "d6361489e9391ebed33e0702add62aaa75d7a78295dcb27ab84241fe69e898b4"
METRICS = ("mean", "rank_max_mean", "median", "p95", "p99")


def inputs(bs, hidden=HIDDEN, experts=EXPERTS, ids=None):
    """Keep both CPU generator streams and the draw order of the archived 32P inputs."""
    import torch

    rng = torch.Generator().manual_seed(SEED)
    per_rank = experts // WORLD
    torch.randint(per_rank, per_rank + 1, (WORLD,), generator=rng)
    # Reproduce the 256 possible BF16 uniform samples used in the PyTorch 2.7.1
    # receipts. Newer BF16 uniform_ implementations can consume different bits.
    sample = torch.randint(
        0, 256, (WORLD, bs, hidden), dtype=torch.uint8, generator=rng
    )
    x = sample.float().mul_(10.0 / 256).sub_(5.0).bfloat16()
    if ids is None:
        routes = torch.Generator().manual_seed(ROUTE_SEED)
        ids = torch.stack(
            [
                torch.rand(bs, experts, generator=routes)
                .topk(TOPK, dim=1)
                .indices.int()
                for _ in range(WORLD)
            ]
        )
    weights = torch.empty((WORLD, bs, TOPK), dtype=torch.float32).uniform_(
        -1, 1, generator=rng
    )
    return x, ids, weights


def expert_rows(x, smooth):
    """The archived identity GEMM consumes the raw payload with unit scales."""
    import torch

    if smooth is None:
        return mx_reference(x)[0].bfloat16()
    values = x.float() * smooth[0]
    peak = values.abs().amax(1, keepdim=True)
    scale = torch.where(peak == 0, 0.0, 127.0 / peak)
    return (values * scale).round().to(torch.int8).bfloat16()


def stats(series):
    """Use the archived nearest-rank percentiles over all 32 ranks in rounds 51..100."""
    if len(series) != WORLD or any(len(row) != PAIRS for row in series):
        raise ValueError("Expected all 100 task durations from all 32 ranks")
    if any(not 0 < v < 16000 for row in series for v in row):
        raise ValueError("Invalid Task Duration or gate interval overrun")
    tail = [row[DROP:] for row in series]
    values = sorted(v for row in tail for v in row)
    return dict(
        n=len(values),
        mean=statistics.mean(values),
        rank_max_mean=statistics.mean(max(sample) for sample in zip(*tail)),
        median=statistics.median(values),
        p95=values[(95 * len(values) + 99) // 100 - 1],
        p99=values[(99 * len(values) + 99) // 100 - 1],
    )


def historical(reference):
    path = reference / "data/H4096_16P_STYLE_SWEEP.csv"
    if hashlib.sha256(path.read_bytes()).hexdigest() != BASELINE_SHA:
        raise ValueError(
            "Unexpected H4096 historical sweep. Check the pinned data and LF line endings"
        )
    with path.open(encoding="utf-8", newline="") as f:
        return {int(row["bs"]): row for row in csv.DictReader(f)}


def sweep():
    value = os.environ.get("EP32_SWEEP", "per_bs")
    if value not in ("per_bs", "shared"):
        raise ValueError("EP32_SWEEP must be per_bs or shared")
    return value


def sweep_window(bs):
    batch = max(BATCHES) if sweep() == "shared" else bs
    return window_mib(batch, HIDDEN, EXPERTS)


def point_path(root, bs):
    return root / f"bs{bs}" / f"h{HIDDEN}_e{EXPERTS}_bs{bs}.json"


def points(root, quant, mode):
    result = {}
    for bs in BATCHES:
        row = json.loads(point_path(root, bs).read_bytes())
        expected = dict(
            bs=bs,
            hidden=HIDDEN,
            experts=EXPERTS,
            checks=WORLD,
            quant_mode=4 if quant == "mx" else 2,
            comm_quant_mode=0,
            enable_pre_reduce=True,
            phase="paired",
            clock="PASS_CONDITIONAL",
            seed=SEED,
            route_seed=ROUTE_SEED,
            window_mib=sweep_window(bs),
            metric="Task Duration(us)",
            drop_per_rank=DROP,
            pairs=PAIRS,
        )
        if any(row.get(key) != value for key, value in expected.items()):
            raise ValueError(f"Invalid or incomplete {quant} run at BS={bs}")
        if row.get("sweep", "per_bs" if mode is None else None) != sweep():
            raise ValueError(f"Incompatible process or window layout at BS={bs}")
        if mode is not None:
            route = row["intra"]
            if route != intra_path(
                mode, bs, route["tag"], route["aiv"], route["capacity"], quant == "int8"
            ):
                raise ValueError(f"Path mismatch for {mode} at BS={bs}")
            counts = row["route_opportunities"]
            if (
                not 0
                <= counts["relay_groups"]
                <= counts["mate_frames"]
                <= counts["combine_returns"]
                <= WORLD * bs * 2
                or counts["relay_groups"] > counts["avoidable_crossings"]
            ):
                raise ValueError(f"Invalid route counts at BS={bs}")
        for op in ("D", "C"):
            if row[op] != stats(row["ranks"][op]):
                raise ValueError(f"Task Duration summary mismatch for {op} at BS={bs}")
        result[bs] = row
    return result


def baseline(args):
    if args.quant == "mx":
        return historical(args.reference)
    path = args.reference / "data/ep32_pr2_20261229_32p/INT8_32P.csv"
    data = path.read_bytes().replace(b"\r\n", b"\n")
    if hashlib.sha256(data).hexdigest() != INT8_SHA:
        raise ValueError("Expected the PR 2 shared-window INT8 CSV from 98c3b1e")
    # The archived *_ref_us columns use MX. Read the measured INT8 columns.
    result = {bs: {} for bs in BATCHES}
    for row in csv.DictReader(data.decode().splitlines()):
        bs, op = int(row["bs"]), row["op"]
        if bs not in result:
            continue
        for key in METRICS:
            result[bs][f"{op}_{key}"] = float(row[f"{key}_us"])
        result[bs][f"{op}_activity"] = row["kept_activity"]
    return result


def previous(args, records=None):
    mode = intra_mode()
    index = INTRA_MODES.index(mode)
    if not args.previous:
        return None
    if not args.previous.is_dir():
        raise ValueError("Expected an earlier stage results directory")
    prior = INTRA_MODES[index - 1] if index else None
    rows = points(args.previous, args.quant, prior)
    if index == 0 and any("intra" in row for row in rows.values()):
        raise ValueError("Optional baseline comparison expects an original PR 2 run")
    if records is not None and prior:
        for bs, row in rows.items():
            current = records[bs]
            if row["route_opportunities"] != current["route_opportunities"] or any(
                row["intra"][key] != current["intra"][key]
                for key in ("aiv", "capacity")
            ):
                raise ValueError(f"Changed workload or core configuration at BS={bs}")
    return {
        bs: {f"{op}_{key}": row[op][key] for op in ("D", "C") for key in METRICS}
        for bs, row in rows.items()
    }


def compare(args):
    records = points(args.results, args.quant, intra_mode())
    earlier = previous(args, records)
    label = "archived_mx" if args.quant == "mx" else "pr2_int8_3cf668ef"
    write_comparison(args, records, baseline(args), label, "comparison.csv")
    if earlier:
        index = INTRA_MODES.index(intra_mode())
        stage = INTRA_MODES[index - 1] if index else "pr2"
        write_comparison(args, records, earlier, stage, "vs-previous.csv")


def write_comparison(args, records, reference, label, name):
    report = []
    for bs, record in records.items():
        for op in ("D", "C"):
            row = dict(
                bs=bs,
                op=op,
                quant=args.quant,
                mode=intra_mode(),
                sweep=sweep(),
                reference=label,
                reference_sweep="shared"
                if label == "pr2_int8_3cf668ef"
                else ("per_bs" if label == "archived_mx" else sweep()),
                reference_activity=reference[bs].get(f"{op}_activity", "unreported"),
                n=record[op]["n"],
            )
            for metric in METRICS:
                ref = float(reference[bs][f"{op}_{metric}"])
                measured = record[op][metric]
                row[metric + "_us"] = measured
                row[metric + "_ref_us"] = ref
                row[metric + "_delta_pct"] = (measured / ref - 1) * 100
            report.append(row)
    path = args.results / name
    with path.open("x", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=report[0].keys())
        writer.writeheader()
        writer.writerows(report)
    print(f"{path} ({len(report)} rows). Positive deltas mean higher latency.")
    for row in report:
        print(
            f"BS={row['bs']:3d} {row['op']} mean={row['mean_us']:.3f}us ({row['mean_delta_pct']:+.2f}%) "
            f"rank_max_mean={row['rank_max_mean_us']:.3f}us ({row['rank_max_mean_delta_pct']:+.2f}%) "
            f"p99={row['p99_us']:.3f}us ({row['p99_delta_pct']:+.2f}%)"
        )


def read_tasks(trace):
    """Use the profiler interval of the business kernel, excluding cache, gate and identity GEMM."""
    files = list(trace.rglob("op_summary*.csv"))
    if len(files) != 1:
        raise ValueError(
            f"Expected one rank-local op_summary CSV in {trace}, found {len(files)}"
        )
    names = {
        "spot_l2_read_flush_kernel": "L2",
        "spot_64k_nop_flush": "IC",
        "own_deadline_gate": "gate",
        "moedistributedispatchv3": "D",
        "moedistributecombinev3": "C",
    }
    tasks = []
    with files[0].open(encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            name = row["Op Name"].lower()
            tag = next((v for k, v in names.items() if k in name), None)
            if tag is None:
                continue
            start = int(Decimal(row["Task Start Time(us)"].strip()) * 1000)
            duration = int(Decimal(row["Task Duration(us)"].strip()) * 1000)
            tasks.append(
                (
                    start,
                    duration,
                    tag,
                    int(row["Device_id"]),
                    int(row["Stream ID"]),
                    int(row["Task ID"]),
                )
            )
    tasks.sort()
    sequence = ["L2", "IC", "gate", "D", "L2", "IC", "gate", "C"] * PAIRS
    if [t[2] for t in tasks] != sequence:
        raise ValueError(
            f"Invalid cache, gate or D/C order in {files[0]} ({len(tasks)} selected tasks)"
        )
    if len({t[3:5] for t in tasks}) != 1 or len({t[5] for t in tasks}) != len(tasks):
        raise ValueError(
            "The paired kernels must have distinct task IDs on the same device and stream"
        )
    if any(t[1] <= 0 for t in tasks) or any(
        a[0] + a[1] > b[0] for a, b in zip(tasks, tasks[1:])
    ):
        raise ValueError("Overlapping or invalid task intervals")
    return tuple([t[1] / 1000 for t in tasks if t[2] == op] for op in ("D", "C"))


def capture(x, dispatch, identity, combine, prepare, clock, prefetch_rows):
    held = []
    for i in range(PAIRS):
        prepare(x)
        clock.before_dispatch(i)
        out = dispatch()
        expert = identity(out[0])
        prepare(expert[:prefetch_rows])
        clock.before_combine(i)
        y = combine(out, expert)
        if i in (0, PAIRS - 1):
            held.append((out, y[0] if isinstance(y, (tuple, list)) else y))
    return held


def verify_pair(held, cpu, rank, smooth, experts=EXPERTS):
    expected = combine_reference(
        cpu, rank, experts, False, expert_rows=expert_rows(cpu[0][rank], smooth)
    )
    if (
        held[0][0][0].data_ptr() == held[1][0][0].data_ptr()
        or held[0][1].data_ptr() == held[1][1].data_ptr()
    ):
        raise ValueError("First and last graph outputs alias")
    banks = []
    path = None
    for out, y in held:
        routed, _, current = verify_dispatch(
            out, cpu, rank, experts, smooth, balanced=False
        )
        if path is not None and current != path:
            raise ValueError("Intra routing changed during graph replay")
        path = current
        if banks and smooth is not None:
            first = held[0][0]
            rows = routed.shape[0]
            expect_bits("repeated INT8 payload", out[0][:rows], first[0][:rows].cpu())
            expect_bits("repeated scale", out[1][:rows], first[1][:rows].cpu())
        if y.shape != expected.shape or y.dtype != expected.dtype:
            raise ValueError("Incorrect paired Combine output shape or type")
        expect_bits("paired Combine", y, expected)
        offset = 3 * out[0].shape[0]
        tag, low, high = out[2].reshape(-1)[offset + 1 : offset + 4].cpu().tolist()
        banks.append((tag & 1, (low & 0xFFFFFFFF) | ((high & 0xFFFFFFFF) << 32)))
    (first_bank, first_epoch), (last_bank, last_epoch) = banks
    if (first_bank ^ last_bank) != (
        (PAIRS - 1) & 1
    ) or last_epoch - first_epoch != PAIRS - 1:
        raise ValueError("Unexpected Dispatch bank or epoch progression")
    return path


class GridClocks(ExitStack):
    """Own one transport for the process and use fresh clocks for every case."""

    def __init__(self):
        super().__init__()
        self.previous = None

    @contextmanager
    def replay(self, device, trace):
        from own_dual_wait_table import ClockGate, OwnDualWaitTable

        clock = OwnDualWaitTable(device, PAIRS, trace)
        prev = self.previous
        if prev is None:
            self.enter_context(clock)
        else:
            if not (prev.finished and prev.channels_ready and prev.session.value):
                raise RuntimeError("Previous clock transport is not ready")
            if prev.device != device or prev.samples != clock.samples:
                raise ValueError("Clock transport device or sample count changed")
            # Only the first context owns the TCP store and HCCL session.
            # A new key range and increasing nonces prevent stale responses.
            clock.torch, clock.store = prev.torch, prev.store
            clock.rank, clock.world = prev.rank, prev.world
            clock.edges, clock.parents = prev.edges, prev.parents
            clock.run_id = prev.run_id
            clock.generation = prev.generation + 1
            clock.library, clock.session = prev.library, prev.session
            clock.channels_ready = True
            clock.nonce = prev.nonce
            clock.result_words = prev.result_words
            clock.transport_records = prev.transport_records
            clock.report.update(
                rank=clock.rank,
                world=clock.world,
                rounds=PAIRS,
                transport_reused=True,
                prior_nonce=clock.nonce,
            )

            def allocate():
                clock.gate = ClockGate(device, clock.slots)
                clock.transport_records.zero_()
                clock.torch.npu.synchronize(device)
                return {"result_words": clock.result_words}

            clock._phase("allocate", allocate)
            clock.entered = True
        try:
            yield clock
            if not clock.finished or (prev is not None and clock.nonce <= prev.nonce):
                raise RuntimeError("Incomplete per-case timing validation")
        except Exception as error:
            if prev is not None:
                clock._fail("context", error)
            raise
        self.previous = clock


def measure(
    directory,
    cpu,
    rank,
    smooth,
    x,
    dispatch,
    combine,
    cache,
    *,
    experts=EXPERTS,
    clock_record=None,
    prefetch_rows,
    grid_clocks=None,
):
    import torch
    import torch.distributed as dist
    import torch_npu
    from time import perf_counter

    from own_dual_wait_table import OwnDualWaitTable

    start = perf_counter()

    trace = directory / "profile"
    api = torch_npu.profiler
    spec = api._ExperimentalConfig(
        export_type=api.ExportType.Text,
        aic_metrics=api.AiCMetrics.PipeUtilization,
        profiler_level=api.ProfilerLevel.Level1,
        l2_cache=False,
        data_simplification=False,
    )
    context = (
        grid_clocks.replay(x.device, trace)
        if grid_clocks is not None
        else OwnDualWaitTable(x.device, PAIRS, trace)
    )
    with context as clock:
        connected = perf_counter()
        sync = torch.ones(1, dtype=torch.float32, device=x.device)
        dist.all_reduce(sync, async_op=True).wait()
        warm = dispatch()
        if os.environ.get("EP32_DIAG_BS"):
            # A successful warm Dispatch remains visible if Combine fails.
            path = read_intra(warm, x.shape[0], smooth is not None)
            (directory / "intra-warm.json").write_text(json.dumps(path, indent=2))
            print(f"EP32 warm D rank={rank} {path}", flush=True)
        # The archived benchmark uses an identity matmul with unit scales between the two measured operators.
        rows, h = warm[0].shape
        if not 0 <= prefetch_rows <= rows:
            raise ValueError("Invalid Combine working set")
        weight = torch.eye(h, dtype=torch.int8).to(warm[0].dtype).to(x.device).T
        scale = torch.ones(h, dtype=torch.float32, device=x.device)
        per_token = torch.ones(rows, dtype=torch.float32, device=x.device)

        def identity(data):
            return torch_npu.npu_quant_matmul(
                data,
                weight,
                scale,
                pertoken_scale=per_token,
                output_dtype=torch.bfloat16,
            )

        combine(warm, identity(warm[0]))
        torch.npu.synchronize()
        del warm
        warm_end = perf_counter()
        clock.warmup()
        graph = torch.npu.NPUGraph()
        with torch.npu.graph(graph, capture_error_mode="relaxed"):
            held = capture(
                x, dispatch, identity, combine, cache.prepare, clock, prefetch_rows
            )
        captured = perf_counter()
        with api.profile(
            activities=[api.ProfilerActivity.CPU, api.ProfilerActivity.NPU],
            schedule=api.schedule(wait=0, warmup=0, active=1, repeat=1, skip_first=0),
            on_trace_ready=api.tensorboard_trace_handler(str(trace)),
            profile_memory=True,
            with_stack=False,
            with_flops=False,
            with_modules=False,
            experimental_config=spec,
        ) as profiler:
            clock.prepare_replay()
            armed = perf_counter()
            graph.replay()
            torch.npu.synchronize()
            clock.capture_posterior()
            replayed = perf_counter()
            profiler.step()
        traced = perf_counter()
        result = clock.finish_replay()
        clock_done = perf_counter()
        if (
            result["validation"] != "PASS_CONDITIONAL"
            or not result["timing_budget_pass"]
        ):
            raise RuntimeError("Paired run failed cross-node clock validation")
        dist.barrier()
    if clock_record is not None:
        clock_record.update(result)
        if grid_clocks is not None:
            clock_record.update(
                clock_generation=clock.generation, last_nonce=clock.nonce
            )
    path = verify_pair(held, cpu, rank, smooth, experts)
    d_times, c_times = read_tasks(trace)
    if rank % LOCAL == 0:
        print(
            f"EP32 host seconds {directory.name} init_warm={warm_end - start:.3f}"
            f" connect={connected - start:.3f} capture={captured - warm_end:.3f} clock_profile={armed - captured:.3f}"
            f" replay_posterior={replayed - armed:.3f} export={traced - replayed:.3f}"
            f" nonce={clock.nonce} gate_checks={clock_done - traced:.3f} verify={perf_counter() - clock_done:.3f}",
            flush=True,
        )
    return d_times, c_times, path
