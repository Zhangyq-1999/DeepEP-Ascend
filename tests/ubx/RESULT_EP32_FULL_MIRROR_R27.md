# EP32 Full Mirror R27 Results

- Protocol commit: `3b24785f097a3ecdbc52250c06a7415326a299b3`
- Configuration: H4096, E640, TopK8, BF16, shared smooth INT8, normal route, capacity 512, 2 nodes × 16 ranks
- Test modes: clean, stages, and combine unflushed. Warmup 5, measured 10, tail 5
- Correctness: BS1, BS32, and BS512 all passed on the full 32-rank run. Both nodes exited with code 0.

## Tail kernel means in microseconds

| BS | Dispatch clean | Dispatch stages | Combine clean | Combine stages | Combine unflushed |
|---:|---:|---:|---:|---:|---:|
| 1 | 37.175 | 40.688 | 62.296 | 69.919 | 57.854 |
| 32 | 53.058 | 57.636 | 83.232 | 90.393 | 76.971 |
| 512 | 224.066 | 234.161 | 380.211 | 424.172 | 364.696 |

The table is the mean over the last five samples for all 32 ranks. `summary.json`, rank records, iterations, cache comparison, dispatch tail, and compact core records are included beside this report. The raw MindStudio profiler trees are retained on the test hosts and are omitted from Git because the three trees are about 1.9 GB.

The run used the public R27 protocol branch and the installed EP32 wheel built from the same commit. RoCE driver warnings were present in the runtime logs, but no TCPStore failure, correctness failure, or process error occurred in the completed run.
