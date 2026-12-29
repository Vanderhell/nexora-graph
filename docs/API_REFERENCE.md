<!-- SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 -->

# API reference — nexora-graph

Exact declarations below are reproduced from public headers; headers are canonical. Existing C symbols are retained.

## graph_intelligence.h

`include/graph_intelligence.h` is canonical.

```c
#ifndef GRAPH_INTELLIGENCE_H
#define GRAPH_INTELLIGENCE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gi_context gi_context;
typedef struct { uint8_t max_lag; uint16_t max_edges; uint32_t epoch_events; uint16_t min_support; } gi_config;
typedef enum { GI_OK=0, GI_INVALID_ARGUMENT, GI_INVALID_CONFIG, GI_SIZE_ERROR, GI_ALIGNMENT_ERROR, GI_CAPACITY_ERROR, GI_EPOCH_COMPLETE, GI_EPOCH_INCOMPLETE, GI_UNKNOWN_EDGE, GI_APPROXIMATE, GI_INDETERMINATE, GI_CORRUPT, GI_INCOMPATIBLE, GI_OVERFLOW } gi_status;
typedef enum { GI_EPOCH_ACTIVE=0, GI_EPOCH_DONE=1 } gi_epoch_state;
typedef struct { uint8_t lag, source, target; uint64_t estimated_count, error, lower_count, upper_count; uint8_t exact; } gi_edge;
typedef struct { uint64_t numerator, denominator; uint8_t defined; } gi_fraction;
typedef struct { gi_fraction conditional, marginal, lift; uint8_t exact; } gi_score;
typedef struct { uint64_t epoch_index, observations, tracked_edges, replacements, total_lag_pairs, memory_bytes; } gi_stats_data;
typedef struct {
    gi_edge edge; /* current epoch estimate and [lower_count, upper_count] */
    uint64_t previous_estimated_count, previous_error;
    uint64_t delta_numerator, delta_denominator; /* absolute estimate delta */
    uint64_t delta_lower_numerator, delta_upper_numerator;
    uint8_t exact, indeterminate;
} gi_change;

gi_status gi_memory_requirements(gi_config config, size_t *bytes, size_t *alignment);
gi_status gi_init(gi_context **ctx, void *arena, size_t arena_bytes, gi_config config);
gi_status gi_begin_epoch(gi_context *ctx);
gi_status gi_observe(gi_context *ctx, uint8_t event);
gi_status gi_get_epoch_state(const gi_context *ctx, gi_epoch_state *state);
gi_status gi_find_edge(const gi_context *ctx, uint8_t lag, uint8_t source, uint8_t target, gi_edge *edge);
gi_status gi_top_edges(const gi_context *ctx, size_t k, gi_edge *output, size_t capacity, size_t *written);
gi_status gi_get_score(const gi_context *ctx, const gi_edge *edge, gi_score *score);
gi_status gi_compare_epochs(const gi_context *previous, const gi_context *current, size_t k, gi_change *output, size_t capacity, size_t *written);
gi_status gi_stats(const gi_context *ctx, gi_stats_data *stats);
gi_status gi_export_size(const gi_context *ctx, size_t *bytes);
gi_status gi_export(const gi_context *ctx, void *buffer, size_t capacity, size_t *written);
gi_status gi_import(gi_context *destination, const void *buffer, size_t size);
int gi_fraction_compare(uint64_t an, uint64_t ad, uint64_t bn, uint64_t bd);

#ifdef __cplusplus
}
#endif
#endif

```
