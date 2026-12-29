# Agent1 EP32 R17 handoff

- Code branch: `agent1/ep32-direct-triple-r17`
- Operator commit: `44e005e`
- Protocol commit: `9e72c77`
- Protocol: `tests/ubx/PROTOCOL_EP32_DIRECT_TRIPLE_R17.md`
- Result branch: `agent1/ep32-direct-triple-r17-results`
- Result report: `tests/ubx/RESULT_EP32_DIRECT_TRIPLE_R17.md`
- Result directory: `tests/ubx/results/ep32-direct-triple-r17/`

R16 compiled and passed `combine.check.0/.1` on all 32 ranks. It stopped in the test harness graph clock calibration because 7 ranks reported 0/64 valid samples and the other ranks waited. R17 keeps the operator unchanged and reruns with `--clock-align --clock-align-mode stream`, while retaining ACL Graph, StaticKernel, L2 refresh plus valid activation prefetch, ICache flush, and full BS gate. Run BS1 first. Continue BS32/128/256/448/512 only after the BS1 gate passes.
