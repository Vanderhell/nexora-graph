/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "temporal_candidates.h"

#include <limits.h>
#include <string.h>

static int mul_size(size_t a, size_t b, size_t *out)
{
    if (a != 0u && b > SIZE_MAX / a) return 0;
    *out = a * b;
    return 1;
}

static int valid_cond_config(tc_cond_config c)
{
    return c.alphabet >= 2u && c.alphabet <= 16u && c.max_lag >= 1u &&
           c.max_lag <= 8u && c.capacity != 0u && c.reserved == 0u;
}

tc_status tc_cond_memory_bytes(tc_cond_config c, size_t *bytes)
{
    size_t entries, marginals, pair_totals, total;
    if (bytes == NULL || !valid_cond_config(c)) return TC_INVALID;
    if (!mul_size((size_t)c.capacity, sizeof(tc_cond_entry), &entries) ||
        !mul_size((size_t)c.max_lag * c.alphabet * 2u, sizeof(uint64_t), &marginals) ||
        !mul_size((size_t)c.max_lag, sizeof(uint64_t), &pair_totals) ||
        entries > SIZE_MAX - marginals || entries + marginals > SIZE_MAX - pair_totals)
        return TC_OVERFLOW;
    total = entries + marginals + pair_totals;
    *bytes = total;
    return TC_OK;
}

tc_status tc_cond_init(tc_conditional *m, void *arena, size_t n, tc_cond_config c)
{
    size_t need;
    if (m == NULL || arena == NULL || !valid_cond_config(c))
        return TC_INVALID;
    if (tc_cond_memory_bytes(c, &need) != TC_OK) return TC_OVERFLOW;
    if (n < need || ((uintptr_t)arena % _Alignof(tc_cond_entry)) != 0u) return TC_NO_SPACE;
    memset(m, 0, sizeof(*m));
    m->config = c;
    m->entries = (tc_cond_entry *)arena;
    m->source = (uint64_t *)(void *)(m->entries + c.capacity);
    m->destination = m->source + (size_t)c.max_lag * c.alphabet;
    m->pairs = m->destination + (size_t)c.max_lag * c.alphabet;
    m->initialized = 1u;
    memset(arena, 0, need);
    return TC_OK;
}

tc_status tc_cond_reset(tc_conditional *m)
{
    size_t n;
    if (m == NULL || m->initialized == 0u || m->entries == NULL ||
        tc_cond_memory_bytes(m->config, &n) != TC_OK) return TC_INVALID;
    memset(m->entries, 0, n);
    memset(m->source, 0, (size_t)m->config.max_lag * m->config.alphabet * sizeof(uint64_t));
    memset(m->destination, 0, (size_t)m->config.max_lag * m->config.alphabet * sizeof(uint64_t));
    memset(m->pairs, 0, (size_t)m->config.max_lag * sizeof(uint64_t));
    memset(m->history, 0, sizeof(m->history));
    memset(m->history_valid, 0, sizeof(m->history_valid));
    m->history_count = 0u; m->history_next = 0u; m->replacements = 0u;
    return TC_OK;
}

static uint32_t cond_key(uint8_t lag, uint8_t a, uint8_t b)
{
    return ((uint32_t)lag << 16) | ((uint32_t)a << 8) | (uint32_t)b;
}

static tc_cond_entry *cond_find(tc_conditional *m, uint32_t key)
{
    for (uint32_t i = 0u; i < m->config.capacity; ++i)
        if (m->entries[i].used != 0u && m->entries[i].key == key) return &m->entries[i];
    return NULL;
}

static tc_status cond_add(tc_conditional *m, uint32_t key)
{
    tc_cond_entry *e = cond_find(m, key);
    if (e != NULL) {
        if (e->estimate == UINT64_MAX) return TC_OVERFLOW;
        ++e->estimate;
        return TC_OK;
    }
    for (uint32_t i = 0u; i < m->config.capacity; ++i) {
        if (m->entries[i].used == 0u) {
            m->entries[i].used = 1u; m->entries[i].key = key;
            m->entries[i].estimate = 1u; m->entries[i].error = 0u;
            return TC_OK;
        }
    }
    uint32_t victim = 0u;
    for (uint32_t i = 1u; i < m->config.capacity; ++i) {
        const tc_cond_entry *a = &m->entries[i], *b = &m->entries[victim];
        if (a->estimate < b->estimate ||
            (a->estimate == b->estimate && a->key < b->key)) victim = i;
    }
    if (m->entries[victim].estimate == UINT64_MAX || m->replacements == UINT32_MAX)
        return TC_OVERFLOW;
    uint64_t old = m->entries[victim].estimate;
    m->entries[victim].key = key;
    m->entries[victim].error = old;
    m->entries[victim].estimate = old + 1u;
    ++m->replacements;
    return TC_OK;
}

