"""EP32 test-only pairwise cold-cache startup measurements, outside D/C timing."""

import ctypes
import json
import os
from pathlib import Path


def pair_samples(sent, received, mask, rank):
    """Times already mapped to rank zero, in ns. Do not subtract local clocks."""
    samples = []
    for iteration, (tx, rx) in enumerate(zip(sent, received)):
        if any(a[5] != b[5] or a[6:8] != [rank, rank ^ mask] or b[6:8] != [rank ^ mask, rank]
               for a, b in zip(tx, rx)):
            raise ValueError("Inconsistent peer, QP or generation in link probe")
        first = min(q[1] for q in tx)
        last = max(q[3] for q in rx)
        span = last - first
        samples.append(dict(iteration=iteration, first_submit_ns=first, last_seen_ns=last,
                            issue_us=(max(q[2] for q in tx) - first) / 1000,
                            observed_us=span / 1000, payload_GB_s=8192 * len(tx) / span if span > 0 else None))
    return samples


def run(buffer, runtime, args, rank, world, mode, graph, barrier, gather, clock):
    import torch

    lib = ctypes.CDLL(os.environ["EP32_LINK_PROBE_LIB"])
    launch = lib.ep32_probe_launch
    launch.argtypes = [ctypes.c_void_p] * 6 + [ctypes.c_uint32] * 2
    launch.restype = None
    device = f"npu:{runtime.device}"
    comm = runtime.low_latency_comm_args
    stream = runtime.stream
    state = torch.empty((8, 32), dtype=torch.uint8, device=device)
    outputs = torch.empty((args.num_iters, 8, 8192), dtype=torch.uint8, device=device)
    ticks = torch.empty((args.num_iters, 8, 8), dtype=torch.int64, device=device)
    links = [("fm_mte", 1, 0), ("clos_mte", 4, 0), ("roce", 16, 0)]
    if os.environ["DEEPEP_EP32_UDMA"] == "1":
        links.extend([("fm_udma", 1, 1), ("clos_udma", 4, 1)])
    root = Path(args.run_directory) / f"case_{args.case_id:05d}" / mode / "clock_graph"
    values = torch.arange(8192)[None, :] + torch.arange(8)[:, None] * 13
    for name, mask, udma in links:
        operation = "link_" + name
        directory = root / operation / f"rank_{rank:03d}"
        base = values + mask * 7 + udma
        payload = (base + rank * 11).to(torch.uint8).to(device)
        expected = (base + (rank ^ mask) * 11).to(torch.uint8)

        def invoke(index, peer_mask=mask):
            output = outputs[index]
            launch(stream.npu_stream, comm.data_ptr(), payload.data_ptr(), state.data_ptr(),
                   output.data_ptr(), ticks[index].data_ptr(), peer_mask, udma)
            return output

        def check(out):
            torch.testing.assert_close(out.cpu(), expected, atol=0, rtol=0)

        torch.npu.synchronize()
        barrier(args, operation + ".before_reset")
        invoke(0, 0)
        stream.synchronize()
        # graph() begins with the existing all-rank completion boundary.
        graph(buffer, invoke, args, operation, rank, world, mode, check=check, activation=payload)
        replay = directory / f"replay_{args.clock_align_replays - 1:02d}.json"
        model = json.loads(replay.read_text())["model"]
        raw = ticks.cpu().tolist()
        aligned = [[[clock.forward_reference(model, t) for t in q[:5]] + q[5:] for q in iteration]
                   for iteration in raw]
        peer = gather(args, aligned, operation + ".paired_times")[rank ^ mask]
        samples = pair_samples(aligned, peer, mask, rank)
        (directory / "link.json").write_text(json.dumps(dict(
            rank=rank, peer=rank ^ mask, name=name, bytes_per_lane=8192, tag_bytes=32,
            columns=["start", "first", "posted", "seen", "drained", "generation", "rank", "peer"],
            cycles=raw, samples=samples, tail=args.perf_tail, verified=len(raw)), indent=2) + "\n")
