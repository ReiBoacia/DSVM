/* Metadata only. This unit never requests delete access or changes a file. */
#include "cache_plan.h"

static bool stopped(CleanupPage *p)
{
    return WaitForSingleObject(p->cancel,0)!=WAIT_TIMEOUT;
}
static void add_item(CacheSum *s,CacheItem *i,bool on)
{
    uint64_t bytes=i->hit->file.logical_bytes,size=i->hit->file.allocated_bytes;
    if(on){s->count++;s->logical+=bytes;s->allocated+=size;}
    else {s->count--;s->logical-=bytes;s->allocated-=size;}
}
void cache_select(CachePlan *p,CacheItem *i,bool on)
{
    if(!i->allowed || i->selected==on)return;
    i->selected=on;
    add_item(&p->sums[i->group],i,on);add_item(&p->sums[CU_GROUPS],i,on);
}
static int by_group(const void *left,const void *right)
{
    const CacheItem *a=left,*b=right;
    if(a->group!=b->group)return (int)a->group-(int)b->group;
    if(a->allowed!=b->allowed)return a->allowed?-1:1;
    return wcscmp(a->hit->path,b->hit->path);
}
void cache_prepare(CleanupPage *page)
{
    CuTask *t=page->result.internal;
    if(!t || page->scope!=CU_ALL || page->result.cancelled)return;
    CachePlan *p=page->plan=calloc(1,sizeof(*p));if(!p)return;
    const size_t capacity=t->hit_count?t->hit_count:1;
    if(capacity>SIZE_MAX/sizeof(CacheItem)){cache_free(page);return;}
    p->items=calloc(capacity,sizeof(CacheItem));
    if(!p->items){cache_free(page);return;}
    p->allOpen=true;
    for(size_t j=0;j<t->hit_count;j=t->ends[j]){
        if(stopped(page)){cache_free(page);page->result.cancelled=true;return;}
        CuHit *h=t->hits+j;
        if(p->count>=capacity || !t->ends || t->ends[j]<=j || t->ends[j]>t->hit_count || h->row>=page->result.count){
            cache_free(page);return;
        }
        CuCandidate *c=page->result.items+h->row;
        if((unsigned)c->rule.group>=CU_GROUPS){cache_free(page);return;}
        CacheItem *i=p->items+p->count++;i->group=c->rule.group;i->hit=h;i->reason=OUTSIDE;
        if(t->ends[j]!=j+1 || c->running!=CU_NO || (c->status!=CU_FOUND && c->status!=CU_PARTIAL) ||
           (i->group!=CU_EDGE && i->group!=CU_CHROME && i->group!=CU_FIREFOX))continue;
        const DsvmFile *file=&h->file;
        if(!file->identity_known || !file->allocated_known || file->links!=1 ||
           (c->rule.kind!=WEB_CACHE && c->rule.kind!=FIREFOX_ENTRY))continue;
        i->reason=AVAILABLE;i->allowed=true;
        if(i->allowed){
            p->sums[i->group].possible++;p->sums[CU_GROUPS].possible++;
            p->sums[i->group].eligible+=h->file.logical_bytes;p->sums[CU_GROUPS].eligible+=h->file.logical_bytes;
        }
    }
    p->rulesOpen=!p->count;
    if(p->count>1 && p->count<=capacity)qsort(p->items,p->count,sizeof(*p->items),by_group);
}
void cache_free(CleanupPage *page)
{
    CachePlan *p=page->plan;if(!p)return;
    free(p->items);free(p);page->plan=NULL;
}
