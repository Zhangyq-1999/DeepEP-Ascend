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
