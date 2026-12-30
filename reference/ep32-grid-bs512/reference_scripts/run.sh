#!/usr/bin/env bash
# Copyright (c) 2026 Huawei Technologies Co., Ltd.
# This program is free software, you can redistribute it and/or modify it under the terms and conditions of
# CANN Open Software License Agreement Version 2.0 (the "License").
# Please refer to the License for details. You may not use this file except in compliance with the License.
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY, OR FITNESS FOR A PARTICULAR PURPOSE.
# See LICENSE in the root of the software repository for the full text of the License.

set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
master=${1:?usage: bash run.sh MASTER_ADDR NODE_RANK [powers|grid|smoke|full] [mx|int8] [matrix|row]}
node=${2:?set NODE_RANK to 0 or 1}
suite=${3:-powers}
quant=${4:-int8}
smooth=${5:-matrix}
port=${EP32_PORT:-29560}
if [[ ! $node =~ ^[01]$ || ! $port =~ ^[1-9][0-9]{3,4}$ ]] || (( port >= 65535 )); then
    echo "Invalid node rank or master port" >&2
    exit 2
fi
if [[ $quant == mx && $smooth != matrix ]]; then
    echo "MX does not accept smooth scales" >&2
    exit 2
fi
if [[ ${EP32_FLUSH-1} != 1 ]]; then
    echo "EP32 measurements require L2 and ICache conditioning on every iteration" >&2
    exit 2
fi
export EP32_FLUSH=1
export EP32_SWEEP="${EP32_SWEEP-per_bs}"
export DC_EP32_INTRA_MODE="${DC_EP32_INTRA_MODE-unified}"
: "${EP32_OPP:?set EP32_OPP to the newly built ep32_roce_transformer vendor directory}"
: "${EP32_REFERENCE:?set EP32_REFERENCE to the read-only reference checkout}"
: "${EP32_RESULTS:?set EP32_RESULTS to a new run directory outside both checkouts}"
export EP32_OPP
EP32_OPP=$(realpath -e "$EP32_OPP")
reference=$(realpath -e "$EP32_REFERENCE")
results=$(realpath -m "$EP32_RESULTS")
if [[ $results == "$reference" || $results == "$reference"/* || -e $results ]]; then
    echo "Use an unused results directory outside the reference checkout" >&2
    exit 2
fi
api="$EP32_OPP/op_api/lib/libcust_opapi.so"
tiling="$EP32_OPP/op_impl/ai_core/tbe/op_tiling/lib/linux/x86_64/libcust_opmaster_rt2.0.so"
if ! grep -aqF DC_GATHER_DIRECT_QP_CAPACITY "$api" ||
    ! grep -aqF ASCEND_MC2_EP32_SHARED_SCALES "$tiling"; then
    echo "Expected the intra routing package with direct queues and shared INT8 tiling" >&2
    exit 1
fi
args=(--reference "$reference" --results "$results" --suite "$suite" --quant "$quant" --smooth "$smooth")
if [[ -n ${EP32_DIAG_BS:-} ]]; then
    if [[ $suite != powers ]]; then
        echo "EP32_DIAG_BS requires the powers suite" >&2
        exit 2
    fi
    args+=(--bs "$EP32_DIAG_BS")
fi
python3 -B "$here/bench.py" "${args[@]}" --dry-run
export ASCEND_CUSTOM_OPP_PATH="$EP32_OPP:"
export LD_LIBRARY_PATH="$EP32_OPP/op_api/lib:${LD_LIBRARY_PATH:-}"
export HCCL_OP_EXPANSION_MODE=AIV HCCL_SOCKET_FAMILY=AF_INET
export HCCL_SOCKET_IFNAME="${HCCL_SOCKET_IFNAME:-eth1}" HCCL_RDMA_SL="${HCCL_RDMA_SL:-5}" HCCL_RDMA_TC="${HCCL_RDMA_TC:-132}"
export GLOO_SOCKET_IFNAME="$HCCL_SOCKET_IFNAME" OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
launcher=(torchrun --nnodes=2 --nproc-per-node=16 --node-rank="$node" --master-addr="$master" --master-port="$port")
if [[ -n ${EP32_DIAG_BS:-} ]]; then
    # Keep per-PID CANN logs separate from the official sweep, including on failure.
    mkdir -p "$results/cann"
    export ASCEND_PROCESS_LOG_PATH="$results/cann" ASCEND_SLOG_PRINT_TO_STDOUT=0
    export ASCEND_MODULE_LOG_LEVEL=OP=0:HCCL=1
    status=0
    "${launcher[@]}" "$here/bench.py" "${args[@]}" --phase paired || status=$?
    report=0
    python3 -B "$here/diagnose.py" "$results" "$node" "$EP32_DIAG_BS" "$quant" || report=$?
    if (( status != 0 )); then
        exit "$status"
    fi
    exit "$report"
elif [[ $suite == grid ]]; then
    "${launcher[@]}" "$here/bench.py" "${args[@]}" --phase paired
    python3 -B "$here/grid_report.py" pack --node "$node" --root "$results"
elif [[ $suite == powers ]]; then
    # Keep the 6051 MiB shared-communicator run separate from the
    # per-point window sizes used by the older archived measurements.
    if [[ $EP32_SWEEP == shared ]]; then
        "${launcher[@]}" "$here/bench.py" "${args[@]}" --phase paired
    else
        for bs in 1 32 512; do
            "${launcher[@]}" "$here/bench.py" "${args[@]}" --phase paired --bs "$bs"
        done
    fi
    python3 -B "$here/bench.py" "${args[@]}" --compare
else
    for phase in check time; do
        "${launcher[@]}" "$here/bench.py" "${args[@]}" --phase "$phase"
    done
fi
