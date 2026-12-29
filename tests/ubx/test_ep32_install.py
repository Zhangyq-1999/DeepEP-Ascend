import runpy
from pathlib import Path

import pytest


check = runpy.run_path(str(Path(__file__).with_name("check_ep32_install.py")))


def test_ep32_rejects_old_jit_layout(tmp_path):
    root = check["ROOT"]
    for name in check["HEADERS"]:
        target = tmp_path / name
        target.parent.mkdir(exist_ok=True, parents=True)
        src = root / ("deep_ep/" + name if name.startswith("include/") else name.split("/", 1)[1])
        target.write_bytes(src.read_bytes())
    assert len(check["audit"](root, tmp_path)) == len(check["HEADERS"])
    layout = tmp_path / "include/deep_ep/layout/ep/ep32_roce_protocol.hpp"
    layout.write_text(layout.read_text().replace("4U * 32U;", "32U;"))
    with pytest.raises(RuntimeError, match="ep32_roce_protocol.hpp"):
        check["audit"](root, tmp_path)
