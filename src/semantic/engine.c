#include "layout_profiles.h"

static DWORD sem_base(const wchar_t *dir,wchar_t **dest)
{
    if(dir&&*dir)return ds_path(dir,dest);
    wchar_t *p=calloc(32768,sizeof(wchar_t));if(!p)return ERROR_OUTOFMEMORY;
    DWORD n=GetModuleFileNameW(NULL,p,32768),e=ERROR_BAD_PATHNAME;
    if(n&&n<32768){
        wchar_t *slash=wcsrchr(p,L'\\');
        if(slash){slash[1]=0;e=ds_path(p,dest);}
    }
    free(p);return e;
}
bool sem_time(SRun *s)
{
    if(s->out->cancelled||s->out->error||s->timed)return false;
    if(GetTickCount64()>=s->opt.deadline){
        s->timed=true;s->out->limited=true;return false;
    }
    return true;
}
bool sem_tick(SRun *s,SemStage stage,uint64_t done,uint64_t total)
{
    DsvmSemantic *o=s->out;
    if(o->error||o->cancelled)return false;
    ULONGLONG now=GetTickCount64();
    bool changed=stage!=s->stage;
    if(changed){
        o->stage_ms[s->stage]+=now-s->stage_start;s->stage=stage;s->stage_start=now;
    }
    if(s->opt.progress&&(changed||!done||done==total||now-s->last_tick>=60)){
        SemProgress p={stage,done,total,o->probes,o->bytes_read,o->so_calls,o->lrm_calls};
        s->last_tick=now;
        if(!s->opt.progress(&p,s->opt.context)&&stage!=SEM_FINISHED){
            o->cancelled=true;return false;
        }
    }
    return true;
}
typedef struct {const wchar_t *name;uint32_t id;} SName;
static int compare_name(const void *x,const void *y)
{
    const SName *a=x,*b=y;
    int c=CompareStringOrdinal(a->name,-1,b->name,-1,TRUE)-CSTR_EQUAL;
    return c?c:(a->id>b->id)-(a->id<b->id);
}
uint32_t sem_find(const SRun *s,uint32_t d,const wchar_t *name)
{
    if(d>=s->out->dir_count)return SEM_NO;
    uint32_t first=s->offset[d],end=s->offset[d+1],lo=first,hi=end;
    while(lo<hi){
        uint32_t mid=lo+(hi-lo)/2;
        int c=CompareStringOrdinal(sf(s,s->order[mid])->name,-1,name,-1,TRUE);
        if(c==CSTR_LESS_THAN)lo=mid+1;else hi=mid;
    }
    if(lo==end||!eq(sf(s,s->order[lo])->name,name))return SEM_NO;
    if(lo+1<end&&eq(sf(s,s->order[lo+1])->name,name))return SEM_NO;
    return s->order[lo];
}
uint32_t sem_child(const SRun *s,uint32_t d,const wchar_t *name)
{
    uint32_t result=SEM_NO;
    if(d>=s->out->dir_count)return SEM_NO;
    for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
        if(eq(dname(s,j),name)){
            if(result!=SEM_NO)return SEM_NO;
            result=j;
        }
    }
    return result;
}
static DWORD build_tables(SRun *s)
{
    size_t n=s->a->count,m=s->a->dir_count;
    DsvmSemantic *o=s->out;
    o->count=n;o->dir_count=m;
    o->rows=calloc(n+1,sizeof(SemFile));o->dirs=calloc(m+1,sizeof(SemDir));
    if(!s->opt.no_cache&&!s->opt.metadata_only)s->metadata_flags=calloc(n+1,1);
    s->offset=calloc(m+1,sizeof(uint32_t));s->order=malloc((n+1)*sizeof(uint32_t));
    s->child=malloc((m+1)*sizeof(uint32_t));s->next=malloc((m+1)*sizeof(uint32_t));
    s->roots=malloc((m+1)*sizeof(uint32_t));
    if(!s->roots||!o->rows||!o->dirs||!s->offset||!s->order||!s->child||!s->next)return ERROR_OUTOFMEMORY;
    memset(s->child,255,m*sizeof(uint32_t));
    for(uint32_t i=0;i<m;i++){
        const DsvmDirectory *d=&s->a->dirs[i].directory;
        if(!d->path)return ERROR_INVALID_DATA;
        if(!s->opt.metadata_only&&ds_protected_path(d->path))return ERROR_ACCESS_DENIED;
        s->next[i]=SEM_NO;
        if(d->parent!=SIZE_MAX){
            if(d->parent>=i)return ERROR_INVALID_DATA;
            s->next[i]=s->child[d->parent];s->child[d->parent]=i;
        }
        else s->roots[s->origins++]=i;
        o->dirs[i].hint=SEM_UNKNOWN;
    }
    uint32_t largest=0;
    for(uint32_t i=0;i<n;++i){
        if(!(i%4096)&&!sem_tick(s,SEM_PREPARE,i,n))return ERROR_CANCELLED;
        const DsvmEntry *e=&s->a->entries[i];const DsvmFile *f=&e->file;
        if(e->directory>=m||e->owner>=n||!f->path||!f->name||!f->extension)return ERROR_INVALID_DATA;
        if(!s->opt.metadata_only&&ds_protected_path(f->path))return ERROR_ACCESS_DENIED;
        uint32_t d=(uint32_t)e->directory;
        uint32_t k=++s->offset[d+1];
        if(k>largest)largest=k;
        SemFile *row=&o->rows[i];row->purpose=SEM_UNKNOWN;row->proposal=row->lrm_role=SEM_UNKNOWN;
        if(!f->identity_known||!f->change_known||!s->a->entries[e->owner].consistent)row->evidence|=SE_WEAK_ID;
        if(f->links>1||s->a->entries[e->owner].paths>1)row->evidence|=SE_ALIAS;
        unsigned rule=sem_rule(s->kb,f->extension);row->rule=(uint16_t)rule;
        if(rule){
            const SRule *r=&s->kb->rules[rule-1];
            row->evidence|=SE_EXT;row->hint=r->fmt;row->candidates=r->mask;
        }
    }
    for(size_t i=0;i<m;i++)s->offset[i+1]+=s->offset[i];
    for(uint32_t i=0;i<n;i++){
        uint32_t d=sd(s,i);
        s->order[s->offset[d]+o->dirs[d].direct++]=i;
    }
    SName *tmp=malloc(((size_t)largest+1)*sizeof(*tmp));if(!tmp)return ERROR_OUTOFMEMORY;
    for(uint32_t d=0;d<m;d++){
        if(!(d%2048)&&!sem_tick(s,SEM_PREPARE,n+d,n+m)){free(tmp);return ERROR_CANCELLED;}
        uint32_t k=o->dirs[d].direct;
        if(k<2)continue;
        uint32_t *items=s->order+s->offset[d];
        for(uint32_t j=0;j<k;j++)tmp[j]=(SName){sf(s,items[j])->name,items[j]};
        qsort(tmp,k,sizeof(*tmp),compare_name);
        for(uint32_t j=0;j<k;j++)items[j]=tmp[j].id;
    }
    free(tmp);return 0;
}
static void amount(SemAmount *a,uint64_t bytes){a->files++;a->bytes+=bytes;}
static void summarize(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t i=0;i<o->count;i++){
        const SemFile *r=&o->rows[i];uint64_t bytes=sf(s,i)->logical_bytes;
        if(r->hint)amount(&o->format_hint,bytes);
        if(r->candidates)amount(&o->role_hint,bytes);
        if(o->dirs[sd(s,i)].hint<SEM_ROLE_COUNT)amount(&o->folder_hint,bytes);
        if(r->context)amount(&o->application,bytes);
        if(r->format)amount(&o->format,bytes);
        if(r->member)amount(&o->member,bytes);
        if(r->purpose<SEM_ROLE_COUNT){amount(&o->purpose,bytes);amount(&o->roles[r->purpose],bytes);}
        else amount(&o->unresolved,bytes);
        if(r->reason==SR_CONFLICT)amount(&o->conflict,bytes);
        if(r->product)amount(&o->product,bytes);
        if(r->evidence&SE_MIXED)amount(&o->mixed,bytes);
        if(r->evidence&SE_ALIAS)amount(&o->aliases,bytes);
        if(r->reason<SR_COUNT)amount(&o->reasons[r->reason],bytes);
    }
}
DWORD dsvm_semantic(const DsvmAnalysis *a,const SemOptions *opt,DsvmSemantic *out)
{
    if(!out)return ERROR_INVALID_PARAMETER;
    *out=(DsvmSemantic){0};
    if(!a||!opt||opt->mode<SEM_BASIC||opt->mode>SEM_DEEP||(unsigned)opt->accelerator>SEM_CUDA||a->count>=UINT32_MAX||
       a->dir_count>=UINT32_MAX||(a->count&&!a->entries)||(a->dir_count&&!a->dirs))
        return out->error=ERROR_INVALID_PARAMETER;
    SRun s={0};s.a=a;s.opt=*opt;s.out=out;out->mode=opt->mode;out->accelerator=opt->accelerator;
    wchar_t scope[4]={0};
    if(GetEnvironmentVariableW(L"DSVM_INVENTORY_ONLY",scope,SEM_CAP(scope))==1&&scope[0]=='1')s.opt.inventory_only=true;
    out->inventory_only=s.opt.inventory_only;
    s.start=s.stage_start=GetTickCount64();
    if(!s.opt.deadline)s.opt.deadline=s.start+(s.opt.mode==SEM_DEEP?900000:600000);
    if(!s.opt.max_read_bytes)s.opt.max_read_bytes=(uint64_t)(s.opt.mode==SEM_DEEP?512:192)<<20;
    if(!s.opt.max_probes)s.opt.max_probes=s.opt.mode==SEM_DEEP?400000:s.opt.mode==SEM_SMART?180000:90000;
    if(!s.opt.max_lrm)s.opt.max_lrm=64;
    if(s.opt.max_lrm>4096)s.opt.max_lrm=4096;
    if(!sem_tick(&s,SEM_PREPARE,0,a->count))goto end;
    out->dkb_error=sem_base(opt->base_dir,&s.base);
    if(!out->dkb_error)out->dkb_error=sem_kb(&s);
    out->dkb=s.kb!=NULL;
    if(sqlite3_open_v2(":memory:",&s.json,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_NOMUTEX,NULL)!=SQLITE_OK){
        out->error=ERROR_OUTOFMEMORY;goto end;
    }
    sqlite3_limit(s.json,SQLITE_LIMIT_LENGTH,4*1024*1024);
    out->error=build_tables(&s);
    if(out->error||out->cancelled)goto end;
    if((opt->focus_file&&opt->focus>=a->count)||(opt->focus_dir&&opt->focus>=a->dir_count)||
       (opt->focus_file&&opt->focus_dir)){out->error=ERROR_INVALID_PARAMETER;goto end;}
    out->error=sem_prepare_review(&s);
    if(out->error||out->cancelled)goto end;
    if(s.kb&&!opt->metadata_only){
        if(!opt->legacy_layers&&!opt->disable_public){sem_public_begin(&s);sem_layout_begin(&s);}
        sem_package_pairs(&s);
        if(!out->cancelled&&!out->error)sem_manifests(&s);
        if(!out->cancelled&&!out->error)sem_scope_prepare(&s);
        if(!out->cancelled&&!out->error)sem_history_apply(&s);
        if(!out->cancelled&&!out->error)sem_headers(&s);
        if(!out->cancelled&&!out->error)sem_shards_finish(&s);
        if(!out->cancelled&&!out->error)sem_unity_streams(&s);
        if(s.opt.mode!=SEM_BASIC&&!out->cancelled&&!out->error)sem_sources(&s);
        if(s.opt.mode!=SEM_BASIC&&!out->cancelled&&!out->error)sem_audio_metadata(&s);
        if(!out->cancelled&&!out->error)sem_dotnet(&s);
        if(s.opt.mode!=SEM_BASIC&&!out->cancelled&&!out->error)sem_deps(&s);
        if(!out->cancelled&&!out->error)sem_scope_resolve(&s);
        if(!out->cancelled&&!out->error)sem_probe_extra(&s);
        if(!out->cancelled&&!out->error)sem_pair_observations(&s);
        if(!opt->legacy_layers&&!out->cancelled&&!out->error)sem_relationships(&s);
        if(!opt->legacy_layers&&opt->mode!=SEM_BASIC&&!out->cancelled&&!out->error)sem_development_files(&s);
        if(s.public_db&&!out->cancelled&&!out->error)sem_public_hints(&s);
    }
    sem_release_pins(&s);
#if SEM_PHASE >= 3
    if(!out->cancelled&&!out->error)sem_context(&s);
#endif
#if SEM_PHASE >= 4
    if(!out->cancelled&&!out->error&&opt->mode>=SEM_SMART&&s.kb&&!opt->disable_so)sem_predict(&s);
#endif
#if SEM_PHASE >= 5
    if(!out->cancelled&&!out->error&&opt->mode==SEM_DEEP&&s.kb&&!opt->disable_lrm)sem_reason(&s);
#endif
    if(!out->cancelled&&!out->error)sem_validate(&s);
    if(!out->error&&!out->cancelled)sem_finalize(&s);
    if(!out->error&&!out->cancelled&&opt->projection&&s.views)
        for(uint32_t i=0;i<out->count;i++)opt->projection(i,(const BYTE *)&s.views[i],sizeof(SView),opt->context);
    if(!out->error&&!out->cancelled){summarize(&s);sem_tick(&s,SEM_FINISHED,a->count,a->count);}
end:
    if(out->cancelled)out->error=ERROR_CANCELLED;
    out->elapsed_ms=GetTickCount64()-s.start;
    sem_release_pins(&s);
    b3_profile_stop(&s);
    sem_public_end(&s);
    if(s.json)sqlite3_close(s.json);
    free(s.metadata_flags);free(s.review);free(s.branch);
    free(s.roots);free(s.base);free(s.views);free(s.kb);free(s.offset);free(s.order);free(s.next);free(s.child);
    return out->error;
}
void dsvm_semantic_free(DsvmSemantic *o)
{
    if(!o)return;
    sem_layout_end(o);
    free(o->rows);free(o->dirs);free(o->products);
    *o=(DsvmSemantic){0};
}
