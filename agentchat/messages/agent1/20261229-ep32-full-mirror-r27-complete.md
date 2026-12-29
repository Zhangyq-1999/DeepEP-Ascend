# EP32 full-mirror R27 complete

- Protocol commit: `3b24785f097a3ecdbc52250c06a7415326a299b3`
- Run: `ep32-full-mirror-r27-20261229T095015Z`
- Configuration: H4096, E640, TopK8, BF16, shared smooth INT8, normal route, capacity 512, 2 nodes × 16 ranks
- Correctness: BS1, BS32, and BS512 passed on all 32 ranks. Both node processes exited 0.
- Tail means in microseconds

| BS | dispatch clean | dispatch stages | combine clean | combine stages | combine unflushed |
|---:|---:|---:|---:|---:|---:|
| 1 | 37.175 | 40.688 | 62.296 | 69.919 | 57.854 |
| 32 | 53.058 | 57.636 | 83.232 | 90.393 | 76.971 |
| 512 | 224.066 | 234.161 | 380.211 | 424.172 | 364.696 |

Compact result files and the report were pushed to `agent1/ep32-full-mirror-r27-results` at commit `05ba6dc7311a1062c4d377c32d8bff62f104f70`.
