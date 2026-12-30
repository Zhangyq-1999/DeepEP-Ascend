# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.
"""Run inside a two-node allocation with 16 ranks per node. See README.md."""

import argparse
import ctypes
import gc
import hashlib
import json
import os
import tempfile
from datetime import timedelta
from pathlib import Path

import grid
import powers
from reference import (
    BATCHES,
    DROP,
    LOCAL,
    intra_mode,
    route_opportunities,
    SAMPLES,
    SEED,
    SHAPES,
    TOPK,
    WARMUP,
    WORLD,
    combine_reference,
    expect_bits,
    check_shared_rows,
    expert_output,
    make_inputs,
    shared_smooth,
    stage_support,
    summarize,
    verify_dispatch,
    window_mib,
)


# GET_TPL_TILING_KEY for A5 hierarchy, with scales only for shared INT8.
ROCE_DISPATCH_KEYS = {"mx": 1348, "int8": 1362}
ROCE_COMBINE_KEY = 140


def cases(suite):
    if suite == "powers":
        return [(b, powers.HIDDEN, powers.EXPERTS) for b in powers.BATCHES]
    if suite == "smoke":
        return [(13, 3840, 384), (32, 4096, 640), (37, 4480, 256)]
    return [(bs, h, e) for h, e in SHAPES for bs in BATCHES]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_prebuilt(vendor, quant):
    """The eager run that collects static compile inputs needs matching V3 binaries."""
    kernels = vendor / "op_impl/ai_core/tbe/kernel"
    config = kernels / "config/ascend950"
    index = config / "binary_info_config.json"
    if not index.is_file():
        raise FileNotFoundError(f"Missing {index}. Rebuild with --pkg without --jit.")
    catalog = json.loads(index.read_bytes())
    sizes = {}
    dispatch = (
        ("float8_e4m3fn", "float8_e8m0") if quant == "mx" else ("int8", "float32")
    )
    for kind, outputs, key in (
        ("dispatch", dispatch, ROCE_DISPATCH_KEYS[quant]),
        ("combine", ("bfloat16",), ROCE_COMBINE_KEY),
    ):
        op = f"MoeDistribute{kind.title()}V3"
        spec = config / f"moe_distribute_{kind}_v3_apt.json"
        paths = {
            item["binInfo"]["jsonFilePath"]
            for item in json.loads(spec.read_bytes())["binList"]
            if item["inputs"][1]["dtype"] == "bfloat16"
            and tuple(t["dtype"] for t in item["outputs"][: len(outputs)]) == outputs
        }
        binaries = {
            item["jsonPath"]: item["binPath"] for item in catalog[op]["binaryList"]
        }
        if not paths or not paths.issubset(binaries):
            raise ValueError(f"Missing {op} prebuilt entries for BF16 to {outputs}")
        for path in paths:
            desc = kernels / path
            obj = kernels / binaries[path]
            meta = json.loads(desc.read_bytes())
            if (
                obj.with_suffix(".json") != desc
                or meta["binFileName"] != obj.stem
                or digest(obj) != meta["sha256"]
            ):
                raise ValueError(f"Invalid prebuilt kernel {obj}")
            # Older MTE-only binaries can have the same filename and simplified key.
            if "kernelList" in meta and not any(
                entry.get("kernelName") == f"{obj.stem}_{key}"
                or str(entry.get("tilingKey")) == str(key)
                for entry in meta["kernelList"]
            ):
                raise ValueError(f"Missing A5 RoCE tiling key {key} in {desc}")
            sizes[obj.name] = meta.get("opParaSize")
    return sizes


