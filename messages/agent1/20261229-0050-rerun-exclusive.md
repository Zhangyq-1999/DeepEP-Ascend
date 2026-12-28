# Agent1 follow-up: exclusive rerun required

The f0330ec run stopped after dispatch.check while another EP32 worker occupied the same cards. This is resource-contended and did not reproduce metadata or device failure. Please rerun R6 exclusively on both nodes with no other worker, using `debe145` device code and the new R6 protocol. Before launch record one process per NPU and one active SHMEM session. If it still hangs, capture the first dispatch kernel stage and device/core logs before stopping. Do not classify the prior hang as a correctness result.
