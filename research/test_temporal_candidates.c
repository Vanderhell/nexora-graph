/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "temporal_candidates.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { A = 4, L = 3, N = 40000 };
static uint32_t rng(uint32_t *s) { *s = *s * UINT32_C(1664525) + UINT32_C(1013904223); return *s; }

static void check_conditional(void)
{
    tc_cond_config c = { A, L, 0u, 17u };
    size_t bytes = 0u;
    assert(tc_cond_memory_bytes(c, &bytes) == TC_OK);
    union { uint64_t align; unsigned char bytes[1024]; } arena;
    tc_conditional m;
    assert(tc_cond_init(&m, &arena, bytes, c) == TC_OK);
    uint64_t exact[L][A][A] = {{{0}}};
    uint8_t hist[L] = {0}; size_t seen = 0u;
    for (uint32_t seed = 1u; seed <= 20u; ++seed) {
        assert(tc_cond_reset(&m) == TC_OK);
        memset(exact, 0, sizeof(exact)); memset(hist, 0, sizeof(hist)); seen = 0u;
        uint32_t s = seed * UINT32_C(7919);
        for (size_t t = 0u; t < N; ++t) {
            uint8_t x = (uint8_t)((rng(&s) >> 16) % A);
            uint8_t upto = (uint8_t)(seen < L ? seen : L);
            for (uint8_t d = 1u; d <= upto; ++d) {
                uint8_t a = hist[(seen - d) % L]; ++exact[d - 1u][a][x];
            }
            assert(tc_cond_observe(&m, x) == TC_OK);
            hist[seen % L] = x; ++seen;
            if ((t % 1000u) == 0u) {
                for (uint8_t d = 1u; d <= L; ++d) for (uint8_t a = 0u; a < A; ++a)
                    for (uint8_t b = 0u; b < A; ++b) {
                        tc_interval q; uint64_t o, i, total;
                        tc_status status = tc_cond_query(&m, d, a, b, &q, &o, &i, &total);
                        uint64_t truth = exact[d - 1u][a][b];
                        if (status == TC_UNKNOWN) assert(truth == 0u || m.replacements != 0u);
                        else {
                            assert(q.lower <= truth && truth <= q.upper);
                            assert(q.estimate >= q.error && q.lower == q.estimate - q.error);
                            (void)o; (void)i; (void)total;
                        }
                    }
            }
        }
    }
}

static void check_sequence_exact(void)
{
    for (uint8_t order = 1u; order <= 3u; ++order) {
        tc_seq_config c = { A, order, 0u, 128u };
        size_t bytes = 0u; assert(tc_seq_memory_bytes(c, &bytes) == TC_OK);
        union { uint64_t align; unsigned char bytes[16384]; } arena;
        tc_sequence m; assert(tc_seq_init(&m, &arena, bytes, c) == TC_OK);
        uint64_t oracle[64][A] = {{0}};
        uint8_t history[3] = {0}; size_t n = 0u;
        for (uint32_t seed = 1u; seed <= 20u; ++seed) {
            assert(tc_seq_reset(&m) == TC_OK); memset(oracle, 0, sizeof(oracle)); n = 0u;
            uint32_t s = seed * UINT32_C(104729);
            for (size_t t = 0u; t < N; ++t) {
                uint8_t x = (uint8_t)((rng(&s) >> 16) % A);
                if (n >= order) {
                    uint32_t key = 0u;
                    for (uint8_t i = order; i > 0u; --i) key = key * A + history[(n - i) % 3u];
                    ++oracle[key][x];
                }
                assert(tc_seq_observe(&m, x) == TC_OK);
                history[n % 3u] = x; ++n;
                if (n >= order && (t % 97u) == 0u) {
                    tc_prediction_counts q;
                    tc_status status = tc_seq_query(&m, &q);
                    uint32_t key = 0u;
                    for (uint8_t i = order; i > 0u; --i) key = key * A + history[(n - i) % 3u];
                    uint64_t total = 0u; for (unsigned b = 0u; b < A; ++b) total += oracle[key][b];
                    if (total == 0u) assert(status == TC_UNKNOWN);
                    else {
                        uint32_t offset = order; for (uint8_t i=0u;i<order;++i) offset *= A;
                        assert(status == TC_OK && q.key == offset + key && q.order == order);
                        for (unsigned b = 0u; b < A; ++b) assert(q.count[b] == oracle[key][b]);
                        uint8_t context[3]; for (uint8_t i=0u;i<order;++i) context[i]=history[(n-order+i)%3u];
                        tc_prediction_counts external; assert(tc_seq_query_context(&m, context, order, &external) == TC_OK);
                        assert(memcmp(q.count, external.count, sizeof(q.count)) == 0);
                    }
                }
            }
        }
    }
}

