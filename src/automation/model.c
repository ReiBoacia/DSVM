#include "dsvm/automation.h"
#include "analysis_internal.h"
#include <stdlib.h>
#include <string.h>

void au_drop(AuTask *t)
{
    if(t->targets)for(unsigned i=0;i<t->spec.count;i++)free(t->targets[i].path);
    free(t->targets);*t=(AuTask){0};
}
void au_free(AuModel *m)
{
    if(m->tasks)for(unsigned i=0;i<m->h.count;i++)au_drop(m->tasks+i);
    free(m->tasks);free(m->volumes);*m=(AuModel){0};
}
bool au_put(AuModel *m,AuTask *t)
{
    unsigned i=0;
    if(t->spec.id){
        while(i<m->h.count && m->tasks[i].spec.id!=t->spec.id)i++;
        if(i==m->h.count || m->tasks[i].ticket)return false;
        au_drop(m->tasks+i);
    }else{
        if(m->h.count==UINT32_MAX || m->h.serial==UINT64_MAX)return false;
        AuTask *p=realloc(m->tasks,(m->h.count+1ull)*sizeof(*p));
        if(!p)return false;
        m->tasks=p;i=m->h.count++;t->spec.id=++m->h.serial;
    }
    m->tasks[i]=*t;*t=(AuTask){0};return true;
}
bool au_remove(AuModel *m,size_t at)
{
    if(at>=m->h.count || m->tasks[at].ticket)return false;
    au_drop(m->tasks+at);
    memmove(m->tasks+at,m->tasks+at+1,(--m->h.count-at)*sizeof(AuTask));
    return true;
}
bool au_overlap(const AuTask *a,const AuTask *b)
{
    for(unsigned i=0;i<a->spec.count;i++)for(unsigned j=0;j<b->spec.count;j++){
        const AuTarget *x=a->targets+i,*y=b->targets+j;
        if(_wcsicmp(x->ref.guid,y->ref.guid))continue;
        if(!memcmp(&x->ref.identity,&y->ref.identity,sizeof(FILE_ID_INFO)) ||
           ds_within(x->path+6,y->path+6,true) || ds_within(y->path+6,x->path+6,true))return true;
    }
    return false;
}
bool au_enqueue(AuModel *m,size_t i,bool manual)
{
    if(i>=m->h.count)return false;
    AuTask *t=m->tasks+i;
    if(t->ticket){
        if(manual && t->spec.state==AU_QUEUED && !t->manual){t->manual=true;return true;}
        return false;
    }
    if(manual){
        for(unsigned j=0;j<m->h.count;j++){
            AuTask *other=m->tasks+j;
            if(!other->ticket || !au_overlap(t,other))continue;
            if(other->manual || other->spec.state!=AU_QUEUED)return false;
        }
        for(unsigned j=0;j<m->h.count;j++){
            AuTask *other=m->tasks+j;
            if(!other->ticket || !au_overlap(t,other))continue;
            AuRecord r={0};r.state=AU_MISSED;r.at=au_now();
            other->ticket=0;au_record(m,other,r);
        }
    }else{
        if(!(t->spec.flags&AU_ENABLE))return false;
        for(unsigned j=0;j<m->h.count;j++)
            if(m->tasks[j].ticket && au_overlap(t,m->tasks+j))return false;
    }
    t->ticket=++m->sequence;t->manual=manual;t->spec.state=AU_QUEUED;return true;
}
AuTask *au_first(AuModel *m,bool paused)
{
    AuTask *best=NULL;
    for(unsigned i=0;i<m->h.count;i++){
        AuTask *t=m->tasks+i;
        if(!t->ticket || t->spec.state!=AU_QUEUED || (paused && !t->manual))continue;
        if(!best || (t->manual && !best->manual) ||
            (t->manual==best->manual && t->ticket<best->ticket))best=t;
    }
    return best;
}
void au_record(AuModel *m,AuTask *t,AuRecord r)
{
    r.id=t->spec.id;
    if(!t->ticket || r.state!=AU_MISSED){
        t->ticket=0;t->spec.result=r.state;
        t->spec.state=(t->spec.flags&AU_ENABLE)||r.state==AU_MISSING?r.state:AU_DISABLED;
    }
    if(m->h.records<AU_RECORDS)m->h.records++;
    memmove(m->h.log+1,m->h.log,(m->h.records-1)*sizeof(r));
    m->h.log[0]=r;
}
