#!/usr/bin/env bash
# Start once on each host. Do not replace the shared Python environment.
set -euo pipefail
cd "$(dirname "$0")/../.."
export DEEPEP_LL_BACKEND=rdma
export DEEPEP_EP32_UDMA="${DEEPEP_EP32_UDMA:-1}"
export DEEPEP_LL_RUN_REVISION="$(git rev-parse HEAD)"
export DEEPEP_LL_RUN_DIRTY="$(git status --porcelain --untracked-files=no | wc -l | tr -d ' ')"
plan=""
if [[ "${1:-}" == --plan ]]; then
    plan=--plan
    shift
    NODE_RANK="${NODE_RANK:-0}"
else
    : "${MASTER_ADDR:?set rank-zero address}" "${MASTER_PORT:?set TCPStore port}"
    : "${NODE_RANK:?0 or 1}" "${DEEPEP_SHMEM_ENDPOINT:?set SHMEM endpoint}"
    : "${SPOT_CACHE_LIB:?set absolute path to moe-comm-bench libspot_cache_flush.so}"
    [[ -r "$SPOT_CACHE_LIB" ]] || { echo "Missing cache library: $SPOT_CACHE_LIB" >&2; exit 2; }
fi
[[ "$DEEPEP_EP32_UDMA" =~ ^[01]$ && "$NODE_RANK" =~ ^[01]$ ]] || exit 2
if [[ -z "$plan" ]]; then
    : "${EP32_WHEEL:?set EP32_WHEEL to the wheel built from the tested checkout}"
    [[ -f "$EP32_WHEEL" && "$EP32_WHEEL" == *.whl ]] || { echo "Invalid EP32_WHEEL: $EP32_WHEEL" >&2; exit 2; }
    run_root="$(mktemp -d "${TMPDIR:-/tmp}/ep32-dc.XXXXXXXX")"
    export EP32_PACKAGE_ROOT="$run_root/pkg" EP_JIT_CACHE_DIR="$run_root/jit" DJ_JIT_CACHE_DIR="$run_root/jit"
    export EP32_WHEEL_SHA256="$(sha256sum "$EP32_WHEEL" | cut -d' ' -f1)"
    echo "EP32 wheel=$EP32_WHEEL_SHA256 root=$run_root source=$DEEPEP_LL_RUN_REVISION"
    "${PYTHON:-python3}" -m pip --isolated install --no-index --no-deps --no-compile --ignore-installed \
        --target "$EP32_PACKAGE_ROOT" "$EP32_WHEEL"
    export PYTHONPATH="$EP32_PACKAGE_ROOT${PYTHONPATH:+:$PYTHONPATH}"
fi
# Standalone node launcher, not a torchrun child.
unset LOCAL_RANK LOCAL_WORLD_SIZE RANK WORLD_SIZE
unset EP32_DISPATCH_SWEEP
scope=""
if [[ "${1:-}" == --dispatch-only ]]; then
    scope=--dispatch-only
    shift
fi
if [[ $# == 1 && "$1" == --boundary ]]; then
    export EP32_DISPATCH_SWEEP=1
    set -- 1 32 512 64 96 112 120 124 126 127 128 129 130 132 136 144 160 192 256
elif [[ $# == 0 || ( $# == 1 && "$1" == --mid ) ]]; then
    set -- 32 64 128
fi
for bs in "$@"; do [[ "$bs" =~ ^[1-9][0-9]*$ ]] && (( bs <= 512 )) || exit 2; done
exec "${PYTHON:-python3}" tests/elastic/test_ep_low_latency.py ${plan:+"$plan"} \
    ${scope:+"$scope"} --backend rdma --group-backend tcpstore --num-nodes 2 --num-processes 16 --node-rank "$NODE_RANK" \
    --num-tokens "$@" --num-max-tokens-per-rank 512 --num-bytes 8589934592 \
    --hidden 4096 --num-experts 640 --num-topk 8 --dtype bf16 --smooth shared --route normal --seed 0 \
    --do-cpu-sync 0 --do-handle-copy 0 --warmup 5 --num-iters 10 --perf-tail 5 \
    --clock-align --clock-align-mode graph --clock-align-lead-us 2000000 --clock-align-interval-us 50000 \
    --clock-align-replays 1 --ep32-cache-lib "${SPOT_CACHE_LIB:-libspot_cache_flush.so}" --ep32-stages
