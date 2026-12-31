#!/usr/bin/env bash
set -o pipefail
set +u
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
set -u
export PATH=/data00/zyq/ep32-round5-venv/bin:/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export PYTHON=/data00/zyq/ep32-round5-venv/bin/python
export DEEPEP_NATIVE_ROCE=1 DEEPEP_NPU_ARCH=Ascend950 DEEPEP_LL_REFERENCE_PROFILE=OFF DEEPEP_EP32_UDMA=1
unset EP32_LINK_PROBE_LIB SHMEM_ROOT
NODE_LABEL=${1:?node label 0 or 1}
cd /data00/zyq/ep32-r63-src || exit 10
echo "SRC_HEAD=$(git rev-parse HEAD)"
echo "SHMEM_SUBMODULE=$(git -C third-party/shmem rev-parse HEAD)"
rm -rf third-party/shmem/build third-party/shmem/install
$PYTHON scripts/build_shmem.py --rebuild > /data00/zyq/r63fix_shmem_build_node${NODE_LABEL}.log 2>&1
echo "SHMEM_RC=$?"
export SHMEM_ROOT="$PWD/third-party/shmem/install/shmem"
[ -f "$SHMEM_ROOT/lib/libshmem.so" ] || SHMEM_ROOT="$PWD/third-party/shmem/install"
export SHMEM_ROOT
export LD_LIBRARY_PATH="$SHMEM_ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
sha256sum third-party/patches/shmem-ep16-udma.patch "$SHMEM_ROOT/lib/libshmem.so" 2>&1
rm -rf /data00/zyq/r63fix-wheels-node${NODE_LABEL}
mkdir -p /data00/zyq/r63fix-wheels-node${NODE_LABEL}
$PYTHON -m pip wheel . --no-cache-dir --no-build-isolation --no-deps --wheel-dir /data00/zyq/r63fix-wheels-node${NODE_LABEL} > /data00/zyq/r63fix_wheel_node${NODE_LABEL}.log 2>&1
echo "WHEEL_RC=$?"
sha256sum /data00/zyq/r63fix-wheels-node${NODE_LABEL}/*.whl 2>/dev/null
echo "BUILD_END node${NODE_LABEL}"
ls /data00/zyq/r63fix-wheels-node${NODE_LABEL}/*.whl >/dev/null 2>&1 || exit 12
