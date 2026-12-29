/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Isolated, bounded-memory research probes. Not part of the GI-003 API. */
enum { ALPHABET = 8, PAIR_KEYS = 64, TRAIN_N = 30000, VALID_N = 10000, TEST_N = 20000 };
typedef struct { uint32_t pair[PAIR_KEYS], source[ALPHABET], target[ALPHABET], total; } pair_model;
typedef struct { uint32_t first[ALPHABET][ALPHABET], second[ALPHABET][ALPHABET][ALPHABET]; } sequence_model;
typedef struct { uint32_t pair[PAIR_KEYS], source[ALPHABET], target[ALPHABET]; } adaptive_model;
static uint32_t next_rng(uint32_t *s) { *s = *s * UINT32_C(1664525) + UINT32_C(1013904223); return *s; }
static void pair_add(pair_model *m, uint8_t a, uint8_t b) { m->pair[(unsigned)a * ALPHABET + b]++; m->source[a]++; m->target[b]++; m->total++; }
static void decay(adaptive_model *m) { for (unsigned i=0;i<PAIR_KEYS;i++)m->pair[i]/=2u;for(unsigned i=0;i<ALPHABET;i++){m->source[i]/=2u;m->target[i]/=2u;} }
static void adaptive_add(adaptive_model *m,uint8_t a,uint8_t b){unsigned k=(unsigned)a*ALPHABET+b;m->pair[k]++;m->source[a]++;m->target[b]++;}
static uint8_t event(uint32_t *rng,unsigned workload,size_t t,uint8_t p1,uint8_t p2) {
    unsigned z=next_rng(rng),u=(z>>8)%100u;
    if(workload==0)return (uint8_t)((z>>8)%ALPHABET); /* independent symbols */
    if(workload==1){ /* conditional link: rare source 0 strongly predicts target 1 */
        if(u<8u)return 0;
        if(p1==0&&u<80u)return 1;
        if(p1!=0&&u<5u)return 1;
        return (uint8_t)(2u+(z>>8)%6u);
    }
    if(workload==2)return (uint8_t)((p1^p2^((z>>8)%1000u==0u))&1u); /* order-two parity */
    if(workload==3){ /* transition drift, two opposite deterministic links */
        unsigned dest=(t<TRAIN_N+VALID_N)?(p1==0?1u:0u):(p1==0?0u:1u);
        return (uint8_t)(u<5u?1u-dest:dest);
    }
    return (uint8_t)(z%ALPHABET);
}
static void stream_pair(uint32_t seed,unsigned workload,size_t n,pair_model *m,adaptive_model *a,int validation) {
    uint32_t rng=seed;uint8_t p=0,x;memset(m,0,sizeof(*m));if(a)memset(a,0,sizeof(*a));
    for(size_t t=0;t<n;t++){x=event(&rng,workload,t,p,0);if(t){pair_add(m,p,x);if(a){if(t%256u==0)decay(a);adaptive_add(a,p,x);}}p=x;}
    (void)validation;
}
static double conditional(const pair_model *m,unsigned key) {
    unsigned s=key/ALPHABET,d=key%ALPHABET;uint32_t j=m->pair[key],o=m->source[s],i=m->target[d],t=m->total;
    if(!j||!o||!i||!t)return 0.0;
    return ((double)j*(double)t)/((double)o*(double)i);
}
static unsigned target_truth(unsigned workload,unsigned key) { return workload==1&&key==1u; }
static unsigned count_discoveries(const pair_model *m,unsigned workload,unsigned *hits) {
    unsigned n=0;*hits=0;
    for(unsigned k=0;k<PAIR_KEYS;k++)if(m->pair[k]>=20u&&conditional(m,k)>=1.5){n++;*hits+=target_truth(workload,k);}
    return n;
}
static unsigned predict1(const sequence_model *m,uint8_t a) {unsigned best=0;for(unsigned b=1;b<ALPHABET;b++)if(m->first[a][b]>m->first[a][best])best=b;return best;}
static unsigned predict2(const sequence_model *m,uint8_t a,uint8_t b) {unsigned best=0;for(unsigned c=1;c<ALPHABET;c++)if(m->second[a][b][c]>m->second[a][b][best])best=c;return best;}
static void evaluate_seed(unsigned seed) {
    for(unsigned w=0;w<2;w++){
        pair_model train,valid,test;unsigned th,vh,dh;uint32_t s=seed*UINT32_C(7919)+w*UINT32_C(101);
        stream_pair(s,w,TRAIN_N,&train,NULL,0);stream_pair(s^UINT32_C(0x98a21),w,VALID_N,&valid,NULL,1);stream_pair(s^UINT32_C(0xbad51),w,TEST_N,&test,NULL,0);
        unsigned tn=count_discoveries(&train,w,&th),vn=count_discoveries(&valid,w,&vh),dn=count_discoveries(&test,w,&dh);
        printf("conditional,%u,%s,train_discoveries=%u,validation_discoveries=%u,test_discoveries=%u,test_true=%u,test_false=%u,model_bytes=%u\n",seed,w?"rare_link":"iid",tn,vn,dn,dh,dn-dh,(unsigned)sizeof(pair_model));
    }
    {
        sequence_model m;uint32_t rng=seed*UINT32_C(104729);uint8_t x[TRAIN_N+VALID_N+TEST_N];unsigned n1=0,n2=0,den=0;
        x[0]=(uint8_t)(seed&1u);x[1]=(uint8_t)((seed>>1)&1u);
        for(size_t t=2;t<sizeof(x);t++)x[t]=event(&rng,2,t,x[t-1],x[t-2]);
        memset(&m,0,sizeof(m));
        for(size_t t=2;t<TRAIN_N;t++){m.first[x[t-1]][x[t]]++;m.second[x[t-2]][x[t-1]][x[t]]++;}
        for(size_t t=TRAIN_N+VALID_N;t<sizeof(x);t++){n1+=predict1(&m,x[t-1])==x[t];n2+=predict2(&m,x[t-2],x[t-1])==x[t];den++;}
        printf("sequence,%u,parity_order2,test_n=%u,markov1_accuracy=%.4f,markov2_accuracy=%.4f,model_bytes=%u\n",seed,den,(double)n1/den,(double)n2/den,(unsigned)sizeof(m));
    }
    {
        pair_model life;adaptive_model adapt;uint32_t rng=seed*UINT32_C(15485863);uint8_t prev=(uint8_t)(seed&1u);size_t delay_life=SIZE_MAX,delay_adapt=SIZE_MAX;
        memset(&life,0,sizeof(life));memset(&adapt,0,sizeof(adapt));
        for(size_t t=0;t<TRAIN_N+VALID_N+TEST_N;t++){uint8_t cur=event(&rng,3,t,prev,0);if(t){pair_add(&life,prev,cur);if(t%256u==0)decay(&adapt);adaptive_add(&adapt,prev,cur);}if(t>=TRAIN_N+VALID_N&&delay_life==SIZE_MAX&&life.pair[0]>life.pair[1])delay_life=t-(TRAIN_N+VALID_N);if(t>=TRAIN_N+VALID_N&&delay_adapt==SIZE_MAX&&adapt.pair[0]>adapt.pair[1])delay_adapt=t-(TRAIN_N+VALID_N);prev=cur;}
        printf("adaptive,%u,transition_drift,static_detection_delay=%u,decayed_detection_delay=%u,model_bytes=%u\n",seed,delay_life==SIZE_MAX?TEST_N:(unsigned)delay_life,delay_adapt==SIZE_MAX?TEST_N:(unsigned)delay_adapt,(unsigned)sizeof(adaptive_model));
    }
}
int main(void) { for(unsigned seed=1;seed<=10;seed++)evaluate_seed(seed);return 0; }