static void check_validation_and_determinism(void)
{
    tc_conditional a, b; tc_cond_config c = { 4u, 2u, 0u, 4u };
    size_t bytes = 0u; assert(tc_cond_memory_bytes(c, &bytes) == TC_OK);
    union { uint64_t align; unsigned char bytes[512]; } x, y;
    assert(tc_cond_init(&a, &x, bytes, c) == TC_OK); assert(tc_cond_init(&b, &y, bytes, c) == TC_OK);
    uint8_t stream[] = {0,1,2,3,0,1,2,3,1,0,2,1,3,0,2,3};
    for (size_t i = 0u; i < sizeof(stream); ++i) { assert(tc_cond_observe(&a, stream[i]) == TC_OK); assert(tc_cond_observe(&b, stream[i]) == TC_OK); }
    assert(a.replacements>0u);
    assert(memcmp(&x, &y, bytes) == 0 && a.replacements == b.replacements);
    tc_interval q; uint64_t p, d, t;
    unsigned char before[512]; memcpy(before, &x, bytes);
    assert(tc_cond_query(&a, 1u, 0u, 1u, &q, &p, &d, &t) != TC_INVALID);
    assert(memcmp(before, &x, bytes) == 0);
    assert(tc_cond_observe(&a, UINT8_MAX) == TC_INVALID);
    assert(memcmp(before, &x, bytes) == 0);
    for (unsigned i=0u;i<4u;++i) a.source[i]=UINT64_MAX;
    memcpy(before,&x,bytes);
    assert(tc_cond_observe(&a,2u)==TC_OVERFLOW);
    assert(memcmp(before,&x,bytes)==0);
    tc_cond_config small=c; small.alphabet=4u; small.max_lag=2u; small.capacity=4u;
    size_t small_bytes=0u; assert(tc_cond_memory_bytes(small,&small_bytes)==TC_OK);
    assert(tc_cond_init(&a,&x,small_bytes-1u,small)==TC_NO_SPACE);
    union { uint64_t align; unsigned char bytes[512]; } misaligned;
    assert(tc_cond_init(&a,&misaligned.bytes[1],small_bytes,small)==TC_NO_SPACE);
    tc_cond_config atomic_cfg={4u,2u,0u,2u}; size_t atomic_bytes=0u;
    assert(tc_cond_memory_bytes(atomic_cfg,&atomic_bytes)==TC_OK);
    union { uint64_t align; unsigned char bytes[512]; } atomic_arena; tc_conditional atomic_model;
    assert(tc_cond_init(&atomic_model,&atomic_arena,atomic_bytes,atomic_cfg)==TC_OK);
    assert(tc_cond_observe(&atomic_model,0u)==TC_OK && tc_cond_observe(&atomic_model,1u)==TC_OK);
    atomic_model.entries[0].used=1u; atomic_model.entries[0].key=(UINT32_C(2)<<16)|2u;
    atomic_model.entries[0].estimate=UINT64_MAX; atomic_model.entries[0].error=0u;
    unsigned char atomic_before[512]; memcpy(atomic_before,&atomic_arena,atomic_bytes);
    assert(tc_cond_observe(&atomic_model,2u)==TC_OVERFLOW);
    assert(memcmp(atomic_before,&atomic_arena,atomic_bytes)==0);
    tc_cond_config tie_cfg={4u,2u,0u,4u};size_t tie_bytes=0u;assert(tc_cond_memory_bytes(tie_cfg,&tie_bytes)==TC_OK);
    union {uint64_t align;unsigned char bytes[512];} tie_arena;tc_conditional tie_model;
    assert(tc_cond_init(&tie_model,&tie_arena,tie_bytes,tie_cfg)==TC_OK);
    assert(tc_cond_observe(&tie_model,0u)==TC_OK&&tc_cond_observe(&tie_model,1u)==TC_OK&&tc_cond_observe(&tie_model,2u)==TC_OK&&tc_cond_observe(&tie_model,3u)==TC_OK);
    assert(tc_cond_query(&tie_model,1u,0u,1u,&q,&p,&d,&t)==TC_UNKNOWN);
    assert(tc_cond_query(&tie_model,2u,1u,3u,&q,&p,&d,&t)==TC_INSUFFICIENT);
    assert(q.estimate==2u&&q.error==1u&&q.lower==1u&&q.upper==2u);
    c.alphabet = 1u; assert(tc_cond_init(&a, &x, bytes, c) == TC_INVALID);
    tc_seq_config sc = {4u, 0u, 0u, 1u}; tc_sequence sm;
    assert(tc_seq_init(&sm, &x, bytes, sc) == TC_INVALID);
    tc_seq_config oc={4u,1u,0u,1u}; size_t ob=0u; assert(tc_seq_memory_bytes(oc,&ob)==TC_OK);
    union { uint64_t align; unsigned char bytes[512]; } oa; tc_sequence om;
    assert(tc_seq_init(&om,&oa,ob,oc)==TC_OK);
    assert(tc_seq_observe(&om,0u)==TC_OK && tc_seq_observe(&om,1u)==TC_OK);
    assert(om.entries[0].used!=0u); om.entries[0].total=UINT64_MAX;
    unsigned char obefore[512]; memcpy(obefore,&oa,ob); uint8_t old_history[3]; memcpy(old_history,om.history,sizeof(old_history));
    assert(tc_seq_observe(&om,2u)==TC_OVERFLOW);
    assert(memcmp(obefore,&oa,ob)==0 && memcmp(old_history,om.history,sizeof(old_history))==0);
    uint8_t bad_context[1]={UINT8_MAX}; tc_prediction_counts result;
    assert(tc_seq_query_context(&om,bad_context,1u,&result)==TC_INVALID);
    tc_seq_config rc={4u,1u,0u,1u}; size_t rb=0u; assert(tc_seq_memory_bytes(rc,&rb)==TC_OK);
    union {uint64_t align;unsigned char bytes[256];} ra,rb_arena; tc_sequence rm1,rm2;
    assert(tc_seq_init(&rm1,&ra,rb,rc)==TC_OK && tc_seq_init(&rm2,&rb_arena,rb,rc)==TC_OK);
    for(unsigned i=0u;i<100u;++i){uint8_t ev=(uint8_t)(i%4u);assert(tc_seq_observe(&rm1,ev)==TC_OK);assert(tc_seq_observe(&rm2,ev)==TC_OK);}
    assert(rm1.replacements>0u && rm1.replacements==rm2.replacements);
    for(uint32_t i=0u;i<rc.capacity;++i){assert(rm1.entries[i].key==rm2.entries[i].key&&rm1.entries[i].total==rm2.entries[i].total&&rm1.entries[i].used==rm2.entries[i].used);for(unsigned j=0u;j<rc.alphabet;++j)assert(rm1.entries[i].counts[j]==rm2.entries[i].counts[j]);}
}

