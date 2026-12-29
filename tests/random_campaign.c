/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>

int main(void) {
    for(uint32_t seed=1;seed<=10;seed++) {
        gi_config c={4,16,65536,1};size_t bytes,alignment,i,epoch_n=0,written;
        void *raw;uintptr_t arena;gi_context *g;uint32_t rng=seed;
        uint32_t *dense=(uint32_t*)calloc(4u*65536u,sizeof(uint32_t));
        uint8_t history[8]={0};size_t hp=0,hn=0;
        assert(dense!=NULL);
        assert(gi_memory_requirements(c,&bytes,&alignment)==GI_OK);
        raw=malloc(bytes+alignment);assert(raw!=NULL);
        arena=((uintptr_t)raw+alignment-1u)&~((uintptr_t)alignment-1u);
        assert(gi_init(&g,(void*)arena,bytes,c)==GI_OK);
        assert(gi_begin_epoch(g)==GI_OK);
        for(i=0;i<100000;i++) {
            uint8_t event;
            if(epoch_n==c.epoch_events) {
                gi_edge ranked[16];gi_stats_data stats;
                assert(gi_top_edges(g,16,ranked,16,&written)==GI_OK);
                for(size_t j=0;j<written;j++) {
                    size_t ix=(size_t)(ranked[j].lag-1u)*65536u+(size_t)ranked[j].source*256u+ranked[j].target;
                    assert(ranked[j].lower_count<=dense[ix]);
                    assert(dense[ix]<=ranked[j].upper_count);
                }
                assert(gi_stats(g,&stats)==GI_OK&&stats.replacements>0);
                assert(gi_begin_epoch(g)==GI_OK);
                memset(dense,0,4u*65536u*sizeof(uint32_t));
                memset(history,0,sizeof(history));hp=hn=epoch_n=0;
            }
            rng=rng*1664525u+1013904223u;event=(uint8_t)(rng>>24);
            for(unsigned d=1;d<=4&&d<=epoch_n;d++) {
                uint8_t src=history[(hp+8u-d)%8u];
                dense[(size_t)(d-1u)*65536u+(size_t)src*256u+event]++;
            }
            assert(gi_observe(g,event)==GI_OK);
            history[hp]=event;hp=(hp+1u)%8u;if(hn<8)hn++;
            epoch_n++;
        }
        if(epoch_n==c.epoch_events) {
            gi_edge ranked[16];assert(gi_top_edges(g,16,ranked,16,&written)==GI_OK);
            for(size_t j=0;j<written;j++) {
                size_t ix=(size_t)(ranked[j].lag-1u)*65536u+(size_t)ranked[j].source*256u+ranked[j].target;
                assert(ranked[j].lower_count<=dense[ix]&&dense[ix]<=ranked[j].upper_count);
            }
        }
        free(raw);free(dense);
    }
    return 0;
}
