/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
uint64_t dense_pair_count(const uint8_t*,size_t,unsigned,uint8_t,uint8_t);
typedef struct { uint64_t hi,lo; } wide;
static wide wide_mul(uint64_t a,uint64_t b){wide r={0,0};for(unsigned i=0;i<64;i++)if((b>>i)&1u){uint64_t lo=i?(a<<i):a,hi=i?(a>>(64u-i)):0,old=r.lo;r.lo+=lo;r.hi+=hi+(r.lo<old);}return r;}
static int frac_ref(uint64_t a,uint64_t b,uint64_t c,uint64_t d){wide x=wide_mul(a,d),y=wide_mul(c,b);if(x.hi!=y.hi)return x.hi<y.hi?-1:1;if(x.lo!=y.lo)return x.lo<y.lo?-1:1;return 0;}
int main(void){gi_config c={2,128,17,1};size_t bytes,al,w,sz;void*mem;gi_context*g;gi_edge e;gi_score s;uint8_t x[]={1,2,1,2,1,2,1,2};assert(gi_memory_requirements(c,&bytes,&al)==GI_OK);mem=malloc(bytes+al);assert(mem);while((uintptr_t)mem%al)mem=(uint8_t*)mem+1;assert(gi_init(&g,mem,bytes,c)==GI_OK);assert(gi_begin_epoch(g)==GI_OK);for(size_t i=0;i<8;i++)assert(gi_observe(g,x[i])==GI_OK);assert(gi_find_edge(g,1,1,2,&e)==GI_OK&&e.estimated_count==4);assert(dense_pair_count(x,8,1,1,2)==4);assert(gi_get_score(g,&e,&s)==GI_OK&&s.conditional.numerator==4&&s.conditional.denominator==4);assert(gi_top_edges(g,4,&e,1,&w)==GI_CAPACITY_ERROR&&w==4);assert(gi_export_size(g,&sz)==GI_OK);{uint8_t*buf=malloc(sz);size_t wr;gi_config c2=c;size_t b2,a2;void*m2;gi_context*g2;assert(gi_export(g,buf,sz,&wr)==GI_OK&&wr==sz);assert(gi_memory_requirements(c2,&b2,&a2)==GI_OK);m2=malloc(b2+a2);while((uintptr_t)m2%a2)m2=(uint8_t*)m2+1;assert(gi_init(&g2,m2,b2,c2)==GI_OK);assert(gi_import(g2,buf,sz)==GI_OK);assert(gi_find_edge(g2,1,1,2,&e)==GI_OK&&e.estimated_count==4);buf[100]^=1;assert(gi_import(g2,buf,sz)==GI_CORRUPT);free(buf);free(m2);}free(mem);
{uint64_t r=UINT64_C(0x9e3779b97f4a7c15);for(unsigned i=0;i<100000;i++){uint64_t a,b,cc,d;r^=r<<7;r^=r>>9;a=r;r^=r<<8;b=r;r^=r>>11;cc=r;r^=r<<13;d=r;if(i%4==0){a=UINT64_MAX-i;cc=UINT64_MAX-(i*17u);b=UINT64_MAX-(i*3u);d=UINT64_MAX-(i*29u);}if(!b)b=1;if(!d)d=1;assert(gi_fraction_compare(a,b,cc,d)==frac_ref(a,b,cc,d));}}
/* Exhaust every binary stream through length 12 against a separate pair oracle. */
for(unsigned len=0;len<=12;len++){gi_config q={2,128,17,1};size_t qb,qa,mask;void*qm;gi_context*qg;assert(gi_memory_requirements(q,&qb,&qa)==GI_OK);qm=malloc(qb+qa);while((uintptr_t)qm%qa)qm=(uint8_t*)qm+1;assert(gi_init(&qg,qm,qb,q)==GI_OK);for(mask=0;mask<((size_t)1<<len);mask++){uint8_t stream[12];for(size_t t=0;t<len;t++)stream[t]=(uint8_t)((mask>>t)&1u);assert(gi_begin_epoch(qg)==GI_OK);for(size_t t=0;t<len;t++)assert(gi_observe(qg,stream[t])==GI_OK);for(uint8_t d=1;d<=2;d++)for(uint8_t a=0;a<2;a++)for(uint8_t b=0;b<2;b++){uint64_t expected=dense_pair_count(stream,len,d,a,b);gi_status st=gi_find_edge(qg,d,a,b,&e);assert(expected?(st==GI_OK&&e.estimated_count==expected):st==GI_UNKNOWN_EDGE);}}free(qm);}return 0;}
