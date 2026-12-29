/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static uint32_t crc32_ref(const uint8_t *p,size_t n) {
    uint32_t c=UINT32_C(0xffffffff);
    for(size_t i=0;i<n;i++) { c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^((c&1)?UINT32_C(0xedb88320):0); }
    return ~c;
}
static void seal(uint8_t *p,size_t n) {
    uint32_t c=crc32_ref(p,n-4);
    for(unsigned i=0;i<4;i++)p[n-4+i]=(uint8_t)(c>>(8*i));
}
static gi_context *new_context(gi_config c,void **raw) {
    size_t n,a;uintptr_t p;gi_context *g;
    assert(gi_memory_requirements(c,&n,&a)==GI_OK);
    *raw=malloc(n+a);assert(*raw);
    p=((uintptr_t)*raw+a-1u)&~((uintptr_t)a-1u);
    assert(gi_init(&g,(void*)p,n,c)==GI_OK);
    assert(gi_begin_epoch(g)==GI_OK);
    return g;
}
static void observe(gi_context *g,const uint8_t *x,size_t n) { for(size_t i=0;i<n;i++)assert(gi_observe(g,x[i])==GI_OK); }
static void unchanged_empty(gi_context *g) {
    gi_stats_data s;assert(gi_stats(g,&s)==GI_OK);assert(s.observations==0&&s.tracked_edges==0&&s.replacements==0);
}
int main(void) {
    gi_config c={1,16,4,1};uint8_t events[]={1,2,2,1};void *ra,*rb;gi_context *a=new_context(c,&ra),*b=new_context(c,&rb);size_t size,w;
    observe(a,events,4);assert(gi_export_size(a,&size)==GI_OK);
    uint8_t *snapshot=malloc(size),*mut=malloc(size);assert(snapshot&&mut);
    assert(gi_export(a,snapshot,size,&w)==GI_OK&&w==size);
    assert(gi_import(b,snapshot,size)==GI_OK);
    uint8_t *roundtrip=malloc(size);assert(roundtrip);assert(gi_export(b,roundtrip,size,&w)==GI_OK&&w==size);assert(memcmp(snapshot,roundtrip,size)==0);
    /* Every truncated prefix is rejected and leaves a previously valid model intact. */
    for(size_t cut=0;cut<size;cut++) {
        assert(gi_import(b,snapshot,cut)==GI_CORRUPT);
        gi_edge e;assert(gi_find_edge(b,1,1,2,&e)==GI_OK&&e.estimated_count==1);
    }
    memcpy(mut,snapshot,size);mut[100]^=0x80;assert(gi_import(b,mut,size)==GI_CORRUPT);
    memcpy(mut,snapshot,size);mut[17]=1;seal(mut,size);assert(gi_import(b,mut,size)==GI_CORRUPT);
    memcpy(mut,snapshot,size);mut[4]=2;seal(mut,size);assert(gi_import(b,mut,size)==GI_INCOMPATIBLE);
    /* Corrupt a denominator while keeping CRC valid. */
    memcpy(mut,snapshot,size);mut[64+256*8+2048*8+2048*8]^=1;seal(mut,size);assert(gi_import(b,mut,size)==GI_CORRUPT);
    /* Duplicate a sorted edge key while keeping CRC valid. */
    memcpy(mut,snapshot,size);{size_t entries=64+8*(256+2048+2048+8)+8;memcpy(mut+entries+20,mut+entries,3);}seal(mut,size);assert(gi_import(b,mut,size)==GI_CORRUPT);
    /* Deterministic serializer mutation fuzzing is built as an opt-in campaign. */
#ifdef GI_SNAPSHOT_LONG_FUZZ
    {uint32_t r=UINT32_C(0x71f00d31);for(unsigned it=0;it<1000000;it++){gi_stats_data before,after;memcpy(mut,snapshot,size);r=r*1664525u+1013904223u;size_t at=(size_t)r%size;r=r*1664525u+1013904223u;mut[at]^=(uint8_t)(1u<<(r&7u));if(it&1u)seal(mut,size);assert(gi_stats(b,&before)==GI_OK);gi_status st=gi_import(b,mut,size);if(st!=GI_OK){assert(gi_stats(b,&after)==GI_OK);assert(memcmp(&before,&after,sizeof(before))==0);gi_edge e;assert(gi_find_edge(b,1,1,2,&e)==GI_OK&&e.estimated_count==1);}else assert(gi_import(b,snapshot,size)==GI_OK);}}
#endif
    { void *emptyraw;gi_context *empty=new_context(c,&emptyraw);unchanged_empty(empty);free(emptyraw); }
    /* Failed config and capacity requests do not alter query buffers or models. */
    { gi_change out;memset(&out,0xA5,sizeof(out));gi_change before=out;size_t written=0;assert(gi_compare_epochs(a,b,1,&out,0,&written)==GI_CAPACITY_ERROR);assert(memcmp(&out,&before,sizeof(out))==0); }
    free(roundtrip);free(mut);free(snapshot);free(ra);free(rb);return 0;
}

