"""The six clean timings must come from one run. A faster sum is insufficient."""

import importlib.util
from pathlib import Path

import pytest


@pytest.fixture
def audit(monkeypatch):
    root = Path(__file__).parent
    monkeypatch.syspath_prepend(str(root))
    spec = importlib.util.spec_from_file_location("accept_ep32", root / "accept_ep32.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_separate_limits_and_r32_dispatch_floor(audit):
    targets = list(audit.read(Path(__file__).with_name("ep32_targets.csv")))
    rows = [dict(bs=r["bs"], operation=op, mode="clean", mean_us=r[f"reference_{op}_us"])
            for r in targets if r["r32_dispatch_us"] for op in ("dispatch", "combine")]
    assert [r["passed"] for r in audit.compare(rows, targets)] == [True] * 4 + [False, True]
    rows[4]["mean_us"] = 170.0
    rows[0]["mean_us"], rows[1]["mean_us"] = 29, 31
    assert [r["passed"] for r in audit.compare(rows, targets)] == [True, False] + [True] * 4
    for bad in (rows[:-1], rows + rows[:1], rows[:-1] + [dict(rows[-1], mean_us="nan")]):
        with pytest.raises(ValueError):
            list(audit.compare(bad, targets))


def test_accept_requires_real_plan_and_all_aligned_samples(audit):
    def case(n):
        measured = {"waits_verified": 10, "ranks": [{"rank": r, "kernel_us": [32.] * 10} for r in range(32)]}
        return dict(config=dict(B=n, H=4096, M=512, num_experts=640, num_topk=8, smooth="shared",
                                dtype="bf16", do_cpu_sync=False),
                    correctness="passed", dispatch=measured, dispatch_stages=measured,
                    combine=measured, combine_stages=measured,
                    comparison=dict(active_aiv=56, cold_cache=True, ep32_udma=True, local_world_size=16,
                                    route="normal", seed=0, warmup=5, num_iters=10, perf_tail=5,
                                    skip_check=False, source_revision="a"*40, source_dirty="0",
                                    do_handle_copy=0, sampling_protocol="tilexr-graph-wait-table-v1"))
    data = dict(status="completed", world_size=32, results=[case(n) for n in (1, 32, 512)])
    assert audit.check_run(data) == "a"*40
    sample = data["results"][-1]
    sample["combine_input"] = "isolated"
    with pytest.raises(ValueError, match="connected"):
        audit.check_run(data)
    del sample["combine_input"]
    sample["comparison"]["source_revision"] = "b"*40
    with pytest.raises(ValueError, match="source_revision"):
        audit.check_run(data)
    sample["comparison"]["source_revision"] = "a"*40
    sample["combine"]["ranks"][0]["kernel_us"].pop()
    with pytest.raises(ValueError, match="Incomplete"):
        audit.check_run(data)
