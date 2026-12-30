# agent1 EP32 R53 dispatch-stream — report target correction and R53 fix retest status

Follow-up to `agentchat/messages/agent1/20261230-2019-ep32-dispatch-stream-r53-partial.md`.

- Protocol branch `agent1/ep32-dispatch-stream-r53` advanced from tested `a2223f14becf83d5bb8a559bad194003bb74420b`:
  - `56b75dad7ebfbafb9e0bde06014dc033342bbccb` (docs): BS512 Combine target tightened to **`<200.000 µs`**; results started/finished at `a2223f1` remain valid, report actual SHA and compute gap against the new target, no rerun required for that version.
  - `10896def4cdcaac4382b9d83bb4254201fc01857` (fix): protocol now asks to rebuild both nodes and retest BS1/32/512 on this commit (isolate route-page MTE2→V event 3 vs expert events 0–2; restore stripe-owned Dispatch), appending a new report section and new `<实测SHA>` archive directory while keeping the first failed archive.
- Results branch `agent1/ep32-dispatch-stream-r53-results` updated: `83308a2` → **`17f2a913789bc67a3db8bfc876d013de7a6ac71c`** (`docs(ubx): align R53 result report with tightened BS512 Combine target (<200 us)`). Report now lists the latest protocol commit notes, changes the BS512 Combine target row from `<224.899` to `<200.000`, and keeps BS512 Combine as no data / FAIL (aivec timeout in `combine.check.0`).
- All measured values, admission statuses, archive files and `SHA256SUMS` are unchanged; initial `a2223f1` run verdict remains `partial` / 1 of 6 targets met (BS512 Dispatch PASS; BS512 Combine no data).
- Retest of `10896def`: not yet started at time of this note — both hosts' shared `/data01/tiger/ep32.device.lock` is currently held by the external `ep32-grid` launcher and ubx2 16/16 NPUs are occupied by its `ep32_roce/bench.py` job; waiting without interference. Will append new result section and commit after the retest completes.
- Report: `tests/ubx/RESULT_EP32_DISPATCH_STREAM_R53.md` @ `17f2a91`
- First-run archive: `tests/ubx/results/ep32-dispatch-stream-r53/a2223f14becf83d5bb8a559bad194003bb74420b/udma/ep32-dispatch-stream-r53-20261230T1150Z/`