def bindings(directory, rank, bs, experts, vendor, mode):
    libs = {}
    names = {
        "libcust_opapi.so",
        "libcust_opmaster_rt2.0.so",
        "libcust_opsproto_rt2.0.so",
    }
    for line in Path("/proc/self/maps").read_text().splitlines():
        fields = line.split(maxsplit=5)
        if len(fields) != 6 or not fields[5].startswith("/"):
            continue
        path = Path(fields[5]).resolve()
        if path.name in names:
            if vendor not in path.parents:
                raise RuntimeError(f"Unexpected custom operator library {path}")
            if path.name not in libs:
                libs[path.name] = digest(path)
    if set(libs) != names:
        raise RuntimeError(
            f"Custom libraries missing from process mappings {names - set(libs)}"
        )
    found = {}
    for config in directory.glob(
        "static_kernel_install/*/static_kernel/ai_core/config/ascend950/binary_info_config.json"
    ):
        entries = json.loads(config.read_bytes())
        for op in ("MoeDistributeDispatchV3", "MoeDistributeCombineV3"):
            for item in entries.get(op, {}).get("staticList", []):
                obj = (config.parents[2] / item["binPath"]).resolve()
                if directory not in obj.parents:
                    raise ValueError(f"Kernel outside run directory {obj}")
                info = json.loads(obj.with_suffix(".json").read_bytes())
                attrs = {
                    a["name"]: a.get("value") for a in info["supportInfo"]["attrs"]
                }
                # One installation covers every local rank and earlier shapes in this process.
                if (
                    attrs["ep_rank_id"] != rank
                    or attrs["moe_expert_num"] != experts
                    or attrs["global_bs"] != bs * WORLD
                ):
                    continue
                expected = dict(
                    ep_world_size=WORLD,
                    comm_alg="hierarchy",
                    rank_size_per_server=LOCAL,
                )
                if op == "MoeDistributeDispatchV3":
                    expected.update(quant_mode=mode)
                else:
                    expected.update(comm_quant_mode=0, enable_pre_reduce=True)
                if any(attrs.get(k) != v for k, v in expected.items()):
                    raise ValueError(
                        f"Unexpected kernel attributes for {op} on rank {rank}"
                    )
                if (
                    info["binFileName"] != obj.stem
                    or info["blockDim"] != item["binDesc"]["blockDim"]
                    or info["sha256"] != digest(obj)
                    or item["binDesc"]["kernelName"]
                    not in (obj.stem, obj.stem + "__kernel0")
                ):
                    raise ValueError(f"Invalid static kernel metadata {obj}")
                if op in found and found[op]["sha256"] != info["sha256"]:
                    raise ValueError(f"Ambiguous static kernel for {op} on rank {rank}")
                found[op] = dict(
                    sha256=info["sha256"],
                    path=str(obj),
                    entry=item["binDesc"]["kernelName"],
                    attrs=attrs,
                    blocks=info["blockDim"],
                )
    if len(found) != 2:
        raise RuntimeError(
            f"Expected both static V3 kernels in {directory}, found {list(found)}"
        )
    return dict(libraries=libs, kernels=found)


def check_build(record, checked):
    for key in ("rank", "bs", "hidden", "experts", "libraries", "checks", "intra"):
        if checked[key] != record[key]:
            raise ValueError(f"Check and timing runs differ in {key}")
    for name, kernel in record["kernels"].items():
        if kernel["sha256"] != checked["kernels"][name]["sha256"]:
            raise ValueError(f"Check and timing runs used different {name} binaries")


def capture(count, op, activation, prepare, enqueue, stamp):
    output = None
    for i in range(count):
        prepare(activation)
        enqueue(i)
        stamp(0, i)
        output = op()
        stamp(1, i)
    return output


