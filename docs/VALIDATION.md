<!-- SPDX-License-Identifier: Apache-2.0 -->

# Validation — nexora-graph

## Host builds and tests

- **Windows x64, GCC/UCRT:** production build, regression and configuration matrix (CTest 4/4), snapshot tests, and examples (2/2).
- **Windows GNU target, Clang:** strict C11 build and link for tests and examples; both examples executed successfully.

## Regression scope

The regression suite covers core event operations, epoch comparison, configuration boundaries, and snapshot import. Snapshot validation includes a deterministic one-million-mutation campaign.
