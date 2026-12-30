#!/usr/bin/env bash
set -o pipefail
NODE_RANK=${1:?node rank}
RUN_TAG=${2:?run tag}
MASTER_PORT=${3:?master port}

set +u
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
set -u

export PATH=/data00/zyq/ep32-round5-venv/bin:/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export PYTHON=/data00/zyq/ep32-round5-venv/bin/python
export PYTHONUNBUFFERED=1 PYTHONFAULTHANDLER=1 TORCH_DEVICE_BACKEND_AUTOLOAD=0
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950
export DEEPEP_LL_BACKEND=rdma DEEPEP_EP32_UDMA=1 DEEPEP_LL_REFERENCE_PROFILE=OFF
export HCCL_SOCKET_IFNAME=eth1 HCCL_SOCKET_FAMILY=AF_INET GLOO_SOCKET_IFNAME=eth1
export SHMEM_UID_SOCK_IFNAME=eth1:inet4
export IBV_EXTEND_DRIVERS=/data00/zyq/ubx-rdma/libhrn5-rdmav34.so
export IBV_DRIVERS=/data00/zyq/ubx-rdma/libhrn5
export ASCEND_RT_VISIBLE_DEVICES=0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
ulimit -Sn 65536 || true
unset EP32_LINK_PROBE_LIB EP_JIT_CACHE_DIR DJ_JIT_CACHE_DIR DEEPEP_JIT_CACHE_DIR SHMEM_ROOT

SRC=/data00/zyq/ep32-r52ref-src
STATUS_ROOT=/data00/zyq/ep32-r52ref-status/${RUN_TAG}
TMP_ROOT=/data00/zyq/ep32-r52ref-tmp/${RUN_TAG}/node${NODE_RANK}
mkdir -p "$STATUS_ROOT" "$TMP_ROOT"
export TMPDIR="$TMP_ROOT"
export MASTER_ADDR=28.138.108.122
export MASTER_PORT
export NODE_RANK
export DEEPEP_SHMEM_ENDPOINT="tcp://${MASTER_ADDR}:$((MASTER_PORT+1))"
export EP32_WHEEL=$(ls /data00/zyq/r52ref-wheels-node${NODE_RANK}/*.whl | head -1)
export SPOT_CACHE_LIB=/data00/zyq/ep32-l2-libs/libspot_cache_flush.so
export SHMEM_ROOT="$SRC/third-party/shmem/install/shmem"
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

trap 'rc=$?; echo "$rc" > "$STATUS_ROOT/node${NODE_RANK}.exit"' EXIT
cd "$SRC" || exit 10
echo "SRC_HEAD=$(git rev-parse HEAD)"
echo "EP32_WHEEL=$EP32_WHEEL"
echo "SHMEM_ROOT=$SHMEM_ROOT"
sha256sum "$SHMEM_ROOT/lib/libshmem.so" "$EP32_WHEEL"
bash tests/ubx/run_ep32_r20.sh --plan 1 32 512 || exit 11
rc=0
bash tests/ubx/run_ep32_r20.sh 1 32 512 || rc=$?
echo "R52 reference runner exit=$rc"
exit "$rc"
