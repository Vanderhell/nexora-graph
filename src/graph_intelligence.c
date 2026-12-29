/* SPDX-License-Identifier: LicenseRef-NEXORA-Evaluation-1.0 */
#include "graph_intelligence.h"
#include <string.h>
#include <stddef.h>
#include <limits.h>

typedef struct { uint8_t lag, source, target, used; uint64_t count, error; } slot;
struct gi_context {
    uint32_t magic; gi_config cfg; uint32_t n; uint64_t epoch, replacements, pair_total;
    uint8_t complete; uint8_t hist[8]; uint8_t hist_n, hist_pos;
    uint64_t *freq, *out, *in, *totals; slot *edges; size_t arena_size;
};
#define GI_MAGIC UINT32_C(0x47493331)
#define ALIGN_UP(n,a) (((n)+(a)-1u)&~((a)-1u))
static int valid(gi_config c){ return c.max_lag>=1&&c.max_lag<=8&&c.max_edges>=1&&c.max_edges<=8192&&c.epoch_events>=2&&c.epoch_events<=65536&&c.min_support>=1; }
static int same_config(gi_config a,gi_config b){return a.max_lag==b.max_lag&&a.max_edges==b.max_edges&&a.epoch_events==b.epoch_events&&a.min_support==b.min_support;}
static int add_size(size_t *x,size_t n){ if(n>SIZE_MAX-*x)return 0;*x+=n;return 1; }
static size_t calc(gi_config c){ size_t z=ALIGN_UP(sizeof(gi_context),_Alignof(uint64_t)); if(!add_size(&z,256*sizeof(uint64_t))||!add_size(&z,8*256*sizeof(uint64_t)*2)||!add_size(&z,8*sizeof(uint64_t)))return 0; z=ALIGN_UP(z,_Alignof(slot)); if(!add_size(&z,(size_t)c.max_edges*sizeof(slot)))return 0; return z; }
gi_status gi_memory_requirements(gi_config c,size_t *b,size_t *a){ if(!b||!a)return GI_INVALID_ARGUMENT;if(!valid(c))return GI_INVALID_CONFIG;*b=calc(c);*a=_Alignof(gi_context)>_Alignof(uint64_t)?_Alignof(gi_context):_Alignof(uint64_t);return *b?GI_OK:GI_OVERFLOW; }
static void bind(gi_context *g){ uintptr_t p=(uintptr_t)g+ALIGN_UP(sizeof(*g),_Alignof(uint64_t));g->freq=(uint64_t*)p;p+=256*sizeof(uint64_t);g->out=(uint64_t*)p;p+=8*256*sizeof(uint64_t);g->in=(uint64_t*)p;p+=8*256*sizeof(uint64_t);g->totals=(uint64_t*)p;p+=8*sizeof(uint64_t);p=ALIGN_UP(p,_Alignof(slot));g->edges=(slot*)p; }
gi_status gi_init(gi_context **ctx,void *arena,size_t bytes,gi_config c){ size_t need,al;gi_status s;if(!ctx||!arena)return GI_INVALID_ARGUMENT;s=gi_memory_requirements(c,&need,&al);if(s)return s;if(bytes<need)return GI_SIZE_ERROR;if((uintptr_t)arena%al)return GI_ALIGNMENT_ERROR;memset(arena,0,need);gi_context*g=(gi_context*)arena;g->magic=GI_MAGIC;g->cfg=c;g->arena_size=need;bind(g);*ctx=g;return GI_OK; }
static int good(const gi_context*g){return g&&g->magic==GI_MAGIC;}
gi_status gi_begin_epoch(gi_context*g){if(!good(g))return GI_INVALID_ARGUMENT;if(g->epoch==UINT64_MAX)return GI_OVERFLOW;g->epoch++;g->n=0;g->complete=0;g->hist_n=g->hist_pos=0;g->replacements=g->pair_total=0;memset(g->freq,0,256*sizeof(uint64_t));memset(g->out,0,8*256*sizeof(uint64_t));memset(g->in,0,8*256*sizeof(uint64_t));memset(g->totals,0,8*sizeof(uint64_t));memset(g->edges,0,(size_t)g->cfg.max_edges*sizeof(slot));return GI_OK;}
static int keycmp(uint8_t l,uint8_t a,uint8_t b,const slot*s){if(l!=s->lag)return l<s->lag?-1:1;if(a!=s->source)return a<s->source?-1:1;return b==s->target?0:(b<s->target?-1:1);}
static slot*lookup(gi_context*g,uint8_t l,uint8_t a,uint8_t b){size_t i;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used&&keycmp(l,a,b,&g->edges[i])==0)return &g->edges[i];return NULL;}
gi_status gi_observe(gi_context*g,uint8_t x){unsigned d;if(!good(g))return GI_INVALID_ARGUMENT;if(g->complete)return GI_EPOCH_COMPLETE;if(g->n>=g->cfg.epoch_events)return GI_EPOCH_COMPLETE;if(g->freq[x]==UINT64_MAX)return GI_OVERFLOW;g->freq[x]++;for(d=1;d<=g->cfg.max_lag&&d<=g->n;d++){size_t ix=(g->hist_pos+8u-d)%8u;uint8_t a=g->hist[ix];slot*s=lookup(g,(uint8_t)d,a,x);g->out[(d-1)*256u+a]++;g->in[(d-1)*256u+x]++;g->totals[d-1]++;g->pair_total++;if(s)s->count++;else{size_t i;for(i=0;i<g->cfg.max_edges&&g->edges[i].used;i++){ }if(i<g->cfg.max_edges){s=&g->edges[i];s->used=1;s->lag=(uint8_t)d;s->source=a;s->target=x;s->count=1;}else{size_t m=0;for(i=1;i<g->cfg.max_edges;i++)if(g->edges[i].count<g->edges[m].count||(g->edges[i].count==g->edges[m].count&&keycmp(g->edges[i].lag,g->edges[i].source,g->edges[i].target,&g->edges[m])<0))m=i;s=&g->edges[m];s->error=s->count;s->count++;s->lag=(uint8_t)d;s->source=a;s->target=x;g->replacements++;}}}g->hist[g->hist_pos]=x;g->hist_pos=(uint8_t)((g->hist_pos+1u)%8u);if(g->hist_n<8)g->hist_n++;g->n++;if(g->n==g->cfg.epoch_events)g->complete=1;return GI_OK;}
gi_status gi_get_epoch_state(const gi_context*g,gi_epoch_state*s){if(!good(g)||!s)return GI_INVALID_ARGUMENT;*s=g->complete?GI_EPOCH_DONE:GI_EPOCH_ACTIVE;return GI_OK;}
static void pub(const slot*s,gi_edge*e){e->lag=s->lag;e->source=s->source;e->target=s->target;e->estimated_count=s->count;e->error=s->error;e->lower_count=s->count-s->error;e->upper_count=s->count;e->exact=s->error==0;}
gi_status gi_find_edge(const gi_context*g,uint8_t l,uint8_t a,uint8_t b,gi_edge*e){size_t i;if(!good(g)||!e||l==0||l>g->cfg.max_lag)return GI_INVALID_ARGUMENT;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used&&keycmp(l,a,b,&g->edges[i])==0){pub(&g->edges[i],e);return GI_OK;}return GI_UNKNOWN_EDGE;}
int gi_fraction_compare(uint64_t a,uint64_t b,uint64_t c,uint64_t d){int flip=0;if(!b||!d)return b==d?0:(b?1:-1);for(;;){uint64_t qa=a/b,qc=c/d,r=a%b,s=c%d;if(qa!=qc){int z=qa<qc?-1:1;return flip?-z:z;}if(!r||!s){int z=r==s?0:(r?1:-1);return flip?-z:z;}a=b;b=r;c=d;d=s;flip=!flip;}}
gi_status gi_top_edges(const gi_context*g,size_t k,gi_edge*out,size_t cap,size_t*w){size_t i,j,n=0,need;if(!good(g)||!w||(!out&&cap))return GI_INVALID_ARGUMENT;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used&&g->edges[i].count-g->edges[i].error>=g->cfg.min_support)n++;need=k<n?k:n;*w=need;if(cap<need)return GI_CAPACITY_ERROR;for(i=0;i<need;i++){size_t best=SIZE_MAX;for(j=0;j<g->cfg.max_edges;j++)if(g->edges[j].used&&g->edges[j].count-g->edges[j].error>=g->cfg.min_support){size_t q;int used=0;for(q=0;q<i;q++)if(out[q].lag==g->edges[j].lag&&out[q].source==g->edges[j].source&&out[q].target==g->edges[j].target)used=1;if(!used&&(best==SIZE_MAX||g->edges[j].count-g->edges[j].error>g->edges[best].count-g->edges[best].error||(g->edges[j].count-g->edges[j].error==g->edges[best].count-g->edges[best].error&&(g->edges[j].count>g->edges[best].count||(g->edges[j].count==g->edges[best].count&&keycmp(g->edges[j].lag,g->edges[j].source,g->edges[j].target,&g->edges[best])<0)))))best=j;}if(best==SIZE_MAX)return GI_CORRUPT;pub(&g->edges[best],&out[i]);}return GI_OK;}
gi_status gi_get_score(const gi_context*g,const gi_edge*e,gi_score*s){size_t i;uint64_t o,in,t;if(!good(g)||!e||!s)return GI_INVALID_ARGUMENT;if(e->lag==0||e->lag>g->cfg.max_lag)return GI_INVALID_ARGUMENT;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used&&keycmp(e->lag,e->source,e->target,&g->edges[i])==0)break;if(i==g->cfg.max_edges)return GI_UNKNOWN_EDGE;if(g->edges[i].error)return GI_APPROXIMATE;o=g->out[(e->lag-1u)*256u+e->source];in=g->in[(e->lag-1u)*256u+e->target];t=g->totals[e->lag-1u];memset(s,0,sizeof(*s));s->exact=1;if(o){s->conditional.numerator=g->edges[i].count;s->conditional.denominator=o;s->conditional.defined=1;}if(t){s->marginal.numerator=in;s->marginal.denominator=t;s->marginal.defined=1;}if(o&&in){s->lift.numerator=g->edges[i].count*t;s->lift.denominator=o*in;s->lift.defined=1;}return GI_OK;}
gi_status gi_stats(const gi_context*g,gi_stats_data*s){size_t i;if(!good(g)||!s)return GI_INVALID_ARGUMENT;memset(s,0,sizeof(*s));s->epoch_index=g->epoch;s->observations=g->n;s->replacements=g->replacements;s->total_lag_pairs=g->pair_total;s->memory_bytes=g->arena_size;for(i=0;i<g->cfg.max_edges;i++)s->tracked_edges+=g->edges[i].used!=0;return GI_OK;}
static void put64(uint8_t **p,uint64_t x){unsigned i;for(i=0;i<8;i++)*(*p)++=(uint8_t)(x>>(i*8));}
static uint64_t get64(const uint8_t **p){uint64_t x=0;unsigned i;for(i=0;i<8;i++)x|=(uint64_t)*(*p)++<<(i*8);return x;}
static int snapshot_counts_valid(const uint8_t *base,gi_config c,uint64_t obs,uint64_t pairs,uint64_t repl,uint8_t hn,uint8_t hp){const uint8_t*p=base+64;uint64_t sum=0,v,totals[8],pair_sum=0;unsigned d,a;if(hn!=(obs<8?obs:8)||hp!=(uint8_t)(obs%8)||repl>pairs)return 0;for(a=0;a<256;a++){v=get64(&p);if(v>obs||UINT64_MAX-sum<v)return 0;sum+=v;}if(sum!=obs)return 0;for(d=0;d<8;d++){sum=0;for(a=0;a<256;a++){v=get64(&p);if(v>obs||UINT64_MAX-sum<v)return 0;sum+=v;}totals[d]=sum;}for(d=0;d<8;d++){sum=0;for(a=0;a<256;a++){v=get64(&p);if(v>obs||UINT64_MAX-sum<v)return 0;sum+=v;}if(sum!=totals[d])return 0;}for(d=0;d<8;d++){v=get64(&p);if(v!=totals[d])return 0;if(d<c.max_lag&&obs>(d+1)){if(v!=obs-(d+1))return 0;}else if(v!=0)return 0;if(UINT64_MAX-pair_sum<v)return 0;pair_sum+=v;}return pair_sum==pairs;}
static void put32(uint8_t **p,uint32_t x){unsigned i;for(i=0;i<4;i++)*(*p)++=(uint8_t)(x>>(i*8));}
static uint32_t crc32(const uint8_t*p,size_t n){uint32_t c=UINT32_C(0xffffffff);size_t i;unsigned j;for(i=0;i<n;i++){c^=p[i];for(j=0;j<8;j++)c=(c>>1)^((c&1)?UINT32_C(0xedb88320):0);}return ~c;}
static size_t snap_size(const gi_context*g){size_t n=64+8*(256+8*256*2+8)+8+4;size_t i;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used)n+=20;return n;}
gi_status gi_export_size(const gi_context*g,size_t*b){if(!good(g)||!b)return GI_INVALID_ARGUMENT;*b=snap_size(g);return GI_OK;}
gi_status gi_export(const gi_context*g,void*buf,size_t cap,size_t*w){uint8_t*p=(uint8_t*)buf;size_t need,i,j,n=0;uint8_t pl=0,pa=0,pb=0;int have=0;if(!good(g)||!buf||!w)return GI_INVALID_ARGUMENT;need=snap_size(g);*w=need;if(cap<need)return GI_CAPACITY_ERROR;memcpy(p,"GI03",4);p+=4;*p++=1;*p++=g->cfg.max_lag;*p++=(uint8_t)g->cfg.max_edges;*p++=(uint8_t)(g->cfg.max_edges>>8);*p++=(uint8_t)g->cfg.epoch_events;*p++=(uint8_t)(g->cfg.epoch_events>>8);*p++=(uint8_t)(g->cfg.epoch_events>>16);*p++=(uint8_t)(g->cfg.epoch_events>>24);*p++=(uint8_t)g->cfg.min_support;*p++=(uint8_t)(g->cfg.min_support>>8);*p++=g->complete;*p++=g->hist_n;*p++=g->hist_pos;*p++=0;put64(&p,g->epoch);put64(&p,g->n);put64(&p,g->replacements);put64(&p,g->pair_total);for(i=0;i<8;i++)*p++=g->hist[i];while((size_t)(p-(uint8_t*)buf)<64)*p++=0;for(i=0;i<256;i++)put64(&p,g->freq[i]);for(i=0;i<8*256;i++)put64(&p,g->out[i]);for(i=0;i<8*256;i++)put64(&p,g->in[i]);for(i=0;i<8;i++)put64(&p,g->totals[i]);for(i=0;i<g->cfg.max_edges;i++)n+=g->edges[i].used!=0;put64(&p,n);for(j=0;j<n;j++){size_t best=SIZE_MAX;for(i=0;i<g->cfg.max_edges;i++)if(g->edges[i].used){slot*t=&g->edges[i];int after=!have||t->lag>pl||(t->lag==pl&&(t->source>pa||(t->source==pa&&t->target>pb)));if(after&&(best==SIZE_MAX||keycmp(t->lag,t->source,t->target,&g->edges[best])<0))best=i;}if(best==SIZE_MAX)return GI_CORRUPT;{slot*t=&g->edges[best];*p++=t->lag;*p++=t->source;*p++=t->target;*p++=0;put64(&p,t->count);put64(&p,t->error);pl=t->lag;pa=t->source;pb=t->target;have=1;}}put32(&p,crc32((const uint8_t*)buf,(size_t)(p-(uint8_t*)buf)));*w=(size_t)(p-(uint8_t*)buf);return GI_OK;}
gi_status gi_import(gi_context*g,const void*buffer,size_t size){const uint8_t*base=(const uint8_t*)buffer,*p;gi_config c;uint64_t n,i,epoch,obs,repl,pairs;uint32_t want;slot temp;uint8_t lastl=0,lasta=0,lastb=0,complete,hn,hp;int have=0;if(!good(g)||!buffer)return GI_INVALID_ARGUMENT;if(size<64+8*(256+2048+2048+8)+12)return GI_CORRUPT;if(memcmp(base,"GI03",4)!=0)return GI_INCOMPATIBLE;p=base+4;if(*p++!=1)return GI_INCOMPATIBLE;c.max_lag=*p++;c.max_edges=(uint16_t)(p[0]|((uint16_t)p[1]<<8));p+=2;c.epoch_events=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);p+=4;c.min_support=(uint16_t)(p[0]|((uint16_t)p[1]<<8));p+=2;if(!valid(c)||c.max_lag!=g->cfg.max_lag||c.max_edges!=g->cfg.max_edges||c.epoch_events!=g->cfg.epoch_events||c.min_support!=g->cfg.min_support)return GI_INCOMPATIBLE;p=base+64+8*(256+2048+2048+8);n=get64(&p);if(n>c.max_edges||size!=64+8*(256+2048+2048+8)+8+(size_t)n*20+4)return GI_CORRUPT;want=(uint32_t)base[size-4]|((uint32_t)base[size-3]<<8)|((uint32_t)base[size-2]<<16)|((uint32_t)base[size-1]<<24);if(crc32(base,size-4)!=want)return GI_CORRUPT;if(base[17]!=0)return GI_CORRUPT;for(i=58;i<64;i++)if(base[i]!=0)return GI_CORRUPT;complete=base[14];hn=base[15];hp=base[16];if(complete>1||hn>8||hp>7)return GI_CORRUPT;p=base+18;epoch=get64(&p);obs=get64(&p);repl=get64(&p);pairs=get64(&p);if(obs>c.epoch_events||complete!=(obs==c.epoch_events)||!snapshot_counts_valid(base,c,obs,pairs,repl,hn,hp))return GI_CORRUPT;p=base+64;for(i=0;i<256+2048+2048+8;i++)(void)get64(&p);n=get64(&p);for(i=0;i<n;i++){temp.lag=*p++;temp.source=*p++;temp.target=*p++;if(*p++||temp.lag==0||temp.lag>c.max_lag)return GI_CORRUPT;temp.count=get64(&p);temp.error=get64(&p);if(temp.count==0||temp.error>temp.count||temp.count>(obs>temp.lag?obs-temp.lag:0))return GI_CORRUPT;if(have&&(temp.lag<lastl||(temp.lag==lastl&&(temp.source<lasta||(temp.source==lasta&&temp.target<=lastb)))))return GI_CORRUPT;lastl=temp.lag;lasta=temp.source;lastb=temp.target;have=1;}/* No writes occur before every structural and integrity check has passed. */p=base+64;for(i=0;i<256;i++)g->freq[i]=get64(&p);for(i=0;i<2048;i++)g->out[i]=get64(&p);for(i=0;i<2048;i++)g->in[i]=get64(&p);for(i=0;i<8;i++)g->totals[i]=get64(&p);n=get64(&p);memset(g->edges,0,(size_t)c.max_edges*sizeof(slot));for(i=0;i<n;i++){slot*s=&g->edges[i];s->lag=*p++;s->source=*p++;s->target=*p++;p++;s->count=get64(&p);s->error=get64(&p);s->used=1;}g->complete=complete;g->hist_n=hn;g->hist_pos=hp;g->epoch=epoch;g->n=(uint32_t)obs;g->replacements=repl;g->pair_total=pairs;memcpy(g->hist,base+50,8);return GI_OK;}
static int edge_key_cmp(uint8_t l,uint8_t s,uint8_t t,const gi_change *e) {
    if (l != e->edge.lag) return l < e->edge.lag ? -1 : 1;
    if (s != e->edge.source) return s < e->edge.source ? -1 : 1;
    return t == e->edge.target ? 0 : (t < e->edge.target ? -1 : 1);
}

