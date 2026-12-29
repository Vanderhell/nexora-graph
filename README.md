# nexora-graph

**Bounded temporal event association analysis.** Maintains bounded temporal statistics between event identifiers, including sequential associations and snapshots.

Deterministic computational primitives for resource-constrained and intelligent software systems. NEXORA is a family of independent C libraries; this is a narrowly scoped component, not a general artificial intelligence system.

## Capabilities

The production API is defined by public headers in `include/`. The default build contains production sources only; research and benchmarks are opt-in. See [API reference](docs/API_REFERENCE.md).

## Practical use

Potential uses include deterministic processing of the described data in firmware, local device software, desktop tools, or server pipelines. Applications must choose capacities and define handling for unknown results and errors. No deployed application is claimed.

## Technical characteristics

- C11, standalone; no mandatory NEXORA sibling library or production third-party dependency.
- Caller-supplied contexts and buffers; production core does not intentionally allocate from the heap.
- No mandatory operating-system service.
- Determinism applies only where specified by API and implementation.
- Bare-metal and RTOS use require target-specific build and memory review; no universal MCU qualification.

## Build

```sh
cmake -S . -B build -DNEXORA_BUILD_TESTS=ON -DNEXORA_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

As a subdirectory, link target `nexora::graph`. See [integration](docs/INTEGRATION.md). Minimum CMake 3.16.

For the million-iteration snapshot mutation campaign, configure with `-DNEXORA_BUILD_LONG_TESTS=ON`, build, then run `ctest --test-dir build -R nexora_graph_test_snapshot_fuzz --output-on-failure`.

## Examples

[Minimal example](examples/minimal.c) and [fixed-memory application example](examples/application_fixed_memory.c). Inputs are synthetic and do not demonstrate a validated deployment.

## Memory and performance

Platform-specific measurements belong to retained validation records; firmware image size is not library size. Missing values are NOT MEASURED. Figures are retained historical measurements; no new performance measurements are claimed here. Firmware image size is not production library size. Observed maximum latency is not formal WCET.

## Validation and limitations

Retained host and hardware records report PASS. The tested scientific hypothesis was not supported. These retained results are historical; current host regression results are reported separately in [validation](docs/VALIDATION.md). Not a graph database or graph neural network. Bounded event relationships do not establish causation.

See [research summary](docs/RESEARCH_SUMMARY.md), [limitations](docs/LIMITATIONS.md), and [contract](docs/CONTRACT.md).

## License and version

**SPDX-License-Identifier:** LicenseRef-NEXORA-Evaluation-1.0

Licensed under the NEXORA Evaluation License 1.0. See `LICENSE`. Evaluation use only; no production or redistribution rights. Version 0.1.0 is the initial version and is not mature or certified.