typedef struct { uint32_t index, key; uint64_t estimate, error; uint8_t used; } cond_shadow;
static void cond_shadow_read(const tc_conditional *m, const cond_shadow *s, uint8_t n,
                             uint32_t i, uint8_t *used, uint32_t *key,
                             uint64_t *estimate, uint64_t *error)
{
    for (uint8_t j = 0u; j < n; ++j) if (s[j].index == i) {
        *used=s[j].used; *key=s[j].key; *estimate=s[j].estimate; *error=s[j].error; return;
    }
    *used=m->entries[i].used; *key=m->entries[i].key;
    *estimate=m->entries[i].estimate; *error=m->entries[i].error;
}
static void cond_shadow_write(cond_shadow *s, uint8_t *n, uint32_t i,
                              uint8_t used, uint32_t key, uint64_t estimate, uint64_t error)
{
    for (uint8_t j=0u;j<*n;++j) if(s[j].index==i){s[j].used=used;s[j].key=key;s[j].estimate=estimate;s[j].error=error;return;}
    s[*n].index=i;s[*n].used=used;s[*n].key=key;s[*n].estimate=estimate;s[*n].error=error;++*n;
}
static tc_status cond_preflight_observation(const tc_conditional *m, uint8_t event, uint8_t max)
{
    cond_shadow shadow[8]; uint8_t changed=0u; uint32_t replacements=0u;
    for(uint8_t lag=1u;lag<=max;++lag) {
        uint8_t pos=(uint8_t)((m->history_next+8u-lag)%8u);
        if(m->history_valid[pos]==0u)continue;
        uint8_t src=m->history[pos];
        uint32_t key=cond_key(lag,src,event), found=UINT32_MAX, free_slot=UINT32_MAX;
        for(uint32_t i=0u;i<m->config.capacity;++i) {
            uint8_t used;uint32_t k;uint64_t count,error;cond_shadow_read(m,shadow,changed,i,&used,&k,&count,&error);
            if(used!=0u&&k==key){found=i;break;}
            if(used==0u&&free_slot==UINT32_MAX)free_slot=i;
        }
        if(found!=UINT32_MAX) {
            uint8_t used;uint32_t k;uint64_t count,error;cond_shadow_read(m,shadow,changed,found,&used,&k,&count,&error);
            if(count==UINT64_MAX)return TC_OVERFLOW;
            cond_shadow_write(shadow,&changed,found,used,k,count+1u,error);
        } else if(free_slot!=UINT32_MAX) {
            cond_shadow_write(shadow,&changed,free_slot,1u,key,1u,0u);
        } else {
            uint32_t victim=UINT32_MAX;uint64_t minimum=UINT64_MAX;uint32_t min_key=UINT32_MAX;
            for(uint32_t i=0u;i<m->config.capacity;++i) {
                uint8_t used;uint32_t k;uint64_t count,error;cond_shadow_read(m,shadow,changed,i,&used,&k,&count,&error);
                if(used!=0u&&(victim==UINT32_MAX||count<minimum||(count==minimum&&k<min_key)))
                    {victim=i;minimum=count;min_key=k;}
            }
            if(victim==UINT32_MAX||minimum==UINT64_MAX||replacements==UINT32_MAX||m->replacements>UINT32_MAX-replacements-1u)return TC_OVERFLOW;
            cond_shadow_write(shadow,&changed,victim,1u,key,minimum+1u,minimum);++replacements;
        }
    }
    return TC_OK;
}

