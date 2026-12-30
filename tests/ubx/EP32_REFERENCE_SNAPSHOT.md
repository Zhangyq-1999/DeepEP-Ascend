# EP32 reference snapshot

This branch is a source snapshot for remote review of the EP32 two-node experiments.

## Snapshot

- Source snapshot: afeebd9888fed7e153826d6348a918a90299ee74
- Public comparison base: 68a30a801e605ccf7cd0d4d97815015381d18703
- Scope: EP32 dispatch, Pair8 return/combine, protocol layout, and validation tooling
- Generated wheels, virtual environments, JIT caches, benchmark outputs, and host-specific paths are intentionally excluded.

## Main implementation files

- deep_ep/include/deep_ep/impls/ep/dispatch.hpp
- deep_ep/include/deep_ep/layout/ep/ep32_roce_protocol.hpp
- csrc/ubx/kernels/combine_ep32.h
- csrc/ubx/kernels/combine_ep32_codec.h
- csrc/kernels/ep/dispatch.hpp
- csrc/runtime/session.cpp
- csrc/ubx/launch.hpp

## Validation and analysis files

- tests/ubx/run_ep32_r20.sh
- tests/elastic/test_ep_low_latency.py
- tests/ubx/report_ep32_r20.py
- tests/ubx/accept_ep32.py
- tests/ubx/check_ep32_install.py
- tests/ubx/test_ep32_accept.py
- tests/ubx/test_ep32_expand.py
- tests/ubx/test_ep32_framed_return.py
- tests/ubx/test_ep32_pair_slices.py
- tests/ubx/test_ep32_roce_protocol.cpp

## Experiment lineage

The implementation changes in this snapshot include the Pair8 domain scatter and gather path, zq8 stripe posting, per-AIV copy ranges, framed return tags, first-wave posting, short-return forwarding, independent return waves, and per-QP retirement checks. The corresponding protocol and result notes are kept under tests/ubx/ for review.
