#include "private.h"

static int order(const void *left,const void *right)
{
    const CuHit *a=left,*b=right;
    if(a->file.identity_known!=b->file.identity_known)return a->file.identity_known?-1:1;
    if(a->file.identity_known){
        int n=wcscmp(a->volume,b->volume);if(n)return n;
        if(a->file.volume_serial!=b->file.volume_serial)return a->file.volume_serial<b->file.volume_serial?-1:1;
        n=memcmp(a->file.file_id,b->file.file_id,16);if(n)return n;
    }
    int n=wcscmp(a->path,b->path);if(n)return n;
    return (a->row>b->row)-(a->row<b->row);
}
static bool same(const CuHit *a,const CuHit *b)
{
    if(a->file.identity_known!=b->file.identity_known)return false;
    if(!a->file.identity_known)return !wcscmp(a->path,b->path);
    return !wcscmp(a->volume,b->volume) && ds_same_id(&a->file,&b->file);
}
static bool record(CuTotals *sum,const CuHit *h)
{
    if(!ds_add(sum->files,1,&sum->files) || !ds_add(sum->logical,h->file.logical_bytes,&sum->logical))return false;
    if(!h->file.allocated_known){
        sum->incomplete=true;
        return ds_add(sum->unknown,1,&sum->unknown);
    }
    return ds_add(sum->allocated,h->file.allocated_bytes,&sum->allocated);
}
static bool consistent(const CuHit *a,const CuHit *b)
{
    return a->file.logical_bytes==b->file.logical_bytes && a->file.links==b->file.links &&
           a->file.allocated_known==b->file.allocated_known &&
           a->file.allocated_bytes==b->file.allocated_bytes &&
           !CompareFileTime(&a->file.created,&b->file.created) &&
           !CompareFileTime(&a->file.modified,&b->file.modified);
}
DWORD cu_group(CuTask *t)
{
    if(!t->hit_count)return 0;
    qsort(t->hits,t->hit_count,sizeof(*t->hits),order);
    t->ends=calloc(t->hit_count,sizeof(*t->ends));
    size_t n=t->out->count;
    size_t *stamp=calloc(n,sizeof(*stamp));
    if(!t->ends || !stamp){free(stamp);return ERROR_OUTOFMEMORY;}
    DWORD e=0;
    for(size_t i=0;i<t->hit_count && !e;){
        size_t j=i;
        bool unstable=!t->hits[i].file.identity_known;
        while(j<t->hit_count && same(t->hits+i,t->hits+j)){
            unstable |= !consistent(t->hits+i,t->hits+j);
            j++;
        }
        t->ends[i]=j;
        for(size_t k=i;k<j;k++){
            size_t row=t->hits[k].row;
            if(stamp[row]==i+1)continue;
            stamp[row]=i+1;
            CuCandidate *c=t->out->items+row;
            if(!record(&c->totals,t->hits+i))e=ERROR_ARITHMETIC_OVERFLOW;
            if(unstable || c->totals.unknown){c->totals.incomplete=true;c->status=CU_PARTIAL;}
        }
        i=j;
    }
    free(stamp);
    return e;
}
static bool includes(const CuCandidate *c,unsigned cats,CuGroup group)
{
    return (c->rule.category&cats) && (group==CU_GROUPS || c->rule.group==group);
}
DWORD cu_summary(const CuResult *r,unsigned cats,CuGroup group,CuTotals *out)
{
    if(!out || !r || !cats || (cats&~CU_ALL) || (unsigned)group>CU_GROUPS)return ERROR_INVALID_PARAMETER;
    memset(out,0,sizeof(*out));
    const CuTask *t=r->internal;
    if(!t || r->error)return r->error?r->error:ERROR_INVALID_STATE;
    out->incomplete=r->cancelled;
    for(size_t k=0;k<r->count;k++){
        const CuCandidate *c=r->items+k;
        if(includes(c,cats,group))out->incomplete |= c->totals.incomplete;
    }
    for(size_t i=0;i<t->hit_count;i=t->ends[i]){
        for(size_t j=i;j<t->ends[i];j++){
            if(!includes(r->items+t->hits[j].row,cats,group))continue;
            if(!record(out,t->hits+i))return ERROR_ARITHMETIC_OVERFLOW;
            break;
        }
    }
    return 0;
}
