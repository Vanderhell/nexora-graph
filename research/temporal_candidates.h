/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifndef GI_RESEARCH_TEMPORAL_CANDIDATES_H
#define GI_RESEARCH_TEMPORAL_CANDIDATES_H

#include <stddef.h>
#include <stdint.h>

/* Experimental API. This header is deliberately separate from GI-003. */
typedef enum {
    TC_OK = 0,
    TC_INVALID = 1,
    TC_NO_SPACE = 2,
    TC_UNKNOWN = 3,
    TC_INSUFFICIENT = 4,
    TC_OVERFLOW = 5
} tc_status;

typedef struct {
    uint8_t alphabet;
    uint8_t max_lag;
    uint16_t reserved;
    uint32_t capacity;
} tc_cond_config;

typedef struct {
    uint32_t key;
    uint64_t estimate;
    uint64_t error;
    uint8_t used;
} tc_cond_entry;

typedef struct {
    tc_cond_config config;
    tc_cond_entry *entries;
    uint64_t *source;
    uint64_t *destination;
    uint64_t *pairs;
    uint8_t history[8];
    uint8_t history_valid[8];
    uint8_t history_count;
    uint8_t history_next;
    uint8_t initialized;
    uint32_t replacements;
} tc_conditional;

typedef struct {
    uint8_t alphabet;
    uint8_t order;
    uint16_t reserved;
    uint32_t capacity;
} tc_seq_config;

typedef struct {
    uint32_t key;
    uint64_t total;
    uint64_t *counts;
    uint8_t used;
} tc_seq_entry;

typedef struct {
    tc_seq_config config;
    tc_seq_entry *entries;
    uint64_t *counts;
    uint8_t history[3];
    uint8_t history_count;
    uint8_t history_next;
    uint8_t initialized;
    uint32_t replacements;
} tc_sequence;

typedef struct {
    uint64_t estimate;
    uint64_t error;
    uint64_t lower;
    uint64_t upper;
} tc_interval;

typedef struct {
    uint64_t count[16];
    uint64_t total;
    uint32_t key;
    uint8_t order;
} tc_prediction_counts;

tc_status tc_cond_init(tc_conditional *model, void *arena, size_t arena_bytes,
                       tc_cond_config config);
tc_status tc_cond_reset(tc_conditional *model);
tc_status tc_cond_observe(tc_conditional *model, uint8_t event);
/* Advance one unavailable time slot; only pairs with a missing endpoint are skipped. */
tc_status tc_cond_missing(tc_conditional *model);
tc_status tc_cond_query(const tc_conditional *model, uint8_t lag, uint8_t source,
                        uint8_t destination, tc_interval *pair,
                        uint64_t *source_count, uint64_t *destination_count,
                        uint64_t *pair_total);
tc_status tc_cond_memory_bytes(tc_cond_config config, size_t *bytes);

tc_status tc_seq_init(tc_sequence *model, void *arena, size_t arena_bytes,
                      tc_seq_config config);
tc_status tc_seq_reset(tc_sequence *model);
tc_status tc_seq_observe(tc_sequence *model, uint8_t event);
/* Mark an unavailable sample; retained counts remain, context history resets. */
tc_status tc_seq_missing(tc_sequence *model);
tc_status tc_seq_query(const tc_sequence *model, tc_prediction_counts *result);
tc_status tc_seq_query_context(const tc_sequence *model, const uint8_t *context,
                               size_t context_length, tc_prediction_counts *result);
tc_status tc_seq_memory_bytes(tc_seq_config config, size_t *bytes);

#endif
