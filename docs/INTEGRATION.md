<!-- SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 -->

# Integration — nexora-graph

```cmake
add_subdirectory(path/to/nexora-graph)
target_link_libraries(my_app PRIVATE nexora::graph)
```

The build target is `nexora::graph`. There is no mandatory sibling dependency. Tests, examples, benchmarks, and research are opt-in. Installed package name is `nexora-graph`. Manual integration compiles production source file(s) with the public include directory; header-only use is not promised.
