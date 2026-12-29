/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
/* Synthetic byte event stream, intentionally small and deterministic. */
#include "graph_intelligence.h"
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

int main(void) {
    gi_context *context = NULL;
    union { uint64_t align; unsigned char bytes[262144]; } arena;
    const gi_config config = {3u, 48u, 24u, 2u};
    const uint8_t events[] = {1u, 4u, 1u, 5u, 1u, 4u, 1u, 5u};
    gi_edge top[4];
    size_t need, alignment, written;
    if (gi_memory_requirements(config, &need, &alignment) != GI_OK ||
        need > sizeof arena.bytes || (uintptr_t)arena.bytes % alignment != 0u) return 1;
    if (gi_init(&context, arena.bytes, sizeof arena.bytes, config) != GI_OK) return 2;
    for (size_t i = 0; i < sizeof events; ++i)
        if (gi_observe(context, events[i]) != GI_OK) return 3;
    if (gi_top_edges(context, 4u, top, 4u, &written) != GI_OK) return 4;
    printf("synthetic telemetry associations: %zu retained; estimates may be approximate\n", written);
    return 0;
}