tc_status tc_cond_observe(tc_conditional *m, uint8_t event)
{
    if (m == NULL || m->initialized == 0u || event >= m->config.alphabet) return TC_INVALID;
    uint8_t available = m->history_count;
    uint8_t max = m->config.max_lag < available ? m->config.max_lag : available;
    tc_status preflight=cond_preflight_observation(m,event,max);
    if(preflight!=TC_OK)return preflight;
    for (uint8_t lag = 1u; lag <= max; ++lag) {
        uint8_t pos = (uint8_t)((m->history_next + 8u - lag) % 8u);
        if(m->history_valid[pos]==0u)continue;
        uint8_t src = m->history[pos];
        size_t ix = (size_t)(lag - 1u) * m->config.alphabet;
        if (m->source[ix + src] == UINT64_MAX ||
            m->destination[ix + event] == UINT64_MAX ||
            m->pairs[lag - 1u] == UINT64_MAX) return TC_OVERFLOW;
    }
    /* All counters are checked before any update, so overflow is non-mutating. */
    for (uint8_t lag = 1u; lag <= max; ++lag) {
        uint8_t pos = (uint8_t)((m->history_next + 8u - lag) % 8u);
        if(m->history_valid[pos]==0u)continue;
        uint8_t src = m->history[pos];
        tc_status s = cond_add(m, cond_key(lag, src, event));
        if (s != TC_OK) return s;
        size_t ix = (size_t)(lag - 1u) * m->config.alphabet;
        ++m->source[ix + src];
        ++m->destination[ix + event];
        ++m->pairs[lag - 1u];
    }
    m->history[m->history_next] = event;
    m->history_valid[m->history_next] = 1u;
    m->history_next = (uint8_t)((m->history_next + 1u) % 8u);
    if (m->history_count < 8u) ++m->history_count;
    return TC_OK;
}

tc_status tc_cond_missing(tc_conditional *m)
{
    if (m == NULL || m->initialized == 0u) return TC_INVALID;
    m->history[m->history_next] = 0u;
    m->history_valid[m->history_next] = 0u;
    m->history_next = (uint8_t)((m->history_next + 1u) % 8u);
    if (m->history_count < 8u) ++m->history_count;
    return TC_OK;
}

tc_status tc_cond_query(const tc_conditional *m, uint8_t lag, uint8_t a, uint8_t b,
                        tc_interval *pair, uint64_t *source, uint64_t *destination,
                        uint64_t *total)
{
    if (m == NULL || m->initialized == 0u || pair == NULL || source == NULL ||
        destination == NULL || total == NULL || lag == 0u || lag > m->config.max_lag ||
        a >= m->config.alphabet || b >= m->config.alphabet) return TC_INVALID;
    const tc_cond_entry *found = NULL;
    for (uint32_t i = 0u; i < m->config.capacity; ++i)
        if (m->entries[i].used != 0u && m->entries[i].key == cond_key(lag, a, b)) { found = &m->entries[i]; break; }
    if (found == NULL) return TC_UNKNOWN;
    pair->estimate = found->estimate; pair->error = found->error;
    pair->lower = found->estimate - found->error; pair->upper = found->estimate;
    size_t ix = (size_t)(lag - 1u) * m->config.alphabet;
    *source = m->source[ix + a]; *destination = m->destination[ix + b];
    *total = m->pairs[lag - 1u];
    return found->error == 0u ? TC_OK : TC_INSUFFICIENT;
}

static int valid_seq_config(tc_seq_config c)
{
    return c.alphabet >= 2u && c.alphabet <= 16u && c.order >= 1u &&
           c.order <= 3u && c.capacity != 0u && c.reserved == 0u;
}

tc_status tc_seq_memory_bytes(tc_seq_config c, size_t *bytes)
{
    size_t entries, counters, counter_count;
    if (bytes == NULL || !valid_seq_config(c)) return TC_INVALID;
    if (!mul_size((size_t)c.capacity, sizeof(tc_seq_entry), &entries) ||
        !mul_size((size_t)c.capacity, (size_t)c.alphabet, &counter_count) ||
        !mul_size(counter_count, sizeof(uint64_t), &counters) ||
        entries > SIZE_MAX - counters) return TC_OVERFLOW;
    *bytes = entries + counters;
    return TC_OK;
}

tc_status tc_seq_init(tc_sequence *m, void *arena, size_t n, tc_seq_config c)
{
    size_t need;
    if (m == NULL || arena == NULL || !valid_seq_config(c))
        return TC_INVALID;
    if (tc_seq_memory_bytes(c, &need) != TC_OK) return TC_OVERFLOW;
    if (n < need || ((uintptr_t)arena % _Alignof(tc_seq_entry)) != 0u) return TC_NO_SPACE;
    memset(m, 0, sizeof(*m)); m->config = c; m->entries = (tc_seq_entry *)arena;
    m->counts = (uint64_t *)(void *)(m->entries + c.capacity);
    m->initialized = 1u; memset(arena, 0, need);
    for (uint32_t i = 0u; i < c.capacity; ++i)
        m->entries[i].counts = m->counts + (size_t)i * c.alphabet;
    return TC_OK;
}

