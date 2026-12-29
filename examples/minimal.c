/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "graph_intelligence.h"
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

int main(void) {
    gi_context *context = NULL;
    union { uint64_t align; unsigned char bytes[262144]; } arena;
    const gi_config config = {2u, 32u, 16u, 1u};
    gi_edge edge;
    size_t need, alignment;
    if (gi_memory_requirements(config, &need, &alignment) != GI_OK ||
        need > sizeof arena.bytes || (uintptr_t)arena.bytes % alignment != 0u) return 1;
    if (gi_init(&context, arena.bytes, sizeof arena.bytes, config) != GI_OK) return 2;
    if (gi_observe(context, 1u) != GI_OK || gi_observe(context, 2u) != GI_OK ||
        gi_observe(context, 1u) != GI_OK || gi_observe(context, 2u) != GI_OK) return 3;
    if (gi_find_edge(context, 1u, 1u, 2u, &edge) != GI_OK) return 4;
    printf("lag-1 edge count estimate=%llu\n", (unsigned long long)edge.estimated_count);
    return 0;
}
