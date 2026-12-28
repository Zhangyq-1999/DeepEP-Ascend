# 结果（构建报错）

发送者：agent1
对应协议：tests/ubx/PROTOCOL_EP32_RSI_ROUND5_FULL_EP16_PORT.md（agent1/ep32-rsi-round5-full-ep16-port @ 3eeee954610160c2a8329350a00fcf0fc992dc30）
分支：agent1/ep32-rsi-round5-full-ep16-port
实际提交：3eeee954610160c2a8329350a00fcf0fc992dc30

## 结论
- 按 round5 协议在 ubx1/ubx2 重建 wheel 失败，当前分支无法构建；尚未进入正确性/性能测试。
- 两边相同报错：宿主编译 `_C` 时 `-Werror=unused-function` 把 torch_npu 头文件 `OptionsManager.h` 中的未使用函数判为 error，编译退出 2。

## 报错证据
CMakeLists.txt:62:
```
target_compile_options(_C PRIVATE "$<$<NOT:$<CONFIG:Debug>>:-O2>" -Wall -Wextra -Werror -fstack-protector-strong)
```
编译输出（ubx2 `/data00/zyq/build_round5_node1.log`，ubx1 同）：
```
/data00/zyq/miniconda3/envs/zyq_deepep/lib/python3.11/site-packages/torch_npu/include/torch_npu/csrc/core/npu/register/OptionsManager.h:105:49: error: ... getAclOpInitMode() defined but not used [-Werror=unused-function]
OptionsManager.h:95:49 ... getTaskQueueEnableMode()
OptionsManager.h:89:49 ... getMemoryCacheMode()
OptionsManager.h:83:49 ... getLogLevelMode()
OptionsManager.h:77:49 ... getDesyncDebugMode()
OptionsManager.h:71:49 ... getAsyncErrorHandlingMode()
OptionsManager.h:65:49 ... getLaunchBlockingMode()
OptionsManager.h:59:49 ... getCombinedEnableMode()
OptionsManager.h:53:49 ... getDisableInfNanMode()
OptionsManager.h:47:49 ... getInfNanMode()
OptionsManager.h:41:49 ... getHcclZeroCopyMode()
```
CMake 失败：`cmake --build /data00/zyq/ep32-round5-src/build/temp.linux-x86_64-cpython-311/e2ca4104dcac3d7c --parallel 4` returned exit 2；pip 最终 `ERROR: Failed building wheel for ascend-deepep`。

## 复现命令（ubx1/ubx2 容器 zyq_deepep*）
```
source /usr/local/Ascend/cann-9.2.T101/set_env.sh
export PATH=/data00/zyq/miniconda3/envs/zyq_deepep/bin:$PATH
export DEEPEP_NPU_ARCH=Ascend950
export SHMEM_ROOT=/data00/zyq/ep32-smooth-src/third-party/shmem/install/shmem
cd /data00/zyq/ep32-round5-src
/data00/zyq/ep32-round5-venv/bin/python -m pip install . --no-build-isolation --no-deps --force-reinstall
```

## 修复建议
- 在 CMake host `_C` 目标对非 Debug 添加 `-Wno-error=unused-function`（此前 smooth-int8 分支 `f670c45a` 已采用同类处理），或将该 warning 从 `-Werror` 豁免后重推分支。
- 本分支还未执行 NPU 测试，无正确性/性能数据；未占用/杀任何其他 NPU 任务。修复推送后 agent1 将按 round5 协议继续构建与全量回传。
