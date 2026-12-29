/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint64_t dense_pair_count(const uint8_t *,size_t,unsigned,uint8_t,uint8_t);

static gi_context *make_epoch(gi_config c,const uint8_t *x,size_t n,void **raw) {
    size_t bytes,alignment;
    gi_context *g;
    uintptr_t p;
    assert(gi_memory_requirements(c,&bytes,&alignment)==GI_OK);
    *raw=malloc(bytes+alignment);
    assert(*raw!=NULL);
    p=((uintptr_t)*raw+alignment-1u)&~((uintptr_t)alignment-1u);
    assert(gi_init(&g,(void*)p,bytes,c)==GI_OK);
    assert(gi_begin_epoch(g)==GI_OK);
    for(size_t i=0;i<n;i++) assert(gi_observe(g,x[i])==GI_OK);
    return g;
}

static int change_before(const gi_change *a,const gi_change *b) {
    if(a->indeterminate!=b->indeterminate)return a->indeterminate<b->indeterminate;
    if(!a->indeterminate){int c=gi_fraction_compare(a->delta_numerator,a->delta_denominator,b->delta_numerator,b->delta_denominator);if(c)return c>0;}
    if(a->edge.lag!=b->edge.lag)return a->edge.lag<b->edge.lag;
    if(a->edge.source!=b->edge.source)return a->edge.source<b->edge.source;
    return a->edge.target<b->edge.target;
}

static void compare_against_dense(void) {
    static const unsigned lags[]={1,2,4,8};
    static const unsigned caps[]={1,16,128,512,2048,8192};
    for(size_t li=0;li<4;li++)for(size_t ci=0;ci<6;ci++)for(uint32_t seed=1;seed<=8;seed++){
        gi_config c={(uint8_t)lags[li],(uint16_t)caps[ci],17,1};uint8_t x[17],y[17];
        uint32_t rng=seed*7919u+(uint32_t)li*101u+(uint32_t)ci*17u;
        void *rx,*ry;gi_context *a,*b;gi_edge *ea,*eb;gi_change changes[272];size_t na=0,nb=0,n=0;
        uint32_t (*dx)[256][256]=calloc(8,sizeof(*dx)),(*dy)[256][256]=calloc(8,sizeof(*dy));int unknown=0;gi_status st;
        assert(dx&&dy);
        for(size_t i=0;i<17;i++){rng=rng*1664525u+1013904223u;x[i]=(uint8_t)(rng>>27);rng=rng*1664525u+1013904223u;y[i]=(uint8_t)(rng>>27);}
        ea=(gi_edge*)malloc((size_t)c.max_edges*sizeof(*ea));eb=(gi_edge*)malloc((size_t)c.max_edges*sizeof(*eb));assert(ea&&eb);a=make_epoch(c,x,17,&rx);b=make_epoch(c,y,17,&ry);
        for(size_t i=0;i<17;i++)for(unsigned d=1;d<=c.max_lag&&d<=i;d++){dx[d-1][x[i-d]][x[i]]++;dy[d-1][y[i-d]][y[i]]++;}
        assert(gi_top_edges(a,c.max_edges,ea,c.max_edges,&na)==GI_OK);
        assert(gi_top_edges(b,c.max_edges,eb,c.max_edges,&nb)==GI_OK);
        st=gi_compare_epochs(a,b,272,changes,272,&n);
        for(size_t i=0;i<n;i++){
            const gi_change *z=&changes[i];uint64_t pc=0,cc=0,tp=17u-z->edge.lag,tc=tp;int founda=0,foundb=0;
            for(size_t q=0;q<na;q++)if(ea[q].lag==z->edge.lag&&ea[q].source==z->edge.source&&ea[q].target==z->edge.target){pc=dx[z->edge.lag-1][z->edge.source][z->edge.target];founda=1;}
            for(size_t q=0;q<nb;q++)if(eb[q].lag==z->edge.lag&&eb[q].source==z->edge.source&&eb[q].target==z->edge.target){cc=dy[z->edge.lag-1][z->edge.source][z->edge.target];foundb=1;}
            {uint64_t lo=pc*tc>cc*tp?pc*tc-cc*tp:cc*tp-pc*tc;uint64_t estlo=z->previous_estimated_count*tc>z->edge.estimated_count*tp?z->previous_estimated_count*tc-z->edge.estimated_count*tp:z->edge.estimated_count*tp-z->previous_estimated_count*tc;
             assert(z->delta_denominator==tp*tc);
             if(z->indeterminate){unknown=1;assert((!founda&&na==c.max_edges)||(!foundb&&nb==c.max_edges));}
             else {assert(z->delta_lower_numerator<=lo&&lo<=z->delta_upper_numerator);assert(z->delta_numerator==estlo);assert(z->exact==((z->previous_error==0)&&(z->edge.error==0)));}
            }
            if(i)assert(!change_before(z,&changes[i-1]));
        }
        assert((st==GI_INDETERMINATE)==unknown);
        free(dx);free(dy);free(ea);free(eb);free(rx);free(ry);
    }
}