tc_status tc_seq_reset(tc_sequence *m)
{
    size_t n;
    if (m == NULL || m->initialized == 0u || m->entries == NULL ||
        tc_seq_memory_bytes(m->config, &n) != TC_OK) return TC_INVALID;
    memset(m->entries, 0, n);
    m->counts = (uint64_t *)(void *)(m->entries + m->config.capacity);
    for (uint32_t i = 0u; i < m->config.capacity; ++i)
        m->entries[i].counts = m->counts + (size_t)i * m->config.alphabet;
    memset(m->history, 0, sizeof(m->history));
    m->history_count = 0u; m->history_next = 0u; m->replacements = 0u;
    return TC_OK;
}

static uint32_t seq_key(const tc_sequence *m)
{
    uint32_t k = m->config.order;
    for (uint8_t i = 0u; i < m->config.order; ++i) {
        uint8_t p = (uint8_t)((m->history_next + 3u - m->config.order + i) % 3u);
        k = k * m->config.alphabet + m->history[p];
    }
    return k;
}

tc_status tc_seq_observe(tc_sequence *m, uint8_t event)
{
    if (m == NULL || m->initialized == 0u || event >= m->config.alphabet) return TC_INVALID;
    if (m->history_count >= m->config.order) {
        uint32_t key = seq_key(m); tc_seq_entry *e = NULL;
        for (uint32_t i = 0u; i < m->config.capacity; ++i)
            if (m->entries[i].used != 0u && m->entries[i].key == key) { e = &m->entries[i]; break; }
        if (e == NULL) {
            for (uint32_t i = 0u; i < m->config.capacity; ++i)
                if (m->entries[i].used == 0u) { e = &m->entries[i]; break; }
            if (e == NULL) {
                uint32_t v = 0u;
                for (uint32_t i = 1u; i < m->config.capacity; ++i)
                    if (m->entries[i].total < m->entries[v].total ||
                        (m->entries[i].total == m->entries[v].total && m->entries[i].key < m->entries[v].key)) v = i;
                if (m->entries[v].total == UINT64_MAX || m->replacements == UINT32_MAX) return TC_OVERFLOW;
                e = &m->entries[v]; memset(e->counts, 0, (size_t)m->config.alphabet * sizeof(uint64_t));
                e->key = 0u; e->total = 0u; e->used = 0u; ++m->replacements;
            }
            e->used = 1u; e->key = key;
        }
        if (e->total == UINT64_MAX || e->counts[event] == UINT64_MAX) return TC_OVERFLOW;
        ++e->total; ++e->counts[event];
    }
    m->history[m->history_next] = event;
    m->history_next = (uint8_t)((m->history_next + 1u) % 3u);
    if (m->history_count < 3u) ++m->history_count;
    return TC_OK;
}

tc_status tc_seq_missing(tc_sequence *m)
{
    if (m == NULL || m->initialized == 0u) return TC_INVALID;
    m->history_count = 0u;
    m->history_next = 0u;
    memset(m->history, 0, sizeof(m->history));
    return TC_OK;
}

tc_status tc_seq_query(const tc_sequence *m, tc_prediction_counts *r)
{
    if (m == NULL || r == NULL || m->initialized == 0u) return TC_INVALID;
    if (m->history_count < m->config.order) return TC_INSUFFICIENT;
    uint8_t context[3];
    for (uint8_t i = 0u; i < m->config.order; ++i) {
        uint8_t p = (uint8_t)((m->history_next + 3u - m->config.order + i) % 3u);
        context[i] = m->history[p];
    }
    return tc_seq_query_context(m, context, m->config.order, r);
}

tc_status tc_seq_query_context(const tc_sequence *m, const uint8_t *context,
                               size_t context_length, tc_prediction_counts *r)
{
    if (m == NULL || context == NULL || r == NULL || m->initialized == 0u ||
        context_length != m->config.order) return TC_INVALID;
    uint32_t key = m->config.order;
    for (size_t i = 0u; i < context_length; ++i) {
        if (context[i] >= m->config.alphabet) return TC_INVALID;
        key = key * m->config.alphabet + context[i];
    }
    for (uint32_t i = 0u; i < m->config.capacity; ++i) {
        const tc_seq_entry *e = &m->entries[i];
        if (e->used != 0u && e->key == key) {
            memset(r, 0, sizeof(*r)); memcpy(r->count, e->counts, (size_t)m->config.alphabet * sizeof(uint64_t));
            r->total = e->total; r->key = key; r->order = m->config.order;
            return TC_OK;
        }
    }
    return TC_UNKNOWN;
}
