# EP32 R60 (short-pipeline) stage update 1 — BS1/BS32 clean done, BS512 in progress

- Protocol: `agent1/ep32-short-pipeline-r60` @ `c6c35627d05c0d7c8aec770b465e0bf5bba48642` (`tests/ubx/PROTOCOL_EP32_SHORT_PIPELINE_R60.md`)
- Status: **running** (BS512 dispatch stages done; BS512 combine pending)
- Run id: `12301945_3_fvq1m7`
- Env: EP32 2x16, H4096, E640, K8, cap512, normal seed0, rdma, `DEEPEP_EP32_UDMA=1`, clean+stages, L2 flush + activation refill, clock-align graph; master port 53371 (new), shared exclusive flock `/data01/tiger/ep32.device.lock` held on both hosts for the full window (inodes unchanged)
- Build (both nodes `REQ_RC/SHMEM_RC/WHEEL_RC/INSTALL_RC=0`): SHMEM submodule `b41a8fa560b03ddfd9001052cd6002c6a28de809`, libshmem sha256 `c067c94ea3e000f7c109b128bcd140fdcd666bff6c109db0cadb098eb08af8a6` (both nodes identical), patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; wheel sha256 node0 `06d5542cedcc9b1beedf07dc0d61aebcdee35968c3eecbb98c3f451d8c2ea02d`, node1 `50ebcdcb111b92d4b9e1caffa35361b51ccefe99472142f26f7e6c4489f81ed3`
- Correctness so far: BS1 dispatch PASS + combine PASS (combine_input=dispatch); BS32 dispatch PASS + combine PASS; BS512 dispatch clean PASS
- Clean mean (32 ranks pooled tail5), targets from protocol doc:

| BS | Dispatch us | Target | Combine us | Target |
|---:|---:|---:|---:|---:|
| 1 | 32.5338 | <31.462 | 33.3223 | <30.324 |
| 32 | 39.2872 | <36.417 | 45.8302 | <39.341 |
| 512 | 172.5336 | <203.713 | pending | <200.000 |

- Stages mean so far: BS1 D 34.3192 / C 41.5000; BS32 D 42.0479 / C 52.8356; BS512 D 181.5879 / C pending
- Raw so far: `/data00/zyq/ep32-r60-src/benchmark-runs/12301945_3_fvq1m7/` on both nodes; final archive to `tests/ubx/results/ep32-short-pipeline-r60/c6c35627d05c0d7c8aec770b465e0bf5bba48642/udma/ep32-short-pipeline-r60-20261231T0340Z/`
- Next: BS512 combine clean+stages, then merge/verify, results branch `agent1/ep32-short-pipeline-r60-results` + `tests/ubx/RESULT_EP32_SHORT_PIPELINE_R60.md`.
