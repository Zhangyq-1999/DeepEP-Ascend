# EP32 R58 (inline-fold) stage update 2 — BS32 correctness + clean passed

- Protocol: `agent1/ep32-inline-fold-r58` @ `7f145ea3319319f772f9a3f8b3e08585a1276498`
- Status: **running** (BS512 in progress)
- Run id: `12301659_qnahmarp`; single init, BS order 1 -> 32 -> 512, clean+stages, rdma udma=1
- BS32 correctness: dispatch PASS, combine PASS using real dispatch handle (`combine_input=dispatch`)
- BS32 clean mean (32 ranks, tail5): dispatch **39.7449 us** [min 38.7766, max 40.9324] (target <36.417, +3.3279); combine **43.1297 us** [min 42.3762, max 44.1712] (target <39.341, +3.7887)
- BS1 clean (from stage1): dispatch 32.2717 us, combine 33.3303 us; both correctness PASS
- Next: BS512 clean/stages, then full archive + report on `agent1/ep32-inline-fold-r58-results`.
