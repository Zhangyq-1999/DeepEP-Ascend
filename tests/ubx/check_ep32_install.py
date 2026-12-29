"""Check the interpreter's actual installed EP32 headers before reserving devices."""

import hashlib
from importlib.machinery import PathFinder
import json
from pathlib import Path
import sys
import sysconfig


ROOT = Path(__file__).resolve().parents[2]
HEADERS = (
    "include/deep_ep/impls/ep/dispatch.hpp",
    "include/deep_ep/impls/ep/dispatch_ep32_urma.hpp",
    "include/deep_ep/layout/ep/ep32_roce_protocol.hpp",
    "_kernel_src/csrc/ubx/kernels/combine_entry.h",
    "_kernel_src/csrc/ubx/kernels/combine_ep32.h",
    "_kernel_src/csrc/ubx/kernels/combine_ep32_codec.h",
)


def audit(root, installed):
    hashes = {}
    for name in HEADERS:
        source = root / ("deep_ep" if name.startswith("include/") else ".") / name.removeprefix("_kernel_src/")
        expected = hashlib.sha256(source.read_bytes()).hexdigest()
        actual = hashlib.sha256((installed / name).read_bytes()).hexdigest()
        if expected != actual:
            raise RuntimeError(f"EP32 wheel mismatch: {name} source={expected} installed={actual} "
                               f"in {installed}. Install the matching wheel in {sys.executable}. "
                               "PYTHONPATH does not select the LL test wheel.")
        hashes[name] = actual
    return hashes


def main():
    # Mirror _import_installed_deep_ep. A --target install on PYTHONPATH can
    # otherwise shadow the interpreter's purelib only in the preflight.
    paths = list(dict.fromkeys(sysconfig.get_path(k) for k in ("purelib", "platlib")))
    spec = PathFinder.find_spec("deep_ep", paths)
    if spec is None or not spec.origin:
        raise RuntimeError(f"Missing installed deep_ep in {sys.executable}")
    installed = Path(spec.origin).resolve().parent
    print(json.dumps({"python": sys.executable, "package": str(installed), "sha256": audit(ROOT, installed)}))


if __name__ == "__main__":
    main()
