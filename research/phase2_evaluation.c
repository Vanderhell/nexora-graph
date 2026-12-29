/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "temporal_candidates.h"
#include "graph_intelligence.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { ALPH = 8, COND_ALPH = 16, TRAIN = 6000, VALID = 2000, TEST = 4000, MAX_CONTEXTS = 512 };
static const size_t budgets[] = { 2048u, 4096u, 8192u, 16384u, 32768u };
/* The independent streams make the train/validation/test split reproducible. */
static const char *const names[] = {"iid", "common_independent", "rare_predictive", "lag1", "lag2", "lag4", "parity2", "parity3", "periodic", "noisy", "iid_8symbol", "sudden_shift", "gradual_shift", "missing_observations", "hidden_common_cause", "adversarial_saturation"};
static uint32_t random32(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static unsigned mode_order(unsigned mode) { return mode == 4u || mode == 6u || mode == 9u ? 2u : mode == 5u || mode == 7u || mode == 15u ? 3u : 1u; }
static void init_history(uint32_t *rng, uint8_t history[4], unsigned mode)
{
    for (unsigned i = 0; i < 4u; ++i) history[i] = (uint8_t)((mode==6u || mode==7u || mode==11u ? (random32(rng)>>16)%2u : (random32(rng) >> 16) % ALPH));
}
static uint8_t next_event(unsigned mode, uint32_t *rng, const uint8_t h[4], size_t t, unsigned phase)
{
    uint32_t z = random32(rng), u = (z >> 8) % 1000u;
    if (mode == 0u || mode == 10u) return (uint8_t)((z >> 16) % ALPH);
    if (mode == 1u) return (uint8_t)(u < 450u ? 0u : u < 800u ? 1u : 2u + ((z >> 16) % 6u));
    if (mode == 2u) {
        if (h[0] == 7u) return (uint8_t)(u < 900u ? 1u : 2u + ((z >> 16) % 6u));
        return (uint8_t)(u < 10u ? 7u : (z >> 16) % 7u);
    }
    if (mode == 3u) return (uint8_t)(u < 900u ? h[0] : (z >> 16) % ALPH);
    if (mode == 4u) return (uint8_t)(u < 900u ? h[1] : (z >> 16) % ALPH);
    if (mode == 5u) return (uint8_t)(u < 900u ? h[3] : (z >> 16) % ALPH);
    if (mode == 6u) return (uint8_t)((h[0] ^ h[1] ^ (u < 30u ? 1u : 0u)) & 1u);
    if (mode == 7u) return (uint8_t)((h[0] ^ h[1] ^ h[2] ^ (u < 30u ? 1u : 0u)) & 1u);
    if (mode == 8u) return (uint8_t)(t % 4u);
    if (mode == 11u) return (uint8_t)(u < 900u ? (phase==0u?h[0]:(h[0]^1u)) : ((z>>16)&1u));
    if (mode == 12u) { uint32_t copy=phase==0u?900u:(t>=4000u?100u:900u-(uint32_t)(t*800u/4000u)); return (uint8_t)(u<copy?h[0]:(z>>16)%ALPH); }
    if (mode == 13u) return (uint8_t)(u < 900u ? h[0] : (z >> 16) % ALPH);
    if (mode == 15u) return (uint8_t)((z>>16)%ALPH);
    return (uint8_t)(u < 700u ? h[0] : (z >> 16) % ALPH);
}
static void gen_stream(unsigned mode, uint32_t seed, size_t n, uint8_t *out, unsigned phase)
{
    uint32_t rng = seed; uint8_t h[4]; init_history(&rng, h, mode); uint8_t latent=(uint8_t)(random32(&rng)&1u);
    for (size_t t = 0; t < n; ++t) {
        uint8_t x;
        if(mode==14u) { uint32_t z=random32(&rng); if((z&1023u)<80u)latent^=1u; uint8_t observation=(uint8_t)(latent^((z>>12)%100u<5u)); x=(uint8_t)(((t&1u)*2u)+observation); }
        else x = next_event(mode, &rng, h, t, phase);
        out[t] = (mode==13u && (random32(&rng)%5u)==0u) ? UINT8_MAX : x;
        h[3] = h[2]; h[2] = h[1]; h[1] = h[0]; h[0] = x;
    }
}
static uint32_t ctx_key(const uint8_t *stream, size_t end, unsigned order)
{
    uint32_t key = 0u;
    for (unsigned i = order; i > 0u; --i) key = key * ALPH + stream[end - i];
    return key;
}
static unsigned valid_windows(const uint8_t *x,size_t n,unsigned order)
{
    unsigned eligible=0u;for(size_t t=order;t<n;t++){int valid=x[t]!=UINT8_MAX;for(unsigned j=0;j<order&&valid;j++)valid=x[t-order+j]!=UINT8_MAX;if(valid)eligible++;}return eligible;
}
static void train_dense(const uint8_t *x, size_t n, unsigned order, uint16_t table[MAX_CONTEXTS][ALPH], uint32_t marginal[ALPH])
{
    memset(table, 0, MAX_CONTEXTS * ALPH * sizeof(uint16_t)); memset(marginal, 0, ALPH * sizeof(uint32_t));
    for (size_t t = 0; t < n; ++t) {
        if (x[t] == UINT8_MAX) continue;
        ++marginal[x[t]];
        int valid=t>=order; for(unsigned j=0;j<order&&valid;j++)valid=x[t-order+j]!=UINT8_MAX;
        if (valid) ++table[ctx_key(x, t, order)][x[t]];
    }
}
typedef struct { uint32_t key; uint16_t total; uint8_t used; uint8_t pad; uint16_t count[ALPH]; } sparse_entry;
typedef struct { sparse_entry *entry; uint32_t capacity; uint32_t replacements; unsigned order; } sparse_model;
static void sparse_train(sparse_model *m, const uint8_t *x, size_t n)
{
    for (size_t t = m->order; t < n; ++t) {
        int valid=x[t]!=UINT8_MAX;for(unsigned j=0;j<m->order&&valid;j++)valid=x[t-m->order+j]!=UINT8_MAX;if(!valid)continue;
        uint32_t key = ctx_key(x, t, m->order); sparse_entry *e = NULL;
        for (uint32_t i = 0; i < m->capacity; ++i) if (m->entry[i].used && m->entry[i].key == key) { e = &m->entry[i]; break; }
        if (e == NULL) {
            for (uint32_t i = 0; i < m->capacity; ++i) if (!m->entry[i].used) { e = &m->entry[i]; break; }
            if (e == NULL) {
                uint32_t v = 0u;
                for (uint32_t i = 1u; i < m->capacity; ++i)
                    if (m->entry[i].total < m->entry[v].total || (m->entry[i].total == m->entry[v].total && m->entry[i].key < m->entry[v].key)) v = i;
                e = &m->entry[v]; memset(e, 0, sizeof(*e)); ++m->replacements;
            }
            e->used = 1u; e->key = key;
        }
        ++e->total; ++e->count[x[t]];
    }
}
static const sparse_entry *sparse_find(const sparse_model *m, uint32_t key)
{
    for (uint32_t i = 0; i < m->capacity; ++i) if (m->entry[i].used && m->entry[i].key == key) return &m->entry[i];
    return NULL;
}
static double sparse_score(const sparse_model *m, const uint8_t *x, size_t n, const uint32_t marginal[ALPH],
                          double alpha, unsigned *correct, unsigned *unknown, double *logloss)
{
    unsigned hit = 0u, unk = 0u; double loss = 0.0; uint64_t mt = 0u;
    for (unsigned a = 0; a < ALPH; ++a) mt += marginal[a];
    unsigned eligible=0u;
    for (size_t t = m->order; t < n; ++t) {
        int valid=x[t]!=UINT8_MAX;for(unsigned j=0;j<m->order&&valid;j++)valid=x[t-m->order+j]!=UINT8_MAX;if(!valid)continue;++eligible;
        const sparse_entry *e = sparse_find(m, ctx_key(x, t, m->order));
        uint64_t total = e ? e->total : mt; if (!e) ++unk;
        unsigned best = 0u; double bestp = -1.0;
        for (unsigned a = 0; a < ALPH; ++a) {
            uint64_t count = e ? e->count[a] : marginal[a];
            double p = ((double)count + alpha) / ((double)total + alpha * (double)ALPH);
            if (p > bestp) { bestp = p; best = a; }
            if (a == x[t]) loss -= log(p);
        }
        hit += best == x[t];
    }
    *correct = hit; *unknown = unk; *logloss = eligible?loss / (double)eligible:0.0;
    return eligible?(double)hit / (double)eligible:0.0;
}
static int true_pair(unsigned mode,unsigned lag,unsigned a,unsigned b)
{
    if(mode==2u) return lag==1u && a==7u && b==1u;
    if(mode==3u || mode==9u) return lag==1u && a==b;
    if(mode==4u) return lag==2u && a==b;
    if(mode==5u) return lag==4u && a==b;
    if(mode==8u) return lag<=4u && b==(a+lag)%4u && a<4u;
    if(mode==14u) { unsigned sensor=(a>=2u); unsigned target_sensor=sensor^(lag&1u); return b==target_sensor*2u+(a&1u); }
    if(mode==11u || mode==12u) return lag==1u && a<2u && a==b;
    if(mode==13u) return lag==1u && a<ALPH && b<ALPH && a==b;
    return 0;
}
static double wilson(uint64_t k,uint64_t n,double z,int upper)
{
    if(n==0u)return upper?1.0:0.0;
    if(k>n)k=n;
    double dn=(double)n, p=(double)k/dn, z2=z*z, den=1.0+z2/dn;
    double center=(p+z2/(2.0*dn))/den;
    double margin=z*sqrt((p*(1.0-p)/dn)+(z2/(4.0*dn*dn)))/den;
    double bound=upper?center+margin:center-margin;
    return bound<0.0?0.0:bound>1.0?1.0:bound;
}
static int relation(uint64_t joint,uint64_t source,uint64_t dest,uint64_t total)
{
    const double z=3.5; /* conservative family-wise screening across 256 tests */
    if(joint<20u || source<20u || dest==0u || total==0u || joint>source) return 0;
    return wilson(joint,source,z,0)>wilson(dest,total,z,1);
}
static int relation_threshold(uint64_t joint,uint64_t source,uint64_t dest,uint64_t total,double z)
{
    if(joint<20u || source<20u || dest==0u || total==0u || joint>source)return 0;
    return wilson(joint,source,z,0)>wilson(dest,total,z,1);
}

typedef struct { uint32_t key, estimate, error; uint8_t used; } ss_pair_entry;
typedef struct { ss_pair_entry *entries; uint32_t capacity, replacements; uint32_t source[4][COND_ALPH], destination[4][COND_ALPH], total[4]; } ss_pair_model;
typedef struct { uint32_t key, count; uint8_t used; } sparse_pair_entry;
typedef struct { sparse_pair_entry *entries; uint32_t capacity, tracked; uint32_t source[4][COND_ALPH], destination[4][COND_ALPH], total[4]; } sparse_pair_model;
typedef struct { uint32_t *table; uint32_t width; uint32_t source[4][COND_ALPH], destination[4][COND_ALPH], total[4]; } cms_pair_model;
typedef struct { unsigned discoveries, validation_replicated, validation_true_positive, validation_false_positive, test_replicated, true_positive, false_discovery, indeterminate, approximate; } discovery_metrics;

static uint32_t pair_key(unsigned lag,unsigned a,unsigned b) { return ((uint32_t)lag<<16)|((uint32_t)a<<8)|(uint32_t)b; }
static uint32_t cms_hash(uint32_t x,unsigned row)
{
    x^=UINT32_C(0x9e3779b9)*(row+1u);x^=x>>16;x*=UINT32_C(0x7feb352d);x^=x>>15;x*=UINT32_C(0x846ca68b);return x^(x>>16);
}
static int ss_pair_add(ss_pair_model*m,uint32_t key)
{
    ss_pair_entry*e=NULL;for(uint32_t i=0;i<m->capacity;i++)if(m->entries[i].used&&m->entries[i].key==key){e=&m->entries[i];break;}
    if(e){e->estimate++;return 1;}for(uint32_t i=0;i<m->capacity;i++)if(!m->entries[i].used){e=&m->entries[i];break;}
    if(!e){uint32_t v=0u;for(uint32_t i=1;i<m->capacity;i++)if(m->entries[i].estimate<m->entries[v].estimate||(m->entries[i].estimate==m->entries[v].estimate&&m->entries[i].key<m->entries[v].key))v=i;e=&m->entries[v];e->error=e->estimate;e->estimate++;e->key=key;m->replacements++;return 1;}
    e->key=key;e->estimate=1u;e->error=0u;e->used=1u;return 1;
}
static int sparse_pair_add(sparse_pair_model*m,uint32_t key)
{
    for(uint32_t i=0;i<m->capacity;i++)if(m->entries[i].used&&m->entries[i].key==key){m->entries[i].count++;return 1;}
    for(uint32_t i=0;i<m->capacity;i++)if(!m->entries[i].used){m->entries[i].used=1u;m->entries[i].key=key;m->entries[i].count=1u;m->tracked++;return 1;}
    return 0;
}
static void cms_pair_add(cms_pair_model*m,uint32_t key)
{
    for(unsigned r=0;r<4u;r++)m->table[(size_t)r*m->width+cms_hash(key,r)%m->width]++;
}
static uint32_t cms_pair_estimate(const cms_pair_model*m,uint32_t key)
{
    uint32_t z=UINT32_MAX;for(unsigned r=0;r<4u;r++){uint32_t v=m->table[(size_t)r*m->width+cms_hash(key,r)%m->width];if(v<z)z=v;}return z;
}
static void contingency(const uint8_t*x,size_t n,uint32_t pair[4][COND_ALPH][COND_ALPH],
                        uint32_t src[4][COND_ALPH],uint32_t dst[4][COND_ALPH],uint32_t total[4])
{
    memset(pair,0,4u*COND_ALPH*COND_ALPH*sizeof(uint32_t));memset(src,0,4u*COND_ALPH*sizeof(uint32_t));
    memset(dst,0,4u*COND_ALPH*sizeof(uint32_t));memset(total,0,4u*sizeof(uint32_t));
    for(size_t t=0;t<n;t++)for(unsigned l=1;l<=4u&&t>=l;l++){if(x[t]==UINT8_MAX||x[t-l]==UINT8_MAX)continue;unsigned a=x[t-l],b=x[t];pair[l-1u][a][b]++;src[l-1u][a]++;dst[l-1u][b]++;total[l-1u]++;}
}
static void contingency_small(const uint8_t*x,size_t n,uint32_t pair[4][ALPH][ALPH],
                              uint32_t src[4][ALPH],uint32_t dst[4][ALPH],uint32_t total[4])
{
    memset(pair,0,4u*ALPH*ALPH*sizeof(uint32_t));memset(src,0,4u*ALPH*sizeof(uint32_t));
    memset(dst,0,4u*ALPH*sizeof(uint32_t));memset(total,0,4u*sizeof(uint32_t));
    for(size_t t=0;t<n;t++)for(unsigned l=1;l<=4u&&t>=l;l++){if(x[t]==UINT8_MAX||x[t-l]==UINT8_MAX)continue;unsigned a=x[t-l],b=x[t];pair[l-1u][a][b]++;src[l-1u][a]++;dst[l-1u][b]++;total[l-1u]++;}
}
static void gen_cond_stream(unsigned mode,uint32_t seed,size_t n,uint8_t*out,unsigned phase)
{
    if(mode!=16u){gen_stream(mode,seed,n,out,phase);return;}
    uint32_t r=seed;for(size_t i=0;i<n;i++)out[i]=(uint8_t)(random32(&r)%COND_ALPH);
}
static const char*conditional_name(unsigned mode){return mode==16u?"high_cardinality16":names[mode];}
static void print_discovery(const char*name,unsigned mode,unsigned seed,size_t budget,size_t bytes,
                            unsigned replacements,const discovery_metrics*m,unsigned truths,double threshold)
{
    double precision=m->discoveries?(double)m->true_positive/(double)m->discoveries:0.0;
    double recall=truths?(double)m->true_positive/(double)truths:0.0;
    printf("CONDBASE,%s,%s,%u,%zu,%zu,%u,%u,%u,%u,%u,%u,%u,%.6f,%.6f,%u,%u,%.1f\n",name,conditional_name(mode),seed,budget,bytes,replacements,m->discoveries,m->validation_replicated,m->test_replicated,m->true_positive,m->false_discovery,m->indeterminate,precision,recall,truths,m->approximate,threshold);
}

static discovery_metrics evaluate_screen(unsigned mode,uint32_t estimate[4][COND_ALPH][COND_ALPH],
                                          uint8_t unknown[4][COND_ALPH][COND_ALPH],
                                          uint32_t source[4][COND_ALPH],uint32_t destination[4][COND_ALPH],uint32_t total[4],
                                          uint32_t valid_pair[4][COND_ALPH][COND_ALPH],uint32_t valid_source[4][COND_ALPH],uint32_t valid_destination[4][COND_ALPH],uint32_t valid_total[4],
                                          uint32_t test_pair[4][COND_ALPH][COND_ALPH],uint32_t test_source[4][COND_ALPH],uint32_t test_destination[4][COND_ALPH],uint32_t test_total[4],double z)
{
    discovery_metrics m={0};
    for(unsigned l=1;l<=4u;l++)for(unsigned a=0;a<COND_ALPH;a++)for(unsigned b=0;b<COND_ALPH;b++){
        unsigned k=l-1u;if(unknown[k][a][b]){m.indeterminate++;continue;}
        if(!relation_threshold(estimate[k][a][b],source[k][a],destination[k][b],total[k],z))continue;
        int truth=true_pair(mode,l,a,b);m.discoveries++;
        int vr=relation_threshold(valid_pair[k][a][b],valid_source[k][a],valid_destination[k][b],valid_total[k],z);
        int tr=relation_threshold(test_pair[k][a][b],test_source[k][a],test_destination[k][b],test_total[k],z);
        if(vr)m.validation_replicated++;
        if(tr)m.test_replicated++;
        if(truth&&vr)m.validation_true_positive++;
        if(!truth&&vr)m.validation_false_positive++;
        if(truth&&tr)m.true_positive++;
        if(!truth)m.false_discovery++;
    }
    return m;
}
static double select_screen_threshold(unsigned mode,uint32_t estimate[4][COND_ALPH][COND_ALPH],
                                      uint8_t unknown[4][COND_ALPH][COND_ALPH],uint32_t source[4][COND_ALPH],
                                      uint32_t destination[4][COND_ALPH],uint32_t total[4],
                                      uint32_t valid_pair[4][COND_ALPH][COND_ALPH],uint32_t valid_source[4][COND_ALPH],
                                      uint32_t valid_destination[4][COND_ALPH],uint32_t valid_total[4],unsigned truths)
{
    static const double levels[]={2.5,3.0,3.5,4.0,4.5,5.0,6.0,8.0,10.0,12.0};double best_z=levels[0],best_f=-1.0;
    for(unsigned i=0;i<sizeof(levels)/sizeof(levels[0]);i++){
        discovery_metrics m=evaluate_screen(mode,estimate,unknown,source,destination,total,valid_pair,valid_source,valid_destination,valid_total,valid_pair,valid_source,valid_destination,valid_total,levels[i]);
        unsigned fn=truths>m.validation_true_positive?truths-m.validation_true_positive:0u;
        double den=(double)(2u*m.validation_true_positive+m.validation_false_positive+fn);
        double f=den!=0.0?2.0*(double)m.validation_true_positive/den:0.0;
        if(f>best_f||(f==best_f&&levels[i]>best_z)){best_f=f;best_z=levels[i];}
    }
    return best_z;
}

static void conditional_baselines(void)
{
    uint8_t train[TRAIN],valid[VALID],test[TEST];
    uint32_t tr_pair[4][COND_ALPH][COND_ALPH],tr_src[4][COND_ALPH],tr_dst[4][COND_ALPH],tr_total[4];
    uint32_t va_pair[4][COND_ALPH][COND_ALPH],va_src[4][COND_ALPH],va_dst[4][COND_ALPH],va_total[4];
    uint32_t te_pair[4][COND_ALPH][COND_ALPH],te_src[4][COND_ALPH],te_dst[4][COND_ALPH],te_total[4];
    puts("CONDBASE,model,workload,seed,budget,model_bytes,replacements,discoveries,validation_replicated,test_replicated,true_links,false_discoveries,indeterminate,precision,recall,planted_links,approximate_entries,z_threshold");
    for(unsigned mode=0;mode<=16u;mode++)for(unsigned seed=1;seed<=20u;seed++){
        gen_cond_stream(mode,seed*UINT32_C(7919)+3u,TRAIN,train,0u);
        gen_cond_stream(mode,seed*UINT32_C(104729)+37u,VALID,valid,0u);
        gen_cond_stream(mode,seed*UINT32_C(15485863)+997u,TEST,test,(mode==11u||mode==12u)?1u:0u);
        contingency(train,TRAIN,tr_pair,tr_src,tr_dst,tr_total);
        contingency(valid,VALID,va_pair,va_src,va_dst,va_total);
        contingency(test,TEST,te_pair,te_src,te_dst,te_total);
        unsigned truths=0u;for(unsigned l=1;l<=4u;l++)for(unsigned a=0;a<COND_ALPH;a++)for(unsigned b=0;b<COND_ALPH;b++)truths+=(unsigned)true_pair(mode,l,a,b);
        for(unsigned bi=0;bi<sizeof(budgets)/sizeof(budgets[0]);bi++){
            size_t budget=budgets[bi];
            tc_cond_config cfg={COND_ALPH,4u,0u,1u};
            size_t cand_fixed=sizeof(tc_conditional)+(size_t)cfg.max_lag*COND_ALPH*2u*sizeof(uint64_t)+(size_t)cfg.max_lag*sizeof(uint64_t)+64u;
            uint32_t cand_cap=budget>cand_fixed?(uint32_t)((budget-cand_fixed)/sizeof(tc_cond_entry)):0u;if(cand_cap>4u*COND_ALPH*COND_ALPH)cand_cap=4u*COND_ALPH*COND_ALPH;
            cfg.capacity=cand_cap;size_t cand_arena_bytes=0u;(void)tc_cond_memory_bytes(cfg,&cand_arena_bytes);
            union{uint64_t align;uint8_t bytes[32768];}cand_arena;tc_conditional cand;
            (void)tc_cond_init(&cand,&cand_arena,cand_arena_bytes,cfg);

            size_t ss_fixed=sizeof(ss_pair_model)+64u;
            uint32_t ss_cap=budget>ss_fixed?(uint32_t)((budget-ss_fixed)/sizeof(ss_pair_entry)):0u;if(ss_cap>4u*COND_ALPH*COND_ALPH)ss_cap=4u*COND_ALPH*COND_ALPH;
            union{uint64_t align;uint8_t bytes[32768];}ss_arena;memset(&ss_arena,0,sizeof ss_arena);
            ss_pair_model ss={(ss_pair_entry*)(void*)ss_arena.bytes,ss_cap,0u,{{0}},{{0}}, {0}};
            size_t sparse_fixed=sizeof(sparse_pair_model)+64u;
            uint32_t sparse_cap=budget>sparse_fixed?(uint32_t)((budget-sparse_fixed)/sizeof(sparse_pair_entry)):0u;if(sparse_cap>4u*COND_ALPH*COND_ALPH)sparse_cap=4u*COND_ALPH*COND_ALPH;
            union{uint64_t align;uint8_t bytes[32768];}sparse_arena;memset(&sparse_arena,0,sizeof sparse_arena);
            sparse_pair_model sparse={(sparse_pair_entry*)(void*)sparse_arena.bytes,sparse_cap,0u,{{0}},{{0}},{0}};
            size_t cms_fixed=sizeof(cms_pair_model)+64u;uint32_t cms_width=budget>cms_fixed?(uint32_t)((budget-cms_fixed)/(4u*sizeof(uint32_t))):0u;if(cms_width>4u*COND_ALPH*COND_ALPH)cms_width=4u*COND_ALPH*COND_ALPH;
            union{uint64_t align;uint32_t values[4][1024];}cms_arena;memset(&cms_arena,0,sizeof cms_arena);
            cms_pair_model cms={(uint32_t*)(void*)cms_arena.values,cms_width,{{0}},{{0}},{0}};
            for(size_t t=0;t<TRAIN;t++){
                if(train[t]==UINT8_MAX){(void)tc_cond_missing(&cand);continue;}
                for(unsigned l=1;l<=4u&&t>=l;l++){
                    if(train[t-l]==UINT8_MAX)continue;
                    unsigned a=train[t-l],b=train[t];uint32_t key=pair_key(l,a,b);
                    ss.source[l-1u][a]++;ss.destination[l-1u][b]++;ss.total[l-1u]++;(void)ss_pair_add(&ss,key);
                    sparse.source[l-1u][a]++;sparse.destination[l-1u][b]++;sparse.total[l-1u]++;(void)sparse_pair_add(&sparse,key);
                    cms.source[l-1u][a]++;cms.destination[l-1u][b]++;cms.total[l-1u]++;cms_pair_add(&cms,key);
                }
                (void)tc_cond_observe(&cand,train[t]);
            }
            discovery_metrics cm={0},sm={0},spm={0},mm={0},dm={0};unsigned tracked=0u;
            uint32_t cand_est[4][COND_ALPH][COND_ALPH]={{{0}}},ss_est[4][COND_ALPH][COND_ALPH]={{{0}}},sparse_est[4][COND_ALPH][COND_ALPH]={{{0}}},cms_est[4][COND_ALPH][COND_ALPH]={{{0}}};
            uint8_t cand_unknown[4][COND_ALPH][COND_ALPH]={{{0}}},ss_unknown[4][COND_ALPH][COND_ALPH]={{{0}}},sparse_unknown[4][COND_ALPH][COND_ALPH]={{{0}}},known[4][COND_ALPH][COND_ALPH]={{{0}}};
            uint32_t dense_bytes=(uint32_t)(sizeof tr_pair+sizeof tr_src+sizeof tr_dst+sizeof tr_total+64u);
            for(unsigned l=1;l<=4u;l++)for(unsigned a=0;a<COND_ALPH;a++)for(unsigned b=0;b<COND_ALPH;b++){
                uint32_t key=pair_key(l,a,b);int truth=true_pair(mode,l,a,b);
                tc_interval q;uint64_t os,is,pt;tc_status cs=tc_cond_query(&cand,(uint8_t)l,(uint8_t)a,(uint8_t)b,&q,&os,&is,&pt);
                if(cs==TC_UNKNOWN){cm.indeterminate++;cand_unknown[l-1u][a][b]=1u;}else{
                    tracked++;if(q.error)cm.approximate++;
                    cand_est[l-1u][a][b]=(uint32_t)q.lower;
                    if(relation(q.lower,os,is,pt)){
                        cm.discoveries++;if(relation(va_pair[l-1u][a][b],va_src[l-1u][a],va_dst[l-1u][b],va_total[l-1u]))cm.validation_replicated++;
                        int held=relation(te_pair[l-1u][a][b],te_src[l-1u][a],te_dst[l-1u][b],te_total[l-1u]);if(held)cm.test_replicated++;
                        if(truth&&held)cm.true_positive++;
                        if(!truth)cm.false_discovery++;
                    }
                }
                ss_pair_entry*se=NULL;for(uint32_t i=0;i<ss.capacity;i++)if(ss.entries[i].used&&ss.entries[i].key==key){se=&ss.entries[i];break;}
                if(!se){sm.indeterminate++;ss_unknown[l-1u][a][b]=1u;}else{
                    if(se->error)sm.approximate++;
                    uint64_t lower=(uint64_t)(se->estimate-se->error);
                    ss_est[l-1u][a][b]=(uint32_t)lower;
                    if(relation(lower,ss.source[l-1u][a],ss.destination[l-1u][b],ss.total[l-1u])){
                        sm.discoveries++;if(relation(va_pair[l-1u][a][b],va_src[l-1u][a],va_dst[l-1u][b],va_total[l-1u]))sm.validation_replicated++;
                        int held=relation(te_pair[l-1u][a][b],te_src[l-1u][a],te_dst[l-1u][b],te_total[l-1u]);if(held)sm.test_replicated++;
                        if(truth&&held)sm.true_positive++;
                        if(!truth)sm.false_discovery++;
                    }
                }
                sparse_pair_entry*spe=NULL;for(uint32_t i=0;i<sparse.capacity;i++)if(sparse.entries[i].used&&sparse.entries[i].key==key){spe=&sparse.entries[i];break;}
                if(!spe){spm.indeterminate++;sparse_unknown[l-1u][a][b]=1u;}else{
                    sparse_est[l-1u][a][b]=spe->count;
                    if(relation(spe->count,sparse.source[l-1u][a],sparse.destination[l-1u][b],sparse.total[l-1u])){
                        spm.discoveries++;if(relation(va_pair[l-1u][a][b],va_src[l-1u][a],va_dst[l-1u][b],va_total[l-1u]))spm.validation_replicated++;
                        int held=relation(te_pair[l-1u][a][b],te_src[l-1u][a],te_dst[l-1u][b],te_total[l-1u]);if(held)spm.test_replicated++;
                        if(truth&&held)spm.true_positive++;
                        if(!truth)spm.false_discovery++;
                    }
                }
                if(cms_width){uint32_t estimate=cms_pair_estimate(&cms,key);cms_est[l-1u][a][b]=estimate;if(relation(estimate,cms.source[l-1u][a],cms.destination[l-1u][b],cms.total[l-1u])){
                    mm.discoveries++;if(relation(va_pair[l-1u][a][b],va_src[l-1u][a],va_dst[l-1u][b],va_total[l-1u]))mm.validation_replicated++;
                    int held=relation(te_pair[l-1u][a][b],te_src[l-1u][a],te_dst[l-1u][b],te_total[l-1u]);if(held)mm.test_replicated++;
                    if(truth&&held)mm.true_positive++;
                    if(!truth)mm.false_discovery++;
                }}
                if(relation(tr_pair[l-1u][a][b],tr_src[l-1u][a],tr_dst[l-1u][b],tr_total[l-1u])){
                    dm.discoveries++;if(relation(va_pair[l-1u][a][b],va_src[l-1u][a],va_dst[l-1u][b],va_total[l-1u]))dm.validation_replicated++;
                    int held=relation(te_pair[l-1u][a][b],te_src[l-1u][a],te_dst[l-1u][b],te_total[l-1u]);if(held)dm.test_replicated++;
                    if(truth&&held)dm.true_positive++;
                    if(!truth)dm.false_discovery++;
                }
                known[l-1u][a][b]=0u;
            }
            size_t cand_bytes=sizeof cand+cand_arena_bytes+64u;
            size_t ss_bytes=ss_fixed+(size_t)ss_cap*sizeof(ss_pair_entry);
            size_t sparse_bytes=sparse_fixed+(size_t)sparse_cap*sizeof(sparse_pair_entry);
            size_t cms_bytes=cms_fixed+(size_t)cms_width*4u*sizeof(uint32_t);
            print_discovery("GI_conditional_fixed_z3.5",mode,seed,budget,cand_bytes,cand.replacements,&cm,truths,3.5);
            print_discovery("independent_SpaceSaving_fixed_z3.5",mode,seed,budget,ss_bytes,ss.replacements,&sm,truths,3.5);
            if(sparse_bytes<=budget)print_discovery("sparse_exact_fixed_z3.5",mode,seed,budget,sparse_bytes,0u,&spm,truths,3.5);
            else print_discovery("sparse_exact_NO_FIT",mode,seed,budget,sparse_bytes,0u,&(discovery_metrics){0},truths,0.0);
            print_discovery("CountMinSketch_fixed_z3.5",mode,seed,budget,cms_bytes,0u,&mm,truths,3.5);
            if(dense_bytes<=budget)print_discovery("dense_exact_fixed_z3.5",mode,seed,budget,dense_bytes,0u,&dm,truths,3.5);
            else print_discovery("dense_exact_NO_FIT",mode,seed,budget,dense_bytes,0u,&(discovery_metrics){0},truths,0.0);
            double cz=select_screen_threshold(mode,cand_est,cand_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,truths);
            double sz=select_screen_threshold(mode,ss_est,ss_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,truths);
            double spz=select_screen_threshold(mode,sparse_est,sparse_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,truths);
            double mz=select_screen_threshold(mode,cms_est,known,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,truths);
            double dz=select_screen_threshold(mode,tr_pair,known,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,truths);
            discovery_metrics cmt=evaluate_screen(mode,cand_est,cand_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,te_pair,te_src,te_dst,te_total,cz);
            discovery_metrics smt=evaluate_screen(mode,ss_est,ss_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,te_pair,te_src,te_dst,te_total,sz);
            discovery_metrics spt=evaluate_screen(mode,sparse_est,sparse_unknown,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,te_pair,te_src,te_dst,te_total,spz);
            discovery_metrics mmt=evaluate_screen(mode,cms_est,known,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,te_pair,te_src,te_dst,te_total,mz);
            discovery_metrics dmt=evaluate_screen(mode,tr_pair,known,tr_src,tr_dst,tr_total,va_pair,va_src,va_dst,va_total,te_pair,te_src,te_dst,te_total,dz);
            cmt.approximate=cm.approximate;smt.approximate=sm.approximate;
            print_discovery("GI_conditional_validation_tuned",mode,seed,budget,cand_bytes,cand.replacements,&cmt,truths,cz);
            print_discovery("independent_SpaceSaving_validation_tuned",mode,seed,budget,ss_bytes,ss.replacements,&smt,truths,sz);
            if(sparse_bytes<=budget)print_discovery("sparse_exact_validation_tuned",mode,seed,budget,sparse_bytes,0u,&spt,truths,spz);
            else print_discovery("sparse_exact_NO_FIT",mode,seed,budget,sparse_bytes,0u,&(discovery_metrics){0},truths,0.0);
            print_discovery("CountMinSketch_validation_tuned",mode,seed,budget,cms_bytes,0u,&mmt,truths,mz);
            if(dense_bytes<=budget)print_discovery("dense_exact_validation_tuned",mode,seed,budget,dense_bytes,0u,&dmt,truths,dz);
            else print_discovery("dense_exact_NO_FIT",mode,seed,budget,dense_bytes,0u,&(discovery_metrics){0},truths,0.0);
            gi_config gc={4u,1u,TRAIN,1u};size_t gi_min=0u,gi_align=0u;(void)gi_memory_requirements(gc,&gi_min,&gi_align);(void)gi_align;
            if(gi_min<=budget){print_discovery("GI003_production_not_evaluated",mode,seed,budget,gi_min,0u,&(discovery_metrics){0},truths,0.0);}
            else print_discovery("GI003_production_NO_FIT",mode,seed,budget,gi_min,0u,&(discovery_metrics){0},truths,0.0);
            (void)tracked;
        }
    }
}

static void conditional_campaign(void)
{
    uint8_t train[TRAIN], test[TEST];
    puts("CONDITIONAL: workload,seed,budget,candidate_bytes,dense_exact_bytes,tracked,approximate,indeterminate,discoveries,heldout_replicated,true_positives,false_discoveries,precision,recall,exact_discoveries,exact_replicated,exact_true_positives,exact_false,exact_precision,exact_recall");
    for(unsigned mode=0;mode<sizeof(names)/sizeof(names[0]);++mode) for(unsigned seed=1;seed<=20u;++seed) {
        gen_stream(mode,seed*UINT32_C(7919)+3u,TRAIN,train,0u);
        gen_stream(mode,seed*UINT32_C(15485863)+997u,TEST,test,(mode==11u||mode==12u)?1u:0u);
        for(unsigned bi=0;bi<sizeof(budgets)/sizeof(budgets[0]);++bi) {
            size_t budget=budgets[bi]; tc_cond_config cfg={ALPH,4u,0u,1u};
            size_t fixed=sizeof(tc_conditional)+(size_t)cfg.max_lag*ALPH*2u*sizeof(uint64_t)+(size_t)cfg.max_lag*sizeof(uint64_t)+64u;
            uint32_t cap=budget>fixed?(uint32_t)((budget-fixed)/sizeof(tc_cond_entry)):0u;
            if(cap>256u) cap=256u;
            cfg.capacity=cap;
            size_t need=0u; (void)tc_cond_memory_bytes(cfg,&need);
            union { uint64_t align; unsigned char bytes[32768]; } arena;
            tc_conditional m; (void)tc_cond_init(&m,&arena,need,cfg);
            uint32_t pair[4][ALPH][ALPH]={{{0}}},src[4][ALPH]={{0}},dst[4][ALPH]={{0}},tot[4]={0};
            for(size_t t=0;t<TRAIN;++t) {
                if(train[t]==UINT8_MAX){(void)tc_cond_missing(&m);continue;}
                (void)tc_cond_observe(&m,train[t]);
                for(unsigned lag=1;lag<=4u && t>=lag;++lag){if(train[t-lag]==UINT8_MAX)continue;unsigned a=train[t-lag],b=train[t];++pair[lag-1u][a][b];++src[lag-1u][a];++dst[lag-1u][b];++tot[lag-1u];}
            }
            uint32_t testpair[4][ALPH][ALPH]={{{0}}},testsrc[4][ALPH]={{0}},testdst[4][ALPH]={{0}},testtot[4]={0};
            contingency_small(test,TEST,testpair,testsrc,testdst,testtot);
            unsigned discovered=0u,replicated=0u,true_hits=0u,false_count=0u,exact_d=0u,exact_rep=0u,exact_true=0u,exact_f=0u,approx=0u,indeterminate=0u;
            unsigned tracked=0u,truths=0u;
            for(unsigned l=1;l<=4u;++l) for(unsigned a=0;a<ALPH;++a) for(unsigned b=0;b<ALPH;++b) {
                int truth=true_pair(mode,l,a,b); truths+=(unsigned)truth;
                tc_interval q; uint64_t os,is,pt;
                tc_status s=tc_cond_query(&m,(uint8_t)l,(uint8_t)a,(uint8_t)b,&q,&os,&is,&pt);
                if(s==TC_UNKNOWN){++indeterminate;}
                else {
                    ++tracked; if(q.error!=0u)++approx;
                    if(relation(q.lower,os,is,pt)) {
                        ++discovered;
                        int rep=relation(testpair[l-1u][a][b],testsrc[l-1u][a],testdst[l-1u][b],testtot[l-1u]);
                        if(rep)++replicated;
                        if(truth && rep)++true_hits;
                        else ++false_count;
                    }
                }
                if(relation(pair[l-1u][a][b],src[l-1u][a],dst[l-1u][b],tot[l-1u])) {
                    ++exact_d;
                    int rep=relation(testpair[l-1u][a][b],testsrc[l-1u][a],testdst[l-1u][b],testtot[l-1u]);
                    if(rep)++exact_rep;
                    if(truth && rep)++exact_true;
                    else ++exact_f;
                }
            }
            double precision=discovered?(double)true_hits/discovered:0.0;
            double recall=truths?(double)true_hits/truths:0.0;
            double ep=exact_d?(double)exact_true/exact_d:0.0, er=truths?(double)exact_true/truths:0.0;
            size_t used=sizeof(tc_conditional)+need+64u;
            size_t dense_bytes=sizeof(pair)+sizeof(src)+sizeof(dst)+sizeof(tot)+64u;
            printf("COND,%s,%u,%zu,%zu,%zu,%u,%u,%u,%u,%u,%u,%u,%.6f,%.6f,%u,%u,%u,%u,%.6f,%.6f\n",names[mode],seed,budget,used,dense_bytes,tracked,approx,indeterminate,discovered,replicated,true_hits,false_count,precision,recall,exact_d,exact_rep,exact_true,exact_f,ep,er);
        }
    }
}
static double score_stream(const tc_sequence *model, const uint8_t *x, size_t n, unsigned order,
                           uint16_t dense[MAX_CONTEXTS][ALPH], const uint32_t marginal[ALPH],
                           double alpha, int use_dense, unsigned *correct, unsigned *unknown,
                           double *logloss)
{
    unsigned hit = 0u, unk = 0u, eligible=0u; double loss = 0.0;
    uint64_t marginal_total = 0u;
    for (unsigned a = 0; a < ALPH; ++a) marginal_total += marginal[a];
    for (size_t t = order; t < n; ++t) {
        int valid=x[t]!=UINT8_MAX;for(unsigned j=0;j<order&&valid;j++)valid=x[t-order+j]!=UINT8_MAX;if(!valid)continue;++eligible;
        uint8_t ctx[3];
        for (unsigned i = 0; i < order; ++i) ctx[i] = x[t - order + i];
        tc_prediction_counts q; tc_status st = tc_seq_query_context(model, ctx, order, &q);
        uint64_t scratch[ALPH] = {0}; const uint64_t *counts = NULL; uint64_t total = 0u;
        if (use_dense) {
            uint32_t k = ctx_key(x, t, order);
            for (unsigned a = 0; a < ALPH; ++a) { scratch[a] = dense[k][a]; total += scratch[a]; }
            if (total == 0u) { for (unsigned a = 0; a < ALPH; ++a) scratch[a] = marginal[a]; total = marginal_total; }
            counts = scratch;
        }
        else if (st == TC_OK) { counts = q.count; total = q.total; }
        else { ++unk; for (unsigned a = 0; a < ALPH; ++a) scratch[a] = marginal[a]; counts = scratch; total = marginal_total; }
        unsigned best = 0u;
        double bestp = -1.0;
        for (unsigned a = 0; a < ALPH; ++a) {
            double p = ((double)counts[a] + alpha) / ((double)total + alpha * (double)ALPH);
            if (p > bestp) { bestp = p; best = a; }
            if (a == x[t]) loss -= log(p);
        }
        hit += (best == x[t]);
    }
    *correct = hit; *unknown = unk; *logloss = eligible?loss / (double)eligible:0.0;
    return eligible?(double)hit / (double)eligible:0.0;
}
static void run(void)
{
    uint8_t train[TRAIN], valid[VALID], test[TEST];
    uint16_t dense[MAX_CONTEXTS][ALPH]; uint32_t marginal[ALPH];
    const double alphas[] = {0.25, 0.5, 1.0, 2.0, 4.0};
    puts("workload,seed,budget,order,candidate_bytes,dense_bytes,dense_fits,capacity,replacements,alpha,test_accuracy,test_logloss,unknown_rate,dense_alpha,dense_test_accuracy,dense_test_logloss,sparse_bytes,sparse_capacity,sparse_replacements,sparse_alpha,sparse_test_accuracy,sparse_test_logloss,sparse_unknown_rate,order1_accuracy,order1_logloss,unconditional_accuracy,rare_source_support,rare_source_test_n,rare_source_test_rate,rare_source_prediction,rare_source_accuracy");
    for (unsigned mode = 0; mode < sizeof(names) / sizeof(names[0]); ++mode) {
        unsigned order = mode_order(mode);
        for (unsigned seed = 1; seed <= 20u; ++seed) {
            gen_stream(mode, seed * UINT32_C(7919) + 3u, TRAIN, train, 0u);
            gen_stream(mode, seed * UINT32_C(104729) + 101u, VALID, valid, (mode==11u||mode==12u)?1u:0u);
            gen_stream(mode, seed * UINT32_C(15485863) + 997u, TEST, test, (mode==11u||mode==12u)?1u:0u);
            train_dense(train, TRAIN, order, dense, marginal);
            uint16_t dense1[MAX_CONTEXTS][ALPH]; uint32_t marginal1[ALPH];
            train_dense(train,TRAIN,1u,dense1,marginal1);
            size_t dense_bytes = (size_t)ALPH;
            for (unsigned i = 0; i < order; ++i) dense_bytes *= ALPH;
            dense_bytes *= sizeof(uint16_t); dense_bytes += ALPH * sizeof(uint32_t) + 128u;
            for (unsigned bi = 0; bi < sizeof(budgets) / sizeof(budgets[0]); ++bi) {
                size_t budget = budgets[bi];
                tc_seq_config cfg = { ALPH, (uint8_t)order, 0u, 1u };
                size_t fixed = sizeof(tc_sequence) + sizeof(tc_prediction_counts) + ALPH * sizeof(uint32_t) + 64u;
                size_t entry = sizeof(tc_seq_entry) + (size_t)ALPH * sizeof(uint64_t);
                uint32_t cap = budget > fixed ? (uint32_t)((budget - fixed) / entry) : 0u;
                if (cap == 0u) {
                    for (uint32_t c = 1u; c <= 20u; ++c) { (void)c; }
                    printf("%s,%u,%zu,%u,0,%zu,%u,0,0,NA,NA,NA,NA,NA,NA,NA\n", names[mode], seed, budget, order, dense_bytes, dense_bytes <= budget);
                    continue;
                }
                cfg.capacity = cap;
                size_t arena_bytes; (void)tc_seq_memory_bytes(cfg, &arena_bytes);
                union { uint64_t align; unsigned char bytes[32768]; } arena;
                tc_sequence model; (void)tc_seq_init(&model, &arena, arena_bytes, cfg);
                for (size_t t = 0; t < TRAIN; ++t) {if(train[t]==UINT8_MAX)(void)tc_seq_missing(&model);else (void)tc_seq_observe(&model, train[t]);}
                double best_alpha = 1.0, best_loss = HUGE_VAL;
                for (unsigned ai = 0; ai < sizeof(alphas) / sizeof(alphas[0]); ++ai) {
                    unsigned hits, unknowns; double loss;
                    (void)score_stream(&model, valid, VALID, order, dense, marginal, alphas[ai], 0, &hits, &unknowns, &loss);
                    if (loss < best_loss) { best_loss = loss; best_alpha = alphas[ai]; }
                }
                unsigned hits, unknowns, dense_hits, dense_unknown; double loss;
                double acc = score_stream(&model, test, TEST, order, dense, marginal, best_alpha, 0, &hits, &unknowns, &loss);
                int dense_fits = dense_bytes <= budget;
                double dacc = -1.0, dloss = -1.0;
                double dense_alpha=1.0,dense_best=HUGE_VAL;
                if(dense_fits) {
                    for(unsigned ai=0;ai<sizeof(alphas)/sizeof(alphas[0]);++ai){unsigned dh,du;double dl;
                        (void)score_stream(&model,valid,VALID,order,dense,marginal,alphas[ai],1,&dh,&du,&dl);
                        if(dl<dense_best){dense_best=dl;dense_alpha=alphas[ai];}}
                    dacc=score_stream(&model,test,TEST,order,dense,marginal,dense_alpha,1,&dense_hits,&dense_unknown,&dloss);
                }
                unsigned top = 0u; for (unsigned a = 1u; a < ALPH; ++a) if (marginal[a] > marginal[top]) top = a;
                unsigned uncond_hits = 0u,uncond_total=0u; for (size_t t = order; t < TEST; ++t) {int context_valid=test[t]!=UINT8_MAX;for(unsigned j=0;j<order&&context_valid;j++)context_valid=test[t-order+j]!=UINT8_MAX;if(context_valid){uncond_hits += test[t] == top;uncond_total++;}}
                size_t actual = fixed + (size_t)cap * entry;
                size_t sparse_fixed = sizeof(sparse_model) + ALPH * sizeof(uint32_t) + 64u;
                uint32_t sparse_cap = budget > sparse_fixed ? (uint32_t)((budget - sparse_fixed) / sizeof(sparse_entry)) : 0u;
                if (sparse_cap > MAX_CONTEXTS) sparse_cap = MAX_CONTEXTS;
                union { uint64_t align; unsigned char bytes[32768]; } sparse_arena;
                sparse_model sparse = {(sparse_entry *)(void *)&sparse_arena, sparse_cap, 0u, order};
                memset(&sparse_arena, 0, (size_t)sparse_cap * sizeof(sparse_entry));
                sparse_train(&sparse, train, TRAIN);
                double sparse_alpha = 1.0, sparse_best = HUGE_VAL;
                for (unsigned ai = 0; ai < sizeof(alphas) / sizeof(alphas[0]); ++ai) {
                    unsigned sh, su; double sl;
                    (void)sparse_score(&sparse, valid, VALID, marginal, alphas[ai], &sh, &su, &sl);
                    if (sl < sparse_best) { sparse_best = sl; sparse_alpha = alphas[ai]; }
                }
                unsigned sparse_hits, sparse_unknown; double sparse_loss;
                double sparse_acc = sparse_score(&sparse, test, TEST, marginal, sparse_alpha, &sparse_hits, &sparse_unknown, &sparse_loss);
                double first_alpha=1.0,first_best=HUGE_VAL;
                for(unsigned ai=0;ai<sizeof(alphas)/sizeof(alphas[0]);++ai){unsigned fh,fu;double fl;
                    (void)score_stream(&model,valid,VALID,1u,dense1,marginal1,alphas[ai],1,&fh,&fu,&fl);
                    if(fl<first_best){first_best=fl;first_alpha=alphas[ai];}}
                unsigned first_hits,first_unknown;double first_loss;
                double first_acc=score_stream(&model,test,TEST,1u,dense1,marginal1,first_alpha,1,&first_hits,&first_unknown,&first_loss);
                size_t sparse_bytes = sparse_fixed + (size_t)sparse_cap * sizeof(sparse_entry);
                uint64_t rare_support=0u, rare_n=0u, rare_target=0u, rare_hits=0u; double rare_rate=-1.0, rare_acc=-1.0; unsigned rare_prediction=0u;
                if (mode == 2u) {
                    uint8_t rc[1]={7u}; tc_prediction_counts rq;
                    if (tc_seq_query_context(&model, rc, 1u, &rq) == TC_OK) {
                        rare_support=rq.total; uint64_t maxc=0u;
                        for(unsigned a=0;a<ALPH;++a) if(rq.count[a]>maxc){maxc=rq.count[a];rare_prediction=a;}
                    }
                    for(size_t t=1u;t<TEST;++t) if(test[t-1u]==7u&&test[t]!=UINT8_MAX){++rare_n;rare_target+=(test[t]==1u);rare_hits+=(test[t]==rare_prediction);}
                    if(rare_n!=0u){rare_rate=(double)rare_target/(double)rare_n;rare_acc=(double)rare_hits/(double)rare_n;}
                }
                printf("%s,%u,%zu,%u,%zu,%zu,%u,%u,%u,%.2f,%.6f,%.6f,%.6f,%.2f,%.6f,%.6f,%zu,%u,%u,%.2f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%llu,%llu,%.6f,%u,%.6f\n",
                       names[mode], seed, budget, order, actual, dense_bytes, (unsigned)dense_fits,
                       cap, model.replacements, best_alpha, acc, loss,
                       valid_windows(test,TEST,order)?(double)unknowns/(double)valid_windows(test,TEST,order):0.0,dense_alpha,dacc, dloss,
                       sparse_bytes, sparse_cap, sparse.replacements, sparse_alpha, sparse_acc, sparse_loss,
                       valid_windows(test,TEST,order)?(double)sparse_unknown/(double)valid_windows(test,TEST,order):0.0,
                       first_acc,first_loss,
                       uncond_total?(double)uncond_hits / (double)uncond_total:0.0,
                       (unsigned long long)rare_support,(unsigned long long)rare_n,rare_rate,rare_prediction,rare_acc);
            }
        }
    }
}

enum { DRIFT_SPLIT=TRAIN+VALID, DRIFT_TEST=TEST, DRIFT_TOTAL=TRAIN+VALID+TEST, DRIFT_WINDOW=100 };
static unsigned drift_recovery(const uint8_t*h,unsigned n)
{
    for(unsigned end=3u*DRIFT_WINDOW-1u;end<n;end++){
        int ready=1;
        for(unsigned w=0;w<3u;w++){
            unsigned lo=end-(2u-w)*DRIFT_WINDOW+1u,hi=lo+DRIFT_WINDOW,hits=0u;
            for(unsigned i=lo;i<hi;i++)hits+=h[i]!=0u;
            if(hits<80u){ready=0;break;}
        }
        if(ready)return end+1u;
    }
    return n;
}
static void adaptive_drift_campaign(void)
{
    enum { MODELS=3 };
    uint8_t stream[DRIFT_TOTAL],hit[MODELS][DRIFT_TEST];
    puts("DRIFT,model,workload,seed,model_bytes,recovery_delay_observations,test_accuracy,last_window_accuracy");
    for(unsigned workload=0;workload<2u;workload++)for(unsigned seed=1;seed<=20u;seed++){
        uint32_t r=seed*UINT32_C(2654435761)+UINT32_C(0x7f4a7c15);stream[0]=(uint8_t)(random32(&r)&1u);
        for(unsigned t=1;t<DRIFT_TOTAL;t++){
            uint32_t z=random32(&r),u=(z>>8)%1000u;unsigned self=900u;
            if(workload==0u&&t>=DRIFT_SPLIT)self=100u;
            if(workload==1u&&t>=DRIFT_SPLIT)self=900u-(unsigned)(((uint64_t)(t-DRIFT_SPLIT)*800u)/DRIFT_TEST);
            uint8_t prev=stream[t-1u],next=(uint8_t)(u<self?prev:(uint8_t)(prev^1u));
            if((z&UINT32_C(0x3ff))<51u)next=(uint8_t)((z>>20)&1u);
            stream[t]=next;
        }
        tc_seq_config sc={2u,1u,0u,1u};
        size_t fixed=sizeof(tc_sequence)+sizeof(tc_prediction_counts)+2u*sizeof(uint32_t)+64u;
        size_t entry=sizeof(tc_seq_entry)+2u*sizeof(uint64_t);
        sc.capacity=2048u>fixed?(uint32_t)((2048u-fixed)/entry):1u;
        size_t arena_bytes=0u;(void)tc_seq_memory_bytes(sc,&arena_bytes);
        union{uint64_t align;uint8_t bytes[2048];}arena;tc_sequence model;
        (void)tc_seq_init(&model,&arena,arena_bytes,sc);
        uint32_t dense[2][2]={{0}},decayed[2][2]={{0}};unsigned transitions=0u;
        for(unsigned t=0;t<DRIFT_SPLIT;t++){
            if(t>0u){uint8_t a=stream[t-1u],b=stream[t];dense[a][b]++;if(transitions!=0u&&transitions%128u==0u)for(unsigned i=0;i<2u;i++)for(unsigned j=0;j<2u;j++)decayed[i][j]/=2u;decayed[a][b]++;transitions++;}
            (void)tc_seq_observe(&model,stream[t]);
        }
        for(unsigned i=0;i<DRIFT_TEST;i++){
            unsigned t=DRIFT_SPLIT+i;uint8_t context=stream[t-1u],truth=stream[t];tc_prediction_counts q;
            tc_status status=tc_seq_query(&model,&q);unsigned cp=status==TC_OK&&q.count[1]>q.count[0]?1u:0u;
            unsigned dp=dense[context][1]>dense[context][0]?1u:0u;
            unsigned ap=decayed[context][1]>decayed[context][0]?1u:0u;
            hit[0][i]=(uint8_t)(cp==truth);hit[1][i]=(uint8_t)(dp==truth);hit[2][i]=(uint8_t)(ap==truth);
            (void)tc_seq_observe(&model,truth);
            if(transitions!=0u&&transitions%128u==0u)for(unsigned x=0;x<2u;x++)for(unsigned y=0;y<2u;y++)decayed[x][y]/=2u;
            dense[context][truth]++;decayed[context][truth]++;transitions++;
        }
        const char*models[MODELS]={"bounded_order1_static","dense_exact_order1_static","bounded_order1_decay128"};
        size_t bytes[MODELS]={sizeof model+arena_bytes+64u,sizeof dense+64u,sizeof decayed+sizeof transitions+64u};
        for(unsigned mi=0;mi<MODELS;mi++){
            unsigned hits=0u,last=0u;for(unsigned i=0;i<DRIFT_TEST;i++){hits+=hit[mi][i];if(i>=DRIFT_TEST-500u)last+=hit[mi][i];}
            int delay=workload==0u?(int)drift_recovery(hit[mi],DRIFT_TEST):-1;
            printf("DRIFT,%s,%s,%u,%zu,%d,%.6f,%.6f\n",models[mi],workload==0u?"sudden_transition_flip":"gradual_transition_flip",seed,bytes[mi],delay,(double)hits/(double)DRIFT_TEST,(double)last/500.0);
        }
    }
}
int main(void) { run(); conditional_campaign(); conditional_baselines(); adaptive_drift_campaign(); return 0; }
