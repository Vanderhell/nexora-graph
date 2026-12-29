/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#define _POSIX_C_SOURCE 200809L
#include "temporal_candidates.h"

#include <stdint.h>
#include <stdio.h>
#include <time.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

enum { SAMPLES = 4096, ALPHABET = 8, LAGS = 4 };
static const size_t budgets[] = {2048u,4096u,8192u,16384u,32768u};
static uint64_t values[SAMPLES], replacements[SAMPLES];
static uint32_t rng(uint32_t *s){*s^=*s<<13;*s^=*s>>17;*s^=*s<<5;return *s;}
#if defined(_WIN32)
static LARGE_INTEGER qpc_frequency;
static uint64_t now_ns(void){LARGE_INTEGER t;if(!QueryPerformanceCounter(&t)||qpc_frequency.QuadPart<=0)return 0u;uint64_t f=(uint64_t)qpc_frequency.QuadPart,x=(uint64_t)t.QuadPart;return (x/f)*UINT64_C(1000000000)+((x%f)*UINT64_C(1000000000))/f;}
#else
static uint64_t now_ns(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t)!=0)return 0u;return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
#endif
static void sort(uint64_t*a,unsigned n){for(unsigned i=1;i<n;++i){uint64_t x=a[i];unsigned j=i;while(j&&a[j-1u]>x){a[j]=a[j-1u];--j;}a[j]=x;}}
static void report(const char*name,size_t budget,size_t bytes,uint32_t cap,uint64_t*a,unsigned n)
{
    if(!n){printf("%s,budget=%zu,ram=%zu,capacity=%u,n=0\n",name,budget,bytes,cap);return;}
    sort(a,n);printf("%s,budget=%zu,ram=%zu,capacity=%u,n=%u,ns_p50=%llu,ns_p95=%llu,ns_p99=%llu,ns_max=%llu\n",name,budget,bytes,cap,n,(unsigned long long)a[n/2u],(unsigned long long)a[(n*95u)/100u],(unsigned long long)a[(n*99u)/100u],(unsigned long long)a[n-1u]);
}
static void timer_overhead(void)
{
    for(unsigned i=0;i<SAMPLES;i++){uint64_t a=now_ns(),b=now_ns();values[i]=b>=a?b-a:0u;}
    report("timer_pair_overhead",0u,0u,0u,values,SAMPLES);
}
int main(void)
{
#if defined(_WIN32)
    if(!QueryPerformanceFrequency(&qpc_frequency))return 2;
#endif
    volatile uint64_t sink=0u;puts("candidate,measurement");timer_overhead();
    for(unsigned bi=0;bi<sizeof(budgets)/sizeof(budgets[0]);++bi){
        size_t budget=budgets[bi];tc_seq_config sc={ALPHABET,3u,0u,1u};
        size_t sfixed=sizeof(tc_sequence)+sizeof(tc_prediction_counts)+ALPHABET*sizeof(uint32_t)+64u;
        size_t sentry=sizeof(tc_seq_entry)+ALPHABET*sizeof(uint64_t);
        sc.capacity=budget>sfixed?(uint32_t)((budget-sfixed)/sentry):1u;
        size_t sneed=0u;(void)tc_seq_memory_bytes(sc,&sneed);
        union{uint64_t align;uint8_t bytes[32768];}sa;tc_sequence sm;(void)tc_seq_init(&sm,&sa,sneed,sc);
        uint32_t state=UINT32_C(0x85ebca6b);for(unsigned i=0;i<10000u;++i)(void)tc_seq_observe(&sm,(uint8_t)((rng(&state)>>16)%ALPHABET));
        for(unsigned i=0;i<SAMPLES;i++){uint8_t x=(uint8_t)((rng(&state)>>16)%ALPHABET);uint64_t a=now_ns();tc_status s=tc_seq_observe(&sm,x);uint64_t b=now_ns();values[i]=b>=a?b-a:0u;sink+=(uint64_t)(s==TC_OK);}
        report("sequence_update_single_op",budget,sfixed+sneed,sc.capacity,values,SAMPLES);
        uint8_t context[3]={1u,2u,3u};tc_prediction_counts pr;
        for(unsigned i=0;i<SAMPLES;i++){uint64_t a=now_ns();tc_status s=tc_seq_query_context(&sm,context,3u,&pr);uint64_t b=now_ns();values[i]=b>=a?b-a:0u;sink+=(uint64_t)(s==TC_OK?pr.total:0u);}
        report("sequence_query_single_op",budget,sfixed+sneed,sc.capacity,values,SAMPLES);

        tc_cond_config cc={ALPHABET,LAGS,0u,1u};
        size_t cfixed=sizeof(tc_conditional)+(size_t)LAGS*ALPHABET*2u*sizeof(uint64_t)+(size_t)LAGS*sizeof(uint64_t)+64u;
        cc.capacity=budget>cfixed?(uint32_t)((budget-cfixed)/sizeof(tc_cond_entry)):1u;
        size_t cneed=0u;(void)tc_cond_memory_bytes(cc,&cneed);
        union{uint64_t align;uint8_t bytes[32768];}ca;tc_conditional cm;(void)tc_cond_init(&cm,&ca,cneed,cc);
        state=UINT32_C(0xc2b2ae35);for(unsigned i=0;i<10000u;++i)(void)tc_cond_observe(&cm,(uint8_t)((rng(&state)>>16)%ALPHABET));
        unsigned rn=0u;
        for(unsigned i=0;i<SAMPLES;i++){
            uint8_t x=(uint8_t)((rng(&state)>>16)%ALPHABET);uint32_t before=cm.replacements;uint64_t a=now_ns();tc_status s=tc_cond_observe(&cm,x);uint64_t b=now_ns();values[i]=b>=a?b-a:0u;sink+=(uint64_t)(s==TC_OK);
            if(cm.replacements>before&&rn<SAMPLES)replacements[rn++]=b>=a?b-a:0u;
        }
        size_t cbytes=sizeof(tc_conditional)+cneed+64u;
        report("conditional_update_single_op",budget,cbytes,cc.capacity,values,SAMPLES);
        report("conditional_replacement_single_op",budget,cbytes,cc.capacity,replacements,rn);
        tc_interval interval;uint64_t o,d,total;
        for(unsigned i=0;i<SAMPLES;i++){uint64_t a=now_ns();tc_status s=tc_cond_query(&cm,1u,1u,2u,&interval,&o,&d,&total);uint64_t b=now_ns();values[i]=b>=a?b-a:0u;sink+=(uint64_t)(s==TC_OK?interval.estimate:0u);}
        report("conditional_query_single_op",budget,cbytes,cc.capacity,values,SAMPLES);
    }
    return sink==UINT64_MAX?1:0;
}
