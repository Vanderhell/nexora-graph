/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

int main(void){
    static const uint8_t lags[]={1,2,4,8};
    static const uint16_t edges[]={1,16,128,512,2048,8192};
    static const uint32_t epochs[]={2,17,257,4096,65536};
    for(size_t li=0;li<4;li++)for(size_t ei=0;ei<6;ei++)for(size_t ni=0;ni<5;ni++){
        gi_config c={lags[li],edges[ei],epochs[ni],1};size_t bytes,alignment;void*raw;uintptr_t arena;gi_context*g;gi_stats_data stats;gi_epoch_state state;
        assert(gi_memory_requirements(c,&bytes,&alignment)==GI_OK&&bytes>sizeof(void*)&&alignment>0);
        raw=malloc(bytes+alignment);assert(raw);arena=((uintptr_t)raw+alignment-1u)&~((uintptr_t)alignment-1u);
        assert(gi_init(&g,(void*)arena,bytes,c)==GI_OK);assert(gi_begin_epoch(g)==GI_OK);
        uint32_t count=epochs[ni]<17?epochs[ni]:17;
        for(uint32_t i=0;i<count;i++)assert(gi_observe(g,(uint8_t)((i*17u+i/3u)%7u))==GI_OK);
        assert(gi_get_epoch_state(g,&state)==GI_OK);
        assert(state==(count==epochs[ni]?GI_EPOCH_DONE:GI_EPOCH_ACTIVE));
        assert(gi_stats(g,&stats)==GI_OK&&stats.observations==count&&stats.memory_bytes==bytes);
        if(state==GI_EPOCH_DONE){gi_stats_data before=stats;assert(gi_observe(g,255)==GI_EPOCH_COMPLETE);assert(gi_stats(g,&stats)==GI_OK&&stats.observations==before.observations&&stats.tracked_edges==before.tracked_edges);}
        free(raw);
    }
    {size_t bytes=0,alignment=0;gi_config c={0,1,2,1};assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.max_lag=9;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.max_lag=1;c.max_edges=0;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.max_edges=8193;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.max_edges=1;c.epoch_events=1;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.epoch_events=65537;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);c.epoch_events=2;c.min_support=0;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_INVALID_CONFIG);}
    {gi_config c={1,1,2,1};size_t bytes,alignment;void*raw;gi_context*sentinel=(gi_context*)(uintptr_t)0x1234;gi_edge e;assert(gi_memory_requirements(c,&bytes,&alignment)==GI_OK);raw=malloc(bytes+alignment+1);assert(raw);uintptr_t p=((uintptr_t)raw+alignment-1u)&~((uintptr_t)alignment-1u);assert(gi_init(&sentinel,(void*)p,bytes-1,c)==GI_SIZE_ERROR&&sentinel==(gi_context*)(uintptr_t)0x1234);assert(gi_init(&sentinel,(void*)(p+1),bytes,c)==GI_ALIGNMENT_ERROR&&sentinel==(gi_context*)(uintptr_t)0x1234);assert(gi_find_edge(NULL,1,0,0,&e)==GI_INVALID_ARGUMENT);free(raw);}
    return 0;
}