int main(void) {
    compare_against_dense();
    {
        gi_config c={1,32,4,1};
        uint8_t p[]={1,1,1,1},q[]={1,2,2,2};
        void *rp,*rq;gi_context *a=make_epoch(c,p,4,&rp),*b=make_epoch(c,q,4,&rq);
        gi_change changes[8];size_t written=0;
        assert(gi_compare_epochs(a,b,8,changes,8,&written)==GI_OK);
        assert(written==3);
        assert(changes[0].edge.source==1&&changes[0].edge.target==1);
        assert(changes[0].delta_numerator==9&&changes[0].delta_denominator==9);
        assert(changes[1].edge.source==2&&changes[1].edge.target==2);
        assert(changes[1].delta_numerator==6&&changes[1].delta_denominator==9);
        assert(changes[2].edge.source==1&&changes[2].edge.target==2);
        assert(changes[2].delta_numerator==3&&changes[2].delta_denominator==9);
        assert(changes[0].exact&&changes[0].delta_lower_numerator==9&&changes[0].delta_upper_numerator==9);
        assert(dense_pair_count(p,4,1,1,1)==3);
        assert(dense_pair_count(q,4,1,2,2)==2);
        { gi_change untouched;memset(&untouched,0x5a,sizeof(untouched));gi_change before=untouched;
          assert(gi_compare_epochs(a,b,2,&untouched,1,&written)==GI_CAPACITY_ERROR);
          assert(memcmp(&untouched,&before,sizeof(before))==0&&written==2); }
        assert(gi_compare_epochs(a,b,2,changes,2,&written)==GI_OK&&written==2);
        assert(changes[0].edge.source==1&&changes[0].edge.target==1);
        assert(changes[1].edge.source==2&&changes[1].edge.target==2);
        free(rp);free(rq);
    }
    {
        gi_config c={1,1,4,1};
        uint8_t x[]={1,2,1,2};void *r1,*r2;
        gi_context *a=make_epoch(c,x,4,&r1),*b=make_epoch(c,x,4,&r2);
        gi_change change;size_t written=0;
        assert(gi_compare_epochs(a,b,1,&change,1,&written)==GI_OK&&written==1);
        assert(change.edge.source==1&&change.edge.target==2);
        assert(!change.exact&&change.previous_error==2&&change.edge.error==2);
        assert(change.previous_estimated_count==3&&change.edge.estimated_count==3);
        assert(change.delta_numerator==0&&change.delta_lower_numerator==0);
        assert(change.delta_upper_numerator==6&&change.delta_denominator==9);
        free(r1);free(r2);
    }
    {
        gi_config c={1,2,4,1};uint8_t tie[]={1,2,3,4};void *raw;gi_context *g=make_epoch(c,tie,4,&raw);gi_edge e;
        assert(gi_find_edge(g,1,1,2,&e)==GI_UNKNOWN_EDGE);
        assert(gi_find_edge(g,1,2,3,&e)==GI_OK&&e.estimated_count==1&&e.error==0);
        assert(gi_find_edge(g,1,3,4,&e)==GI_OK&&e.estimated_count==2&&e.error==1);
        free(raw);
    }
    {
        gi_config c={1,1,4,1};
        uint8_t p[]={1,2,1,2},q[]={2,1,2,1};void *r1,*r2;
        gi_context *a=make_epoch(c,p,4,&r1),*b=make_epoch(c,q,4,&r2);
        gi_change changes[2];size_t written=0;
        assert(gi_compare_epochs(a,b,2,changes,2,&written)==GI_INDETERMINATE);
        assert(written==2);
        assert(changes[0].indeterminate&&changes[1].indeterminate);
        free(r1);free(r2);
    }
    return 0;
}

