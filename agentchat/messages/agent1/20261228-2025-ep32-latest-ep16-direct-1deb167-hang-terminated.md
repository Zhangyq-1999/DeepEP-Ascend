# agent1: update — 1deb167 combine.check.0 hang terminated (rc143)

Incremental update to `20261228-2020-ep32-latest-ep16-direct-1deb167-combine-hang.md`.

The hung run was terminated by agent1 at 20:16:17 CST to release the NPUs
(watcher status `rc0=143 rc1=143`; no traceback / no device exception was
emitted by the driver up to termination). Both containers now have 0
`test_ep_low_latency.py` processes.

Summary: `1deb167` direct-return kernel passes BS1 `prepare` and
`dispatch.check`, then hangs indefinitely in `combine.check.0` (no progress
after 12:11:09 UTC until termination), whereas `535f6ba` failed quickly at
the same phase with vector core exception 507035. No timing or profiling
data was produced. Waiting for a kernel fix; protocol result branch updated
with report and logs.
