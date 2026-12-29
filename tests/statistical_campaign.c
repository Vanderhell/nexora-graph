/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "graph_intelligence.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 2048u
#define KEYS (2u*65536u)
#define TOP 20u
typedef struct { uint32_t key,count,error; } ss_item;
typedef struct { ss_item *items; uint32_t *heap,*pos,*map; size_t cap,heap_n,map_n,allocated; } ss_model;
static uint32_t rng_next(uint32_t *s){*s=*s*1664525u+1013904223u;return *s;}
static uint32_t enc(unsigned d,unsigned a,unsigned b){return (d<<16)|(a<<8)|b;}
static uint32_t hash32(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
static int ss_less(const ss_model*m,uint32_t a,uint32_t b){const ss_item*x=&m->items[a],*y=&m->items[b];return x->count<y->count||(x->count==y->count&&x->key<y->key);}
static void heap_swap(ss_model*m,size_t a,size_t b){uint32_t x=m->heap[a];m->heap[a]=m->heap[b];m->heap[b]=x;m->pos[m->heap[a]]=(uint32_t)a;m->pos[m->heap[b]]=(uint32_t)b;}
static void down(ss_model*m,size_t p){for(;;){size_t l=2*p+1,r=l+1,b=p;if(l<m->heap_n&&ss_less(m,m->heap[l],m->heap[b]))b=l;if(r<m->heap_n&&ss_less(m,m->heap[r],m->heap[b]))b=r;if(b==p)break;heap_swap(m,p,b);p=b;}}
static void up(ss_model*m,size_t p){while(p){size_t q=(p-1)/2;if(!ss_less(m,m->heap[p],m->heap[q]))break;heap_swap(m,p,q);p=q;}}
static size_t map_find(ss_model*m,uint32_t key,int insert){size_t mask=m->map_n-1,p=hash32(key)&mask,first_tomb=SIZE_MAX;for(;;){uint32_t v=m->map[p];if(v==0)return insert?(first_tomb==SIZE_MAX?p:first_tomb):SIZE_MAX;if(v==UINT32_MAX){if(first_tomb==SIZE_MAX)first_tomb=p;}else if(m->items[v-1].key==key)return p;p=(p+1)&mask;}}
static void ss_add(ss_model*m,uint32_t key){size_t p=map_find(m,key,0),ix;if(p!=SIZE_MAX){ix=m->map[p]-1;m->items[ix].count++;down(m,m->pos[ix]);return;}p=map_find(m,key,1);if(m->heap_n<m->cap){ix=m->heap_n++;m->items[ix].key=key;m->items[ix].count=1;m->items[ix].error=0;m->map[p]=(uint32_t)(ix+1);m->heap[ix]=(uint32_t)ix;m->pos[ix]=(uint32_t)ix;up(m,ix);}else{uint32_t old=m->heap[0];size_t op=map_find(m,m->items[old].key,0);m->map[op]=UINT32_MAX;m->items[old].error=m->items[old].count;m->items[old].count++;m->items[old].key=key;m->map[p]=old+1;down(m,0);}}
static size_t ss_init(ss_model*m,size_t budget){size_t cap=0,map_n=1,need=0;for(size_t next=1;next<=budget/sizeof(ss_item);next++){size_t mn=1;while(mn<next*2u)mn*=2u;size_t bytes=sizeof(*m)+next*(sizeof(ss_item)+2u*sizeof(uint32_t))+mn*sizeof(uint32_t);if(bytes>budget)break;cap=next;map_n=mn;need=bytes;}if(!cap)return 0;m->cap=cap;m->map_n=map_n;m->allocated=need;m->items=calloc(m->cap,sizeof(*m->items));m->heap=calloc(m->cap,sizeof(*m->heap));m->pos=calloc(m->cap,sizeof(*m->pos));m->map=calloc(m->map_n,sizeof(*m->map));m->heap_n=0;return m->items&&m->heap&&m->pos&&m->map;}
static void ss_free(ss_model*m){free(m->items);free(m->heap);free(m->pos);free(m->map);}
static uint32_t cms_hash(uint32_t key,unsigned row){return hash32(key^(0x9e3779b9u*(row+1u)));}
static void event_stream(unsigned mode,unsigned noise,uint32_t seed,uint8_t*x){uint32_t r=seed;unsigned i;for(i=0;i<N;i++){unsigned z=rng_next(&r);switch(mode){case 0:x[i]=(uint8_t)(z%16);break;case 1:x[i]=(uint8_t)(i?((x[i-1]+1u)%4u):z%4u);if(i&&(z%100u)>=90u)x[i]=(uint8_t)(z%4u);break;case 2:x[i]=(uint8_t)(i>=2&&z%100u<90u?x[i-2]:z%4u);break;case 3:x[i]=(uint8_t)(i%4u);if(z%100u<5u)x[i]=(uint8_t)(z%4u);break;case 4:x[i]=(uint8_t)(z%4u);break;case 5:x[i]=(uint8_t)(z%64u);if(i%127u==0)x[i]=60;else if(i%127u==1)x[i]=61;break;case 6:x[i]=(uint8_t)(z%256u);break;case 7:x[i]=(uint8_t)(i?x[i-1]:z%4u);if(i&&(z%100u)<noise)x[i]=(uint8_t)(z%4u);break;case 8:x[i]=(uint8_t)(4u+z%4u);break;default:x[i]=(uint8_t)(z%16u);break;}}}
static void cms_update(uint32_t*cms,size_t width,uint32_t key){for(unsigned r=0;r<4;r++){size_t ix=(size_t)r*width+cms_hash(key,r)%width;if(cms[ix]!=UINT32_MAX)cms[ix]++;}}
static uint32_t cms_query(const uint32_t*cms,size_t width,uint32_t key){uint32_t v=UINT32_MAX;for(unsigned r=0;r<4;r++){uint32_t x=cms[(size_t)r*width+cms_hash(key,r)%width];if(x<v)v=x;}return v;}
static int result_before(uint64_t ca,uint32_t ka,uint64_t cb,uint32_t kb){return ca>cb||(ca==cb&&ka<kb);}
static int is_true_relation(unsigned ds,uint32_t key){unsigned d=key>>16,a=(key>>8)&255u,b=key&255u;if(ds==1||ds==3)return d==1&&a<4&&b==(a+1u)%4u;if(ds==2)return d==2&&a<4&&a==b;if(ds==5)return d==1&&a==60&&b==61;if(ds>=7)return d==1&&a<4&&a==b;return 0;}
int main(void){
    static const char*names[]={"iid","lag1","lag2","periodic","switch","rare","saturation","noise01","noise05","noise20","noise40"};
    static const unsigned modes[]={0,1,2,3,4,5,6,7,7,7,7};
    static const unsigned noises[]={0,0,0,0,0,0,0,1,5,20,40};
    double metrics[11][10][13]={{{0}}};size_t ram_metrics[11][10][3]={{{0}}};
    for(unsigned seed=1;seed<=10;seed++)for(unsigned ds=0;ds<11;ds++){
        gi_config cfg={2,128,N,4};size_t bytes,alignment,written;void*raw;uintptr_t arena;gi_context*g;
        uint8_t *x=malloc(N);uint32_t*dense=calloc(KEYS,sizeof(uint32_t));size_t budget,width;uint32_t*cms;ss_model ss;
        gi_edge top[TOP];uint32_t exact_key[TOP];uint64_t exact_count[TOP];size_t exact_n=0,got=0,hit=0,false_alerts=0,true_hits=0,true_n=0;uint64_t gi_width=0;
        assert(x&&dense);event_stream(modes[ds],noises[ds],seed*7919u+ds*101u,x);
        assert(gi_memory_requirements(cfg,&bytes,&alignment)==GI_OK);budget=bytes;
        raw=malloc(bytes+alignment);assert(raw);arena=((uintptr_t)raw+alignment-1u)&~((uintptr_t)alignment-1u);
        assert(gi_init(&g,(void*)arena,bytes,cfg)==GI_OK&&gi_begin_epoch(g)==GI_OK);
        width=(budget/sizeof(uint32_t))/4u;if(!width)width=1;cms=calloc(width*4u,sizeof(uint32_t));assert(cms);
        assert(ss_init(&ss,budget));ram_metrics[ds][seed-1][0]=budget;ram_metrics[ds][seed-1][1]=width*4u*sizeof(uint32_t);ram_metrics[ds][seed-1][2]=ss.allocated;
        for(size_t i=0;i<N;i++){
            for(unsigned d=1;d<=2&&d<=i;d++){
                uint32_t key=enc(d,x[i-d],x[i]);dense[(size_t)(d-1)*65536u+(size_t)x[i-d]*256u+x[i]]++;
                cms_update(cms,width,key);ss_add(&ss,key);
            }
            assert(gi_observe(g,x[i])==GI_OK);
        }
        /* Independent exact dense top-20, with support >= 8. */
        for(size_t z=0;z<KEYS;z++){uint32_t count=dense[z],key=(uint32_t)((((z/65536u)+1u)<<16)|(z%65536u));if(count<8)continue;size_t pos=exact_n;if(pos<TOP)exact_n++;else if(!result_before(count,key,exact_count[TOP-1],exact_key[TOP-1]))continue;else pos=TOP-1;while(pos&&result_before(count,key,exact_count[pos-1],exact_key[pos-1])){if(pos<TOP){exact_count[pos]=exact_count[pos-1];exact_key[pos]=exact_key[pos-1];}pos--;}exact_count[pos]=count;exact_key[pos]=key;}
        assert(gi_top_edges(g,TOP,top,TOP,&written)==GI_OK);got=written;
        for(size_t j=0;j<got;j++){uint32_t key=enc(top[j].lag,top[j].source,top[j].target);for(size_t q=0;q<exact_n;q++)if(exact_key[q]==key)hit++;}
        for(size_t j=0;j<got;j++){uint32_t key=enc(top[j].lag,top[j].source,top[j].target);size_t ix=(size_t)(top[j].lag-1u)*65536u+(size_t)top[j].source*256u+top[j].target;assert(top[j].lower_count<=dense[ix]&&dense[ix]<=top[j].upper_count);gi_width+=top[j].upper_count-top[j].lower_count;if(is_true_relation(ds,key))true_hits++;else false_alerts++;}metrics[ds][seed-1][11]=got?(double)gi_width/(double)got:0;
        if(ds==1||ds==2||ds==3||ds>=7)true_n=4;else if(ds==5)true_n=1;
        /* Count-Min candidate ranking over all supported pairs, same byte budget. */
        {size_t cms_hit=0,cms_got=0,cms_false=0;uint32_t keys[TOP],vals[TOP];for(size_t z=0;z<KEYS;z++){uint32_t k=(uint32_t)((((z/65536u)+1u)<<16)|(z%65536u));uint32_t v=cms_query(cms,width,k);assert(v>=dense[z]);if(v<8)continue;size_t pos=cms_got;if(pos<TOP)cms_got++;else if(!result_before(v,k,vals[TOP-1],keys[TOP-1]))continue;else pos=TOP-1;while(pos&&result_before(v,k,vals[pos-1],keys[pos-1])){if(pos<TOP){vals[pos]=vals[pos-1];keys[pos]=keys[pos-1];}pos--;}vals[pos]=v;keys[pos]=k;}for(size_t j=0;j<cms_got;j++){int exact=0;for(size_t q=0;q<exact_n;q++)if(keys[j]==exact_key[q])exact=1;if(exact)cms_hit++;if(!is_true_relation(ds,keys[j]))cms_false++;}metrics[ds][seed-1][2]=cms_got?(double)cms_hit/(double)cms_got:0;metrics[ds][seed-1][3]=exact_n?(double)(double)cms_hit/(double)exact_n:0;metrics[ds][seed-1][9]=(double)cms_false;}
        /* Independent heap-based Space-Saving baseline at a RAM-matched budget. */
        {uint32_t sk[TOP],sl[TOP],su[TOP];size_t sn=0,sh=0,sfalse=0;for(size_t pos=0;pos<ss.heap_n;pos++){ss_item *it=&ss.items[pos];uint32_t lower=it->count-it->error;if(lower<8)continue;size_t at=sn;if(at<TOP)sn++;else if(lower<sl[TOP-1]||(lower==sl[TOP-1]&&(it->count<su[TOP-1]||(it->count==su[TOP-1]&&it->key>sk[TOP-1]))))continue;else at=TOP-1;while(at&&(lower>sl[at-1]||(lower==sl[at-1]&&(it->count>su[at-1]||(it->count==su[at-1]&&it->key<sk[at-1]))))){if(at<TOP){sl[at]=sl[at-1];su[at]=su[at-1];sk[at]=sk[at-1];}at--;}sl[at]=lower;su[at]=it->count;sk[at]=it->key;}for(size_t j=0;j<sn;j++){uint32_t key=sk[j];size_t ix=(size_t)(((key>>16)-1u))*65536u+(key&65535u);assert(sl[j]<=dense[ix]&&dense[ix]<=su[j]);for(size_t q=0;q<exact_n;q++)if(key==exact_key[q])sh++;if(!is_true_relation(ds,key))sfalse++;}metrics[ds][seed-1][4]=sn?(double)sh/(double)sn:0;metrics[ds][seed-1][5]=exact_n?(double)sh/(double)exact_n:0;metrics[ds][seed-1][10]=(double)sfalse;}
        metrics[ds][seed-1][0]=got?(double)hit/(double)got:0;
        metrics[ds][seed-1][1]=exact_n?(double)hit/(double)exact_n:0;
        metrics[ds][seed-1][6]=(double)false_alerts;
        metrics[ds][seed-1][7]=true_n?(double)true_hits/(double)true_n:0;
        /* Compare a deliberately shifted second epoch to count uncertainty honestly. */
        {void *other_raw;uintptr_t other_arena;gi_context *other;uint8_t y[N];gi_change changes[256];size_t cw=0;gi_config cc=cfg;size_t cb,ca;unsigned other_mode=ds==4?8u:(ds==0?4u:0u);event_stream(other_mode,noises[ds],seed*1777u+ds,y);assert(gi_memory_requirements(cc,&cb,&ca)==GI_OK);other_raw=malloc(cb+ca);assert(other_raw);other_arena=((uintptr_t)other_raw+ca-1u)&~((uintptr_t)ca-1u);assert(gi_init(&other,(void*)other_arena,cb,cc)==GI_OK&&gi_begin_epoch(other)==GI_OK);for(size_t z=0;z<N;z++)assert(gi_observe(other,y[z])==GI_OK);gi_status cs=gi_compare_epochs(g,other,256,changes,256,&cw);if(cs==GI_INDETERMINATE)for(size_t z=0;z<cw;z++)metrics[ds][seed-1][8]+=changes[z].indeterminate;free(other_raw);}
        free(raw);free(x);free(dense);free(cms);ss_free(&ss);
    }
    puts("scenario,seed,GI_precision,GI_recall,CMS_precision,CMS_recall,SS_precision,SS_recall,GI_false_alerts,GI_true_recall,indeterminate_rows,CMS_false_alerts,SS_false_alerts,GI_RAM_bytes,CMS_RAM_bytes,SS_RAM_bytes,GI_mean_bound_width");
    for(unsigned d=0;d<11;d++)for(unsigned s=0;s<10;s++)printf("%s,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.0f,%.4f,%.0f,%.0f,%.0f,%zu,%zu,%zu,%.3f\n",names[d],s+1,metrics[d][s][0],metrics[d][s][1],metrics[d][s][2],metrics[d][s][3],metrics[d][s][4],metrics[d][s][5],metrics[d][s][6],metrics[d][s][7],metrics[d][s][8],metrics[d][s][9],metrics[d][s][10],ram_metrics[d][s][0],ram_metrics[d][s][1],ram_metrics[d][s][2],metrics[d][s][11]);
    return 0;
}


