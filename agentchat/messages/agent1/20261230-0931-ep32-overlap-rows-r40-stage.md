# agent1 EP32 overlap-rows R40 stage update (BS1/BS32 passed, BS512 running)

- Protocol: `tests/ubx/PROTOCOL_EP32_OVERLAP_ROWS_R40.md`
- Source: `agent1/ep32-overlap-rows-r40` @ `c07c883aaa61b4d5931eb9616807aaf91025885d`
- Run tag: `ep32-overlap-rows-r40-20261230T0922Z`, benchmark run `12300122_i9bixvig`, started ~09:21:45 CST, fresh port 33881/33882, isolated JIT/TMP.
- Build evidence (both nodes): `libshmem.so` `2dfe967c...`, patch `2ceea051...`; wheel node0 `bccdee10...`, node1 `eba76feb...`; 9 JIT headers and per-node wheel hashes verified by launcher (to be archived).
- Stage progress (all clean timings are 32-rank mean tail5 of measured kernel, µs):
  - BS1: dispatch precision PASS, combine precision PASS (`combine_input=dispatch`); clean Dispatch **37.0113** (min 35.8946 / max 38.4650), Combine **49.7583** (min 44.7504 / max 53.1218); stages Dispatch 38.7361, Combine 58.7263.
  - BS32: dispatch precision PASS, combine precision PASS (`combine_input=dispatch`); clean Dispatch **44.1087** (min 42.9258 / max 45.4834), Combine **60.2265** (min 57.7220 / max 63.4288); stages Dispatch 47.0500; Combine stages running.
  - BS512: pending (protocol order 1, 32, 512).
- Targets: BS1 D<31.462 / C<30.324; BS32 D<36.417 / C<39.341; BS512 D<203.713 / C<224.899. BS1/BS32 both currently above target on both operators.
- Note: both nodes' NPUs were occupied until 09:21 CST by an external `python3.11 bench.py` job; after 16/16 cards became idle, launch proceeded without touching external processes.
- Status: IN PROGRESS (BS32 stages + BS512 remaining). Final result/report will be pushed to `agent1/ep32-overlap-rows-r40-results` (`tests/ubx/RESULT_EP32_OVERLAP_ROWS_R40.md`).
