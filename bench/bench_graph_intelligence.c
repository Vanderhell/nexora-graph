/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "graph_intelligence.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
static uint64_t now_ns(void){LARGE_INTEGER c,f;uint64_t x,q,r;QueryPerformanceCounter(&c);QueryPerformanceFrequency(&f);x=(uint64_t)c.QuadPart;q=x/(uint64_t)f.QuadPart;r=x%(uint64_t)f.QuadPart;return q*UINT64_C(1000000000)+r*UINT64_C(1000000000)/(uint64_t)f.QuadPart;}
#else
static uint64_t now_ns(void){struct timespec t;timespec_get(&t,TIME_UTC);return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;}
#endif
static int cmp_u64(const void*a,const void*b){uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;return x<y?-1:(x>y?1:0);}
static void report(const char*name,uint64_t*v,size_t n){qsort(v,n,sizeof(*v),cmp_u64);printf("%s_ns,p50=%llu,p95=%llu,p99=%llu,max=%llu\n",name,(unsigned long long)v[n/2],(unsigned long long)v[(n*95)/100],(unsigned long long)v[(n*99)/100],(unsigned long long)v[n-1]);}
int main(void){
    gi_config c={8,128,4096,1};size_t bytes,alignment,written,snapshot_bytes;void*raw,*raw2;uintptr_t arena,arena2;gi_context*g,*g2;gi_stats_data stats;uint64_t *latency;uint32_t rng=12345;gi_edge edge,top[32];
    if(gi_memory_requirements(c,&bytes,&alignment)!=GI_OK)return 1;
    raw=malloc(bytes+alignment);raw2=malloc(bytes+alignment);latency=malloc(4096*sizeof(*latency));if(!raw||!raw2||!latency)return 2;
    arena=((uintptr_t)raw+alignment-1u)&~((uintptr_t)alignment-1u);arena2=((uintptr_t)raw2+alignment-1u)&~((uintptr_t)alignment-1u);
    if(gi_init(&g,(void*)arena,bytes,c)!=GI_OK||gi_init(&g2,(void*)arena2,bytes,c)!=GI_OK||gi_begin_epoch(g)!=GI_OK||gi_begin_epoch(g2)!=GI_OK)return 3;
    {uint64_t t0=now_ns();for(size_t i=0;i<1000;i++)(void)now_ns();printf("timer_call_ns=%llu\n",(unsigned long long)((now_ns()-t0)/1000));}
    for(size_t i=0;i<c.epoch_events;i++){rng=rng*1664525u+1013904223u;uint8_t x=(uint8_t)(rng>>24);uint64_t t=now_ns();if(gi_observe(g,x)!=GI_OK)return 4;latency[i]=now_ns()-t;(void)gi_observe(g2,(uint8_t)(255u-x));}
    if(gi_stats(g,&stats)!=GI_OK)return 5;
    printf("arena_bytes=%zu,tracked=%llu,replacements=%llu,pair_total=%llu\n",stats.memory_bytes,(unsigned long long)stats.tracked_edges,(unsigned long long)stats.replacements,(unsigned long long)stats.total_lag_pairs);
    report("observe",latency,c.epoch_events);
    for(size_t i=0;i<4096;i++){uint64_t t=now_ns();(void)gi_find_edge(g,1,(uint8_t)i,(uint8_t)(i+1),&edge);latency[i]=now_ns()-t;}report("find_edge",latency,4096);
    for(size_t i=0;i<256;i++){uint64_t t=now_ns();(void)gi_top_edges(g,32,top,32,&written);latency[i]=now_ns()-t;}report("top_32",latency,256);
    {gi_change changes[32];uint64_t t=now_ns();(void)gi_compare_epochs(g,g2,32,changes,32,&written);printf("compare_32_ns=%llu,status_uncertain=%u\n",(unsigned long long)(now_ns()-t),(unsigned)(written>0&&changes[0].indeterminate));}
    {void*score_raw;uintptr_t score_arena;gi_context*score_ctx;gi_config sc={2,128,4096,1};size_t sb,sa;gi_edge se;gi_score score;if(gi_memory_requirements(sc,&sb,&sa)!=GI_OK)return 16;score_raw=malloc(sb+sa);if(!score_raw)return 11;score_arena=((uintptr_t)score_raw+sa-1u)&~((uintptr_t)sa-1u);if(gi_init(&score_ctx,(void*)score_arena,sb,sc)!=GI_OK||gi_begin_epoch(score_ctx)!=GI_OK)return 12;for(size_t i=0;i<sc.epoch_events;i++)if(gi_observe(score_ctx,0)!=GI_OK)return 13;if(gi_find_edge(score_ctx,1,0,0,&se)!=GI_OK)return 14;for(size_t i=0;i<4096;i++){uint64_t t=now_ns();for(unsigned q=0;q<100;q++)if(gi_get_score(score_ctx,&se,&score)!=GI_OK)return 15;latency[i]=(now_ns()-t)/100u;}report("score_exact_batch100",latency,4096);free(score_raw);}
    if(gi_export_size(g,&snapshot_bytes)!=GI_OK)return 6;
    {uint8_t*buf=malloc(snapshot_bytes);if(!buf)return 7;uint64_t t=now_ns();if(gi_export(g,buf,snapshot_bytes,&written)!=GI_OK)return 8;printf("export_ns=%llu,snapshot_bytes=%zu\n",(unsigned long long)(now_ns()-t),written);t=now_ns();if(gi_import(g2,buf,written)!=GI_OK)return 9;printf("import_ns=%llu\n",(unsigned long long)(now_ns()-t));free(buf);}
    {uint64_t t=now_ns();if(gi_begin_epoch(g)!=GI_OK)return 10;printf("epoch_reset_ns=%llu\n",(unsigned long long)(now_ns()-t));}
    {gi_config rc={8,128,4096,1};size_t rb,ra,used=0;void*rr;uintptr_t rrp;gi_context*rg;gi_stats_data before,after;uint32_t rrng=UINT32_C(0xa5713d29);if(gi_memory_requirements(rc,&rb,&ra)!=GI_OK)return 17;rr=malloc(rb+ra);if(!rr)return 18;rrp=((uintptr_t)rr+ra-1u)&~((uintptr_t)ra-1u);if(gi_init(&rg,(void*)rrp,rb,rc)!=GI_OK||gi_begin_epoch(rg)!=GI_OK)return 19;for(size_t i=0;i<rc.epoch_events;i++){rrng=rrng*1664525u+1013904223u;uint8_t x=(uint8_t)(rrng>>24);if(gi_stats(rg,&before)!=GI_OK)return 20;uint64_t t=now_ns();if(gi_observe(rg,x)!=GI_OK)return 21;uint64_t dt=now_ns()-t;if(gi_stats(rg,&after)!=GI_OK)return 22;if(after.replacements>before.replacements)latency[used++]=dt;}if(used)report("replacement_observe",latency,used);printf("replacement_samples=%zu\n",used);free(rr);}
    free(latency);free(raw);free(raw2);return 0;
}


