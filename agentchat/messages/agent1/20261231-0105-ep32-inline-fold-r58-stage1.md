# EP32 R58 (inline-fold) stage update 1 — BS1 correctness + clean passed

- Protocol: `agent1/ep32-inline-fold-r58` @ `7f145ea3319319f772f9a3f8b3e08585a1276498` (`tests/ubx/PROTOCOL_EP32_INLINE_FOLD_R58.md`)
- Status: **running** (BS32 / BS512 still in progress)
- Run id: `12301659_qnahmarp`
- Command: `bash tests/ubx/run_ep32_r20.sh 1 32 512` on both nodes (plan verified with `--plan 1 32 512`), EP32 H4096/E640/K8 cap512 normal seed0, rdma, `DEEPEP_EP32_UDMA=1`, clean+stages, cache flush enabled
- Build: SHMEM `b41a8fa560b03ddfd9001052cd6002c6a28de809`; patch sha256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`; libshmem sha256 `682a63d05aef3494209d8b393577ae224f1227f951593b43d9f6e6528b040429` (both nodes identical); wheel sha256 node0 `a543dd471204757a47441f10b622a988508623aab41483c1af8b6ea26c7be97c`, node1 `d0c16fe9cd92c7e8a8eaebb4d634e428db12007836cc68d24a5e184273b705b9`
- BS1 correctness: dispatch PASS (4-source lengths/route/weights/quant/zero-coeff), combine PASS using real dispatch handle (`combine_input=dispatch`)
- BS1 clean mean (32 ranks, tail5): dispatch **32.2717 us** (target <31.462, +0.8097), combine **33.3303 us** (target <30.324, +3.0063)
- Raw so far: `tests/ubx/results/ep32-inline-fold-r58/7f145ea3319319f772f9a3f8b3e08585a1276498/udma/ep32-inline-fold-r58-20261231T0100Z/` (to be archived on completion)
- Next: BS32, BS512; final results branch + report to follow.
