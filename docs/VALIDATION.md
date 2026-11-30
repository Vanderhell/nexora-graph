<!-- SPDX-License-Identifier: Apache-2.0 -->

# Validation — nexora-graph

## Fresh packaging-session results (2026-11-30)

**GCC 16.2.0 / CMake 4.4 / Ninja on Windows:** production-only build PASS; regression and configuration matrix PASS (core, epoch comparison, configuration matrix, snapshot: 4/4). The snapshot regression completed its deterministic one-million-mutation import campaign in 434.06 seconds. Examples PASS (2/2).

**Clang 22.1.8:** strict C11 test/examples build and link PASS for Windows GNU target `x86_64-w64-windows-gnu` using MSYS2 UCRT sysroot and LLD. Examples PASS (2/2). This is not an MSVC result.

**MSVC:** NOT TESTED; `cl.exe` unavailable. **ASan/UBSan:** NOT TESTED; the local MinGW compiler lacks `libasan` and `libubsan` link runtimes. **Hardware:** NOT RUN; no hardware accessed.

## Historical evidence

Historical assessment reports host and hardware PASS; scientific verdict negative for the assessed hypothesis. These are retained historical results, not tests executed in this session.

## Platform classification

| Platform | Status | Scope |
|---|---|---|
| Windows host, GCC UCRT | VERIFIED | Fresh production, regression, configuration matrix, snapshot, and example runs |
| Windows host, Clang Windows GNU | VERIFIED | Fresh build/link and example execution |
| MSVC | NOT TESTED | Compiler unavailable |
| Xtensa GCC | CROSS-COMPILED / historical only | No new device execution |
| Other MCUs | NOT TESTED | No universal compatibility claim |