static int earlier_change(const gi_change *a,const gi_change *b) {
    if (a->indeterminate != b->indeterminate) return a->indeterminate < b->indeterminate;
    if (!a->indeterminate) {
        int c=gi_fraction_compare(a->delta_numerator,a->delta_denominator,
                                  b->delta_numerator,b->delta_denominator);
        if (c) return c>0;
    }
    return edge_key_cmp(a->edge.lag,a->edge.source,a->edge.target,b)<0;
}

/* Generates one distinct key at a time without temporary allocation. */
gi_status gi_compare_epochs(const gi_context *previous,const gi_context *current,
                            size_t k,gi_change *output,size_t capacity,size_t *written) {
    size_t i,j,total=0,n,selected=0;
    int any_unknown=0;
    if(!good(previous)||!good(current)||!written||(!output&&capacity)) return GI_INVALID_ARGUMENT;
    if(!same_config(previous->cfg,current->cfg)) return GI_INVALID_CONFIG;
    if(!previous->complete||!current->complete) return GI_EPOCH_INCOMPLETE;
    for(i=0;i<previous->cfg.max_edges;i++) if(previous->edges[i].used) total++;
    for(i=0;i<current->cfg.max_edges;i++) if(current->edges[i].used) {
        if(!lookup((gi_context*)previous,current->edges[i].lag,current->edges[i].source,current->edges[i].target)) total++;
    }
    n=k<total?k:total;*written=n;
    if(capacity<n) return GI_CAPACITY_ERROR;
    /* Iterate the union directly. The former ordinal-based union iterator
       repeatedly rescanned both tables and made full-capacity comparison
       cubic. Candidate ranking is now bounded by O(E*K), with O(E^2)
       duplicate lookups and no hidden allocation. */
    for(i=0;i<(size_t)previous->cfg.max_edges+(size_t)current->cfg.max_edges;i++) {
        const slot *candidate=i<previous->cfg.max_edges?&previous->edges[i]:&current->edges[i-previous->cfg.max_edges];
        uint8_t lag,src,dst;slot *pa,*cu;gi_change item;uint64_t tpa,tcu,pa_lo,cu_lo,pa_hi,cu_hi;
        if(!candidate->used) continue;
        lag=candidate->lag;src=candidate->source;dst=candidate->target;
        if(i>=previous->cfg.max_edges&&lookup((gi_context*)previous,lag,src,dst)) continue;
        pa=lookup((gi_context*)previous,lag,src,dst);cu=lookup((gi_context*)current,lag,src,dst);
        memset(&item,0,sizeof(item));item.edge.lag=lag;item.edge.source=src;item.edge.target=dst;
        if(pa) { item.previous_estimated_count=pa->count;item.previous_error=pa->error; }
        if(cu) pub(cu,&item.edge); else item.edge.exact=1;
        tpa=(uint64_t)previous->n-lag;tcu=(uint64_t)current->n-lag;
        if(tpa&&tcu)item.delta_denominator=tpa*tcu;
        if((!pa&&previous->replacements)||(!cu&&current->replacements)) {
            item.indeterminate=1;any_unknown=1;
        } else {
            if(!tpa||!tcu) { item.indeterminate=1;any_unknown=1; }
            else {
                uint64_t pac=pa?pa->count:0,cuc=cu?cu->count:0;
                uint64_t pae=pa?pa->error:0,cue=cu?cu->error:0;
                uint64_t left=pac*tcu,right=cuc*tpa;
                item.delta_numerator=left>right?left-right:right-left;
                item.delta_denominator=tpa*tcu;
                pa_lo=(pac-pae)*tcu;pa_hi=pac*tcu;cu_lo=(cuc-cue)*tpa;cu_hi=cuc*tpa;
                item.delta_lower_numerator=pa_lo>cu_hi?pa_lo-cu_hi:(cu_lo>pa_hi?cu_lo-pa_hi:0);
                { uint64_t x=pa_lo>cu_hi?pa_lo-cu_hi:cu_hi-pa_lo;
                  uint64_t y=pa_hi>cu_lo?pa_hi-cu_lo:cu_lo-pa_hi;
                  item.delta_upper_numerator=x>y?x:y; }
                item.exact=(uint8_t)((!pa||pa->error==0)&&(!cu||cu->error==0));
            }
        }
        /* Keep a deterministic best-first prefix. */
        if(n==0) continue;
        if(selected<n) { output[selected++]=item; j=selected-1; }
        else { if(!earlier_change(&item,&output[selected-1])) continue; output[selected-1]=item; j=selected-1; }
        while(j>0&&earlier_change(&output[j],&output[j-1])) { gi_change tmp=output[j];output[j]=output[j-1];output[j-1]=tmp;j--; }
    }
    return any_unknown?GI_INDETERMINATE:GI_OK;
}




