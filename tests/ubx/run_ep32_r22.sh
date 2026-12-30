#!/usr/bin/env bash
# Build a test-only kernel once per host. The wheel and public API are unchanged.
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ "${1:-}" == --plan ]]; then
    echo 'Before the first measured case: peer XOR 1 and 4 via MTE, XOR 16 via RoCE, XOR 1 and 4 via UDMA when enabled.' >&2
    exec bash tests/ubx/run_ep32_r20.sh "$@"
fi
: "${ASCEND_HOME_PATH:?source the CANN environment first}"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
asc="$ASCEND_HOME_PATH/asc"
platform="$ASCEND_HOME_PATH/$(uname -m)-linux"
if [[ ! -d "$asc/include" ]]; then asc="$platform/asc"; fi
# The wheel and probe must use the headers and doorbell mode from the same
# installed SDK. A prebuilt install can exist without the source checkout.
shmem="${SHMEM_ROOT:-third-party/shmem/install/shmem}"
pi="$("${PYTHON:-python3}" -c 'import json, sys; print(json.load(open(sys.argv[1]))["build"]["hns_1825_pi_on_chip"])' "$shmem/deepep-sdk.json")"
export EP32_LINK_PROBE_LIB="$tmp/libep32_link_probe.so"
bisheng -xasc -O2 --npu-arch=dav-3510 -std=c++17 --cce-auto-infer-kernel-type=false \
    -mllvm -enable-hiipu-vf-loop-unroll -mllvm -cce-aicore-dcpreload-args=false \
    -DCATLASS_ARCH=3510 -DUSE_SIMT -DL2_CACHE_HINT -DDEEPEP_LL_RDMA=1 \
    -DACLSHMEMI_RDMA_K_BACKEND_HNS_1825=1 -DACLSHMEMI_HNS_1825_PI_ON_CHIP="$pi" \
    -Ideep_ep/include -Icsrc -I"$shmem/include" -I"$shmem/src" -I"$shmem/src/device" -I"$shmem/src/device_simt" \
    -I"$asc/include/adv_api" -I"$asc/include" -I"$asc/include/basic_api" -I"$asc/include/c_api" -I"$asc/impl" \
    -I"$platform/ascendc/include/highlevel_api" -I"$platform/include" -I"$ASCEND_HOME_PATH/include" \
    -fPIC -c tests/ubx/ep32_link_probe.asc -o "$tmp/probe.o"
bisheng --cce-fatobj-link -shared -Wl,--no-undefined -L"$ASCEND_HOME_PATH/lib64" -L"$platform/lib64" "$tmp/probe.o" \
    -lascendcl -lruntime -o "$EP32_LINK_PROBE_LIB"
if [[ "${1:-}" == --build-probe ]]; then
    echo "EP32 link probe compiled and linked"
    exit 0
fi
bash tests/ubx/run_ep32_r20.sh "$@"