static void check_missing_observations(void)
{
    tc_cond_config cc={4u,3u,0u,64u};size_t cb=0u;assert(tc_cond_memory_bytes(cc,&cb)==TC_OK);
    union{uint64_t align;uint8_t bytes[4096];}ca;tc_conditional cm;
    assert(tc_cond_init(&cm,&ca,cb,cc)==TC_OK);
    assert(tc_cond_observe(&cm,0u)==TC_OK&&tc_cond_observe(&cm,1u)==TC_OK);
    uint64_t before=cm.pairs[0];assert(tc_cond_missing(&cm)==TC_OK&&cm.pairs[0]==before);
    assert(tc_cond_observe(&cm,2u)==TC_OK&&tc_cond_observe(&cm,3u)==TC_OK);
    tc_interval q;uint64_t src,dst,total;
    assert(tc_cond_query(&cm,1u,0u,1u,&q,&src,&dst,&total)==TC_OK&&q.estimate==1u);
    assert(tc_cond_query(&cm,1u,2u,3u,&q,&src,&dst,&total)==TC_OK&&q.estimate==1u);
    total=UINT64_C(12345);assert(tc_cond_query(&cm,1u,1u,2u,&q,&src,&dst,&total)==TC_UNKNOWN);
    assert(total==UINT64_C(12345));
    assert(tc_cond_query(&cm,2u,1u,2u,&q,&src,&dst,&total)==TC_OK&&q.estimate==1u);

    tc_seq_config sc={4u,2u,0u,32u};size_t sb=0u;assert(tc_seq_memory_bytes(sc,&sb)==TC_OK);
    union{uint64_t align;uint8_t bytes[4096];}sa;tc_sequence sm;
    assert(tc_seq_init(&sm,&sa,sb,sc)==TC_OK);
    assert(tc_seq_observe(&sm,0u)==TC_OK&&tc_seq_observe(&sm,1u)==TC_OK);
    assert(tc_seq_missing(&sm)==TC_OK);
    assert(tc_seq_observe(&sm,2u)==TC_OK&&tc_seq_observe(&sm,3u)==TC_OK&&tc_seq_observe(&sm,0u)==TC_OK);
    uint8_t old_context[2]={0u,1u},new_context[2]={2u,3u};tc_prediction_counts result;
    assert(tc_seq_query_context(&sm,old_context,2u,&result)==TC_UNKNOWN);
    assert(tc_seq_query_context(&sm,new_context,2u,&result)==TC_OK&&result.count[0]==1u&&result.total==1u);
}