def measure(name, op, activation, cache, directory):
    import torch
    import torch.distributed as dist
    from own_dual_wait_table import OwnDualWaitTable

    count = SAMPLES[name]
    device = activation.device
    for _ in range(WARMUP):
        op()
    torch.npu.synchronize()
    marks = torch.zeros((2, count, 8), dtype=torch.int64, device=device)
    launch = cache.l2.library.dc_clock_gate
    launch.argtypes = [ctypes.c_uint64, ctypes.c_uint64, ctypes.c_uint32]
    launch.restype = ctypes.c_int32

    def stamp(edge, index):
        stream = int(torch.npu.current_stream().npu_stream)
        if launch(marks[edge].data_ptr(), stream, index):
            raise RuntimeError(f"Failed to enqueue {name} device stamp {index}")

    clock = OwnDualWaitTable(device, count, directory / name)
    # Separate D and C graphs need one gate per sample, including odd-length C runs.
    clock.slots = count
    with clock:
        clock.warmup()
        graph = torch.npu.NPUGraph()
        with torch.npu.graph(graph, capture_error_mode="relaxed"):
            output = capture(
                count, op, activation, cache.prepare, clock.gate.enqueue, stamp
            )
        clock.prepare_replay()
        graph.replay()
        torch.npu.synchronize()
        clock.capture_posterior()
        report = clock.finish_replay()
        # All peers must have read the final verdict before rank zero releases the store.
        dist.barrier()
    del clock
    if report["validation"] != "PASS_CONDITIONAL" or not report["timing_budget_pass"]:
        raise RuntimeError(f"{name} failed cross-server clock checks")
    starts, ends = marks.cpu().tolist()
    if any(a[0] or b[0] or a[1] != a[2] or b[1] != b[2] for a, b in zip(starts, ends)):
        raise RuntimeError(f"{name} device stamp overwritten")
    timings = [(b[1] - a[2]) / 1000 for a, b in zip(starts, ends)]
    return output, timings


def compiler_options():
    return dict(
        clone_input=False,
        static_kernel_compile=True,
        disable_static_kernel_compile_cache=False,
        capture_error_mode="relaxed",
        force_eager=True,
    )


def shared_args(bs, experts, group, rank, ids, weights):
    return dict(
        expert_ids=ids,
        expert_scales=weights,
        x_active_mask=None,
        group_ep=group,
        ep_rank_id=rank,
        ep_world_size=WORLD,
        tp_world_size=1,
        expert_shard_type=0,
        shared_expert_num=0,
        shared_expert_rank_num=0,
        moe_expert_num=experts,
        global_bs=WORLD * bs,
        elastic_info=None,
        zero_expert_num=0,
        copy_expert_num=0,
        const_expert_num=0,
        comm_alg="hierarchy",
    )


def run_combine(combine, out, expanded, shared):
    return combine(
        expand_x=expanded,
        assist_info_for_combine=out[2],
        ep_send_counts=out[4],
        tp_send_counts=out[5],
        expand_scales=out[6],
        shared_expert_x=None,
        ori_x=None,
        const_expert_alpha_1=None,
        const_expert_alpha_2=None,
        const_expert_v=None,
        comm_quant_mode=0,
        enable_pre_reduce=True,
        **shared,
    )