static void check_missing_differential(void)
{
    tc_cond_config cc={A,L,0u,(uint32_t)(L*A*A)};size_t cb=0u;assert(tc_cond_memory_bytes(cc,&cb)==TC_OK);
    union{uint64_t align;uint8_t bytes[4096];}ca;tc_conditional cm;assert(tc_cond_init(&cm,&ca,cb,cc)==TC_OK);
    tc_seq_config sc[L];tc_sequence sm[L];union{uint64_t align;uint8_t bytes[16384];}sa[L];size_t sb[L];
    uint64_t cond[L][A][A],source[L][A],destination[L][A],pairs[L];uint64_t seq[3][64][A];
    for(uint32_t seed=1u;seed<=20u;seed++){
        assert(tc_cond_reset(&cm)==TC_OK);memset(cond,0,sizeof cond);memset(source,0,sizeof source);memset(destination,0,sizeof destination);memset(pairs,0,sizeof pairs);memset(seq,0,sizeof seq);
        for(uint8_t order=1u;order<=L;order++){sc[order-1u]=(tc_seq_config){A,order,0u,64u};assert(tc_seq_memory_bytes(sc[order-1u],&sb[order-1u])==TC_OK);assert(tc_seq_init(&sm[order-1u],&sa[order-1u],sb[order-1u],sc[order-1u])==TC_OK);}
        uint32_t state=seed*UINT32_C(2246822519);uint8_t time_history[L]={0},time_valid[L]={0},seq_history[L]={0};unsigned time_count=0u,seq_count=0u;
        for(unsigned t=0u;t<4000u;t++){
            if(rng(&state)%5u==0u){assert(tc_cond_missing(&cm)==TC_OK);for(uint8_t o=0u;o<L;o++)assert(tc_seq_missing(&sm[o])==TC_OK);time_valid[time_count%L]=0u;time_count++;seq_count=0u;continue;}
            uint8_t event=(uint8_t)((rng(&state)>>16)%A);
            for(uint8_t lag=1u;lag<=L&&time_count>=lag;lag++){uint8_t pos=(uint8_t)((time_count-lag)%L);if(time_valid[pos]){uint8_t a=time_history[pos];cond[lag-1u][a][event]++;source[lag-1u][a]++;destination[lag-1u][event]++;pairs[lag-1u]++;}}
            for(uint8_t order=1u;order<=L;order++)if(seq_count>=order){uint32_t key=0u;for(uint8_t j=0u;j<order;j++)key=key*A+seq_history[seq_count-order+j];seq[order-1u][key][event]++;}
            assert(tc_cond_observe(&cm,event)==TC_OK);for(uint8_t o=0u;o<L;o++)assert(tc_seq_observe(&sm[o],event)==TC_OK);
            time_history[time_count%L]=event;time_valid[time_count%L]=1u;time_count++;
            if(seq_count<L)seq_history[seq_count++]=event;else{memmove(seq_history,seq_history+1u,L-1u);seq_history[L-1u]=event;}
        }
        for(uint8_t lag=1u;lag<=L;lag++)for(uint8_t a=0u;a<A;a++)for(uint8_t b=0u;b<A;b++){
            tc_interval q;uint64_t os,is,total;tc_status st=tc_cond_query(&cm,lag,a,b,&q,&os,&is,&total);uint64_t truth=cond[lag-1u][a][b];
            if(truth==0u)assert(st==TC_UNKNOWN);else if(!(st==TC_OK&&q.estimate==truth&&q.error==0u&&os==source[lag-1u][a]&&is==destination[lag-1u][b]&&total==pairs[lag-1u])){fprintf(stderr,"missing diff seed=%u lag=%u a=%u b=%u st=%u q=%llu err=%llu truth=%llu os=%llu/%llu is=%llu/%llu total=%llu/%llu\n",seed,lag,a,b,(unsigned)st,(unsigned long long)q.estimate,(unsigned long long)q.error,(unsigned long long)truth,(unsigned long long)os,(unsigned long long)source[lag-1u][a],(unsigned long long)is,(unsigned long long)destination[lag-1u][b],(unsigned long long)total,(unsigned long long)pairs[lag-1u]);assert(0);}
        }
        for(uint8_t order=1u;order<=L;order++){uint32_t combinations=1u;for(uint8_t j=0u;j<order;j++)combinations*=A;for(uint32_t key=0u;key<combinations;key++){
            uint8_t context[3];uint32_t z=key;for(int j=(int)order-1;j>=0;j--){context[j]=(uint8_t)(z%A);z/=A;}tc_prediction_counts q;tc_status st=tc_seq_query_context(&sm[order-1u],context,order,&q);uint64_t sum=0u;for(unsigned b=0u;b<A;b++)sum+=seq[order-1u][key][b];
            if(sum==0u)assert(st==TC_UNKNOWN);else{assert(st==TC_OK&&q.total==sum);for(unsigned b=0u;b<A;b++)assert(q.count[b]==seq[order-1u][key][b]);}
        }}
    }
}

int main(void)
{
    check_conditional(); check_sequence_exact(); check_validation_and_determinism(); check_missing_observations(); check_missing_differential();
    puts("phase2 differential PASS seeds=20 observations=3200000 missing_ticks=80000");
    return 0;
}