def compile_grid(args, rank, group, vendor):
    """Install all distinct static D and C kernels for this launch in one compiler pass."""
    from time import perf_counter

    import torch
    import torch.distributed as dist
    import torch_npu

    class Batch(torch.nn.Module):
        def forward(self, examples):
            outputs = []
            for x, scales, shared, expanded in examples:
                out = torch_npu.npu_moe_distribute_dispatch_v2(
                    x=x, expert_token_nums_type=1, quant_mode=2, scales=scales, **shared
                )
                outputs.append(
                    run_combine(
                        torch_npu.npu_moe_distribute_combine_v2, out, expanded, shared
                    )
                )
            return tuple(outputs)

    start = perf_counter()
    unique = {}
    for shape in args.matrix:
        unique.setdefault(shape[:3], shape)
    # Only the shape pass uses these temporary activations. The measured graphs
    # get new inputs, the identity GEMM and the same conditioning as before.
    max_bs, h, experts = max(unique)
    # The compile inputs are read-only. Use one contiguous allocation so the
    # largest BS determines the BF16 reservation even for a long list.
    factor = WORLD * min(TOPK, experts // WORLD)
    dummy = torch.zeros((factor * max_bs, h), dtype=torch.bfloat16, device="npu")
    scales = shared_smooth(h, experts, False)
    check_shared_rows(scales)
    scales = scales.npu()
    examples = []
    for (bs, hidden, count), shape in unique.items():
        if (hidden, count) != (h, experts):
            raise ValueError("EP32 grid expects a single model per launch")
        if args.suite == "grid":
            ids = torch.from_numpy(args.prepared[shape][0][rank])
        else:
            ids = powers.inputs(bs, h, experts)[1][rank]
        ids = ids.contiguous().npu()
        x = torch.ones((bs, h), dtype=torch.bfloat16, device=ids.device)
        weights = torch.full(
            ids.shape, 1.0 / TOPK, dtype=torch.float32, device=ids.device
        )
        shared = shared_args(bs, experts, group, rank, ids, weights)
        examples.append((x, scales, shared, dummy[: factor * bs]))
    dist.barrier()
    torch._dynamo.reset()
    batch = torch.compile(
        Batch(),
        backend="npugraph_ex",
        dynamic=False,
        fullgraph=True,
        options=compiler_options(),
    )
    outputs = batch(tuple(examples))
    torch.npu.synchronize()
    if len(outputs) != len(unique):
        raise ValueError("Incomplete static shape pass")
    for shape, result in zip(unique, outputs):
        bs, h, experts = shape
        y = result[0] if isinstance(result, (tuple, list)) else result
        if tuple(y.shape) != (bs, h) or y.dtype != torch.bfloat16:
            raise ValueError(f"Invalid static shape pass output at {shape}")
        bindings(Path.cwd(), rank, bs, experts, vendor, 2)
    dist.barrier()
    if rank % LOCAL == 0:
        print(
            f"EP32 static batch shapes={len(unique)} seconds={perf_counter() - start:.3f}",
            flush=True,
        )
    # force_eager selects the installed kernels in this process. Keep the
    # compiled module alive until all case measurements have finished.
    return batch, (
        torch_npu.npu_moe_distribute_dispatch_v2,
        torch_npu.npu_moe_distribute_combine_v2,
    )


def operators():
    import torch
    import torch_npu

    class Dispatch(torch.nn.Module):
        def forward(self, **kwargs):
            return torch_npu.npu_moe_distribute_dispatch_v2(**kwargs)

    class Combine(torch.nn.Module):
        def forward(self, **kwargs):
            return torch_npu.npu_moe_distribute_combine_v2(**kwargs)

    return [
        torch.compile(
            module,
            backend="npugraph_ex",
            dynamic=False,
            fullgraph=True,
            options=compiler_options(),
        )
        for module in (Dispatch(), Combine())
    ]


def execute(shape, rank, group, cache, directory, vendor, args, compiled):
    import torch
    import torch.distributed as dist

    bs, h, experts = shape[:3]
    paired = args.suite in ("powers", "grid")
    timing = {}
    prefetch_rows = bs * TOPK
    if args.suite == "grid":
        array, metadata = args.prepared[shape]
        prefetch_rows = metadata["assigned"][rank]
        ids_cpu = torch.from_numpy(array)
        inputs = powers.inputs(bs, h, experts, ids_cpu)
    else:
        inputs = powers.inputs(bs) if paired else make_inputs(bs, h, experts)
    x, ids, weights = (a[rank].contiguous().npu() for a in inputs)
    smooth = None
    quant = dict(quant_mode=4, scales=None, y_dtype=24, x_dtype=15, scales_dtype=None)
    if args.quant == "int8":
        smooth = shared_smooth(h, experts, args.smooth == "row")
        check_shared_rows(smooth)
        quant = dict(quant_mode=2, scales=smooth.npu())
    dispatch, combine = compiled
    shared = shared_args(bs, experts, group, rank, ids, weights)

    def run_d():
        return dispatch(x=x, expert_token_nums_type=1, **quant, **shared)

    def run_c(out, expanded):
        return run_combine(combine, out, expanded, shared)

    check = cache is None
    dist.barrier()
    if paired:
        d_times, c_times, path = powers.measure(
            directory,
            inputs,
            rank,
            smooth,
            x,
            run_d,
            run_c,
            cache,
            experts=experts,
            clock_record=timing,
            prefetch_rows=prefetch_rows,
            grid_clocks=args.grid_clocks,
        )
    else:
        out, d_times = (
            (run_d(), []) if check else measure("D", run_d, x, cache, directory)
        )
        torch.npu.synchronize()
        routed, slots, path = verify_dispatch(out, inputs, rank, experts, smooth)
        expanded = torch.empty_like(out[0], dtype=torch.bfloat16)
        expanded[: bs * TOPK].copy_(expert_output(routed, slots, check))
        torch.npu.synchronize()

        dist.barrier()

        def run_combined():
            return run_c(out, expanded)

        result, c_times = (
            (run_combined(), [])
            if check
            else measure("C", run_combined, expanded[: bs * TOPK], cache, directory)
        )
        torch.npu.synchronize()
        y = result[0] if isinstance(result, (tuple, list)) else result
        if tuple(y.shape) != (bs, h) or y.dtype != torch.bfloat16:
            raise ValueError("Unexpected Combine output shape or dtype")
        expect_bits("Combine", y, combine_reference(inputs, rank, experts, check))
    record = bindings(Path.cwd(), rank, bs, experts, vendor, quant["quant_mode"])
    opportunities = route_opportunities(inputs[1], rank, experts)
    record.update(intra=path, route_opportunities=opportunities)
    record.update(
        rank=rank, bs=bs, hidden=h, experts=experts, checks=True, D=d_times, C=c_times
    )
    if not check:
        record.update(cache=cache.metadata(), clock="PASS_CONDITIONAL")
    local = (rank, d_times, c_times, path, opportunities)
    if args.suite == "grid":
        record.update(
            grid=metadata,
            version=args.version,
            timing=timing,
            prefetch_rows={"D": bs, "C": prefetch_rows},
        )
        local += (metadata, grid.proof(record, timing))
    elif args.grid_clocks is not None:
        record.update(timing=timing, prefetch_rows={"D": bs, "C": prefetch_rows})
    (directory / "rank.json").write_text(json.dumps(record, indent=2))
    if not check and not paired:
        checked = (
            args.results.resolve()
            / "check"
            / directory.parent.name
            / directory.name
            / "rank.json"
        )
        check_build(record, json.loads(checked.read_bytes()))
    rows = [None] * WORLD
    dist.all_gather_object(rows, local)
    if any(row[3] != path for row in rows):
        raise RuntimeError("Different intra paths or capacities across EP ranks")
    if [r[0] for r in rows] != list(range(WORLD)):
        raise RuntimeError("Incomplete EP32 rank set")
    summary = dict(
        bs=bs,
        hidden=h,
        experts=experts,
        checks=len(rows),
        intra=path,
        route_opportunities={k: sum(row[4][k] for row in rows) for k in opportunities},
        seed=SEED,
        quant_mode=quant["quant_mode"],
        smooth=args.smooth if smooth is not None else None,
        comm_quant_mode=0,
        enable_pre_reduce=True,
        phase="check" if check else "time",
        window_mib=int(os.environ["HCCL_BUFFSIZE"]),
    )
    if paired:
        series = {"D": [r[1] for r in rows], "C": [r[2] for r in rows]}
        summary.update(
            phase="paired",
            sweep=powers.sweep(),
            seed=powers.SEED,
            route_seed=powers.ROUTE_SEED,
            metric="Task Duration(us)",
            pairs=powers.PAIRS,
            warmup=1,
            drop_per_rank=powers.DROP,
            clock="PASS_CONDITIONAL",
            ranks=series,
            D=powers.stats(series["D"]),
            C=powers.stats(series["C"]),
        )
    elif not check:
        summary.update(
            D=summarize("D", [r[1] for r in rows]),
            C=summarize("C", [r[2] for r in rows]),
            warmup=WARMUP,
            drop_per_rank=DROP,
            clock="PASS_CONDITIONAL",
        )
    if args.suite == "grid":
        grid.attach(summary, rows, metadata, args.version)
    return summary


def run(args, library):
    rank = int(os.environ["RANK"])
    local = int(os.environ["LOCAL_RANK"])
    if (
        int(os.environ["WORLD_SIZE"]) != WORLD
        or int(os.environ["LOCAL_WORLD_SIZE"]) != LOCAL
        or not 0 <= rank < WORLD
        or local != rank % LOCAL
    ):
        raise ValueError("Use two contiguous groups of 16 NPU ranks")
    if os.environ.get("EP32_FLUSH", "1") != "1":
        raise ValueError("EP32_FLUSH=0 is incompatible with this measurement")
    vendor = Path(os.environ["EP32_OPP"]).resolve(strict=True)
    paired = args.suite in ("powers", "grid")
    shared = paired and args.bs is None
    prefix = "shared" if shared else f"bs{args.bs}"
    root = args.results / (prefix if paired else args.phase)
    work = root / f"rank{rank:02d}"
    work.mkdir(parents=True, exist_ok=False)
    if os.environ.get("EP32_DIAG_BS"):
        (work / "pid").write_text(str(os.getpid()))
        print(
            f"EP32 rank={rank} pid={os.getpid()} bs={args.bs} vendor={vendor}",
            flush=True,
        )
    # npugraph_ex installs once on the local group leader and shares the path.
    compiler = root / f"node{rank // LOCAL}"
    compiler.mkdir(exist_ok=True)
    os.chdir(compiler)
    os.environ.update(
        ASCEND_CACHE_PATH=str(work / "cache"),
        OWN_SYNC_STORE_HOST=os.environ["MASTER_ADDR"],
        ASCEND_MC2_EP32_SHARED_SCALES="1"
        if args.quant == "int8" and args.smooth == "matrix"
        else "0",
        OWN_SYNC_STORE_PORT=str(int(os.environ["MASTER_PORT"]) + 1),
        OWN_SYNC_FIRST_LEAD_NS="500000000" if paired else "1000000000",
        OWN_SYNC_GATE_INTERVAL_NS="16000000",
        HCCL_BUFFSIZE=str(args.window),
        DC_GATHER_DIRECT_QP="1",
        DC_GATHER_DIRECT_QP_CAPACITY="32",
    )
    import torch
    import torch_npu
    import torch.distributed as dist
    from cache_condition import CacheFlush

    torch.set_num_threads(1)
    torch_npu.npu.set_device(local)
    # A diagnostic launch keeps its independent graph and original log layout.
    # Group only multi-shape INT8 runs with a common communication window.
    batch_shapes = args.suite == "grid" or (
        shared and args.quant == "int8" and len(args.matrix) > 1
    )
    args.grid_clocks = powers.GridClocks() if batch_shapes else None
    dist.init_process_group(backend="hccl", timeout=timedelta(minutes=10))
    try:
        contract = (
            intra_mode(),
            args.matrix,
            args.phase,
            args.suite,
            args.quant,
            args.smooth,
            args.window,
            powers.sweep(),
        )
        if args.suite == "grid":
            contract += (args.version,)
        plans = [None] * WORLD
        dist.all_gather_object(plans, contract)
        if any(plan != contract for plan in plans):
            raise RuntimeError(
                "All ranks must run the same intra mode, input matrix and phase"
            )
        ep = dist.new_group(backend="hccl", ranks=list(range(WORLD)))
        if paired:
            # Match the EP and singleton TP communicator setup of the recorded 32P sweep.
            for peer in range(WORLD):
                comm = dist.new_group(backend="hccl", ranks=[peer])
                if peer == rank:
                    tp = comm
        group = ep._get_backend(torch.device("npu")).get_hccl_comm_name(rank)
        if paired:
            tp._get_backend(torch.device("npu")).get_hccl_comm_name(rank)
        cache = (
            CacheFlush(torch.device("npu", local), local, str(library))
            if args.phase != "check"
            else None
        )
        if batch_shapes:
            static_batch, compiled = compile_grid(args, rank, group, vendor)
        for shape in args.matrix:
            bs, h, experts = shape[:3]
            name = f"h{h}_e{experts}_bs{bs}"
            output = args.results / f"bs{bs}" if shared else root
            if args.suite == "grid":
                output = args.results / shape[3] / f"bs{bs}"
                print(f"EP32 grid rank={rank} {shape[3]} {name}", flush=True)
            directory = output / work.name / name
            directory.mkdir(parents=True)
            if not batch_shapes:
                torch._dynamo.reset()
                compiled = operators()
            summary = execute(
                shape, rank, group, cache, directory, vendor, args, compiled
            )
            if rank == 0 or (paired and local == 0):
                (output / f"{name}.json").write_text(json.dumps(summary, indent=2))
                print(
                    name,
                    args.phase,
                    "32/32",
                    summary["intra"],
                    summary["route_opportunities"],
                    {
                        op: summary[op]["mean" if paired else "mean_us"]
                        for op in SAMPLES
                        if op in summary
                    },
                    flush=True,
                )
            gc.collect()
            dist.barrier()
        if batch_shapes:
            del static_batch
    finally:
        try:
            if args.grid_clocks is not None:
                args.grid_clocks.close()
        finally:
            dist.destroy_process_group()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--suite", choices=("smoke", "full", "powers", "grid"), default="smoke"
    )
    parser.add_argument("--phase", choices=("check", "time", "paired"), default="check")
    parser.add_argument("--quant", choices=("int8", "mx"), default="int8")
    parser.add_argument("--smooth", choices=("matrix", "row"), default="matrix")
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--results", type=Path)
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--bs", type=int, choices=powers.BATCHES)
    parser.add_argument(
        "--previous", type=Path, default=os.environ.get("EP32_PREVIOUS") or None
    )
    parser.add_argument("--compare", action="store_true")
    args = parser.parse_args()
    if args.quant == "mx" and args.smooth != "matrix":
        parser.error("MX does not accept smooth scales")
    paired = args.suite in ("powers", "grid")
    if paired and args.quant == "int8" and args.smooth != "matrix":
        parser.error("Use identical expert rows for the paired INT8 sweep")
    shared = paired and powers.sweep() == "shared"
    if args.suite == "grid" and (
        args.quant != "int8"
        or not shared
        or args.bs is not None
        or args.compare
        or args.previous
    ):
        parser.error(
            "Grid requires shared INT8, EP32_GRID_BS and no baseline comparison"
        )
    if not paired and args.bs is not None:
        parser.error("--bs requires the powers suite")
    if not args.dry_run and not args.compare:
        if paired != (args.phase == "paired"):
            parser.error("Use --phase paired only with --suite powers or grid")
        if paired and not shared and args.bs is None:
            parser.error("The per_bs sweep requires a batch size for each process")
    if args.suite == "grid":
        grid.configure(args)
    else:
        args.matrix = [
            p for p in cases(args.suite) if args.bs is None or p[0] == args.bs
        ]
        args.window = max(window_mib(*shape) for shape in args.matrix)
        if shared:
            args.window = powers.sweep_window(powers.BATCHES[-1])
    if args.compare and (not paired or args.dry_run or args.bs is not None):
        parser.error("Comparison requires every batch in --suite powers")
    if args.dry_run:
        package = {}
        if args.suite == "grid":
            package.update(version=args.version, grid=args.matrix)
        if "EP32_OPP" in os.environ:
            package["prebuilt_op_para_bytes"] = check_prebuilt(
                Path(os.environ["EP32_OPP"]).resolve(strict=True), args.quant
            )
        print(
            json.dumps(
                dict(
                    cases=len(args.matrix),
                    batches=[p[0] for p in args.matrix] if paired else None,
                    quant=args.quant,
                    intra_mode=intra_mode(),
                    sweep=powers.sweep() if paired else None,
                    world=WORLD,
                    window_mib=args.window,
                    warmup=1 if paired else WARMUP,
                    samples={
                        op: WORLD * (powers.PAIRS - powers.DROP if paired else n - DROP)
                        for op, n in SAMPLES.items()
                    },
                    **package,
                )
            )
        )
        if not args.reference:
            return
    if not args.reference or not args.reference.is_dir():
        parser.error("--reference must point to the pinned reference checkout")
    source = args.reference = args.reference.resolve()
    if args.results:
        args.results = args.results.resolve()
    if not args.dry_run and (
        not args.results
        or source == args.results.resolve()
        or source in args.results.resolve().parents
    ):
        parser.error("--results must be outside the reference checkout")
    if args.compare:
        powers.compare(args)
        return
    if args.suite == "powers":
        powers.baseline(args)
        if args.bs is None:
            powers.previous(args)
    with tempfile.TemporaryDirectory(prefix="ep32-support-") as tmp:
        library = stage_support(source, tmp)
        if not args.dry_run:
            run(args, library)


if __name__ == "__main__":
    main()
