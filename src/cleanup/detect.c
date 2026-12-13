#include "private.h"

typedef struct {CuTask *task;CuCandidate *row;wchar_t volume[52];bool saw_error, saw_entry;} Visit;

CuStatus cu_error_status(DWORD e)
{
    switch(e){
    case ERROR_FILE_NOT_FOUND:case ERROR_PATH_NOT_FOUND:return CU_NOT_FOUND;
    case ERROR_ACCESS_DENIED:return CU_DENIED;
    case ERROR_SHARING_VIOLATION:case ERROR_LOCK_VIOLATION:return CU_IN_USE;
    case ERROR_NOT_SUPPORTED:case ERROR_ACCESS_DISABLED_BY_POLICY:return CU_UNSUPPORTED;
    case ERROR_NOT_READY:return CU_UNKNOWN;default:return CU_ERROR;
    }
}
bool cu_continue(CuTask *t)
{
    if(t->out->error || t->out->cancelled)return false;
    if(t->options->progress && !t->options->progress(t->out->count,t->seen,t->options->context))
        t->out->cancelled=true;
    return !t->out->cancelled;
}
CuCandidate *cu_row(CuTask *t,const CuRule *rule,const wchar_t *path)
{
    CuResult *r=t->out;
    CuCandidate *rows=ds_grow(r->items,r->count,&t->row_cap,sizeof(*rows));
    if(!rows){r->error=ERROR_OUTOFMEMORY;return NULL;}
    r->items=rows;CuCandidate *c=&rows[r->count];
    memset(c,0,sizeof(*c));c->rule=*rule;c->id=r->count+1;c->status=CU_UNKNOWN;
    c->running=cu_app(t,rule);c->path=_wcsdup(path);
    if(!c->path){r->error=ERROR_OUTOFMEMORY;return NULL;}
    GetSystemTimeAsFileTime(&c->detected);r->count++;return c;
}
static bool protected_override(const CuTask *t,const wchar_t *path)
{
    for(size_t i=0;i<t->protected_count;i++)if(ds_within(t->protected_roots[i],path,true))return true;
    return false;
}
static bool include_entry(const wchar_t *path,const wchar_t *name,DWORD attr,void *context)
{
    Visit *v=context;
    v->saw_entry=true;CuCandidate *c=v->row;const CuRule *r=&c->rule;
    const wchar_t *rel=path+wcslen(c->path);
    while(*rel==L'\\')rel++;
    if(*r->exclude && ds_within(r->exclude,rel,true))return false;
    if(protected_override(v->task,path) || cu_sensitive(name) || (attr&(FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_ENCRYPTED))){
        c->protected_entries++;return false;
    }
    if(ds_policy(attr)!=DSVM_IO){
        c->protected_entries++;v->saw_error=true;return false;
    }
    if(cu_match(r,rel,name,(attr&FILE_ATTRIBUTE_DIRECTORY)!=0))return true;
    c->unrecognized++;
    return false;
}
static bool progress(const DsvmProgress *p,const wchar_t *path,void *ctx)
{
    (void)p;(void)path;return cu_continue(((Visit *)ctx)->task);
}
static void issue(const wchar_t *path,bool dir,DsvmReason why,DWORD code,void *ctx)
{
    (void)path;(void)dir;Visit *v=ctx;
    v->saw_error=true;
    if(!v->row->error)v->row->error=code?code:ERROR_NOT_SUPPORTED;
    if(why!=DSVM_IO)v->row->protected_entries++;
}
static void observe(const DsvmFile *f,void *ctx)
{
    Visit *v=ctx;CuTask *t=v->task;CuCandidate *c=v->row;
    CuHit *hits=ds_grow(t->hits,t->hit_count,&t->hit_cap,sizeof(*hits));
    if(!hits){t->out->error=ERROR_OUTOFMEMORY;return;}
    t->hits=hits;CuHit *h=&hits[t->hit_count];memset(h,0,sizeof(*h));
    h->path=_wcsdup(f->path);if(!h->path){t->out->error=ERROR_OUTOFMEMORY;return;}
    h->file=*f;h->file.path=h->file.name=h->file.directory=h->file.extension=h->file.volume_guid=NULL;
    memcpy(h->volume,v->volume,sizeof(h->volume));h->file.identity_known &= *v->volume!=0;
    h->row=c->id-1;
    if(!h->file.identity_known || !f->allocated_known)v->saw_error=true;
    if(CompareFileTime(&c->modified,&f->modified)<0)c->modified=f->modified;
    t->hit_count++;t->seen++;
}
static bool protected_root(const wchar_t *full,const CuRule *r)
{
    const wchar_t *p=full+7;
    if(!*p)return true;
    while(*p){
        size_t n=wcscspn(p,L"\\");if(n>255 || !n)return true;
        wchar_t s[256];wmemcpy(s,p,n);s[n]=0;
        if(!_wcsicmp(s,L"WinSxS") || !_wcsicmp(s,L"$Recycle.Bin") || !_wcsicmp(s,L"System32") ||
           !_wcsicmp(s,L"SysWOW64") || !_wcsicmp(s,L"System Volume Information") || wcschr(s,L'~'))return true;
        if((r->provider==USER_TEMP || r->provider==CUSTOM) && cu_sensitive(s))return true;
        p+=n+(p[n]!=0);
    }
    return false;
}
void cu_target(CuTask *t,const CuRule *r,const wchar_t *path,DWORD error)
{
    wchar_t *full=NULL;
    if(!error)error=ds_path(path,&full);
    if(!error && !full)error=ERROR_INVALID_NAME;
    CuCandidate *c=cu_row(t,r,full?full:path);
    if(!c){free(full);return;}
    if(!error && (protected_root(full,r) || protected_override(t,full) || r->risk==4))error=ERROR_ACCESS_DISABLED_BY_POLICY;
    if(!error && r->provider==USER_TEMP){
        const wchar_t *leaf=wcsrchr(full,L'\\');
        if(!leaf || (_wcsicmp(leaf+1,L"Temp") && _wcsicmp(leaf+1,L"Tmp")))error=ERROR_ACCESS_DISABLED_BY_POLICY;
    }
    free(full);
    if(error){
        c->status=cu_error_status(error);c->error=error;
        if(error==ERROR_OUTOFMEMORY || error==ERROR_ARITHMETIC_OVERFLOW)t->out->error=error;
        return;
    }
    Visit v={0};v.task=t;v.row=c;
    wchar_t drive[]={c->path[4],L':',L'\\',0};
    GetVolumeNameForVolumeMountPointW(drive,v.volume,ARRAYSIZE(v.volume));
    size_t start=t->hit_count;
    {
        DsvmOptions opts={0};opts.context=&v;opts.collect_identity=opts.collect_allocation=true;
        opts.progress=progress;opts.issue=issue;opts.file=observe;opts.include_entry=include_entry;
        DsvmResult result;DsvmState state=dsvm_scan(c->path,&opts,&result);
        error=result.fatal_error;
        if(state==DSVM_CANCELLED)t->out->cancelled=true;
        if(state==DSVM_PARTIAL)v.saw_error=true;
        for(size_t j=start;j<t->hit_count;j++){
            CuHit *hit=t->hits+j;size_t dir=hit->file.directory_index;
            if(dir<result.count && result.rows[dir].identified)hit->parent=result.rows[dir].identity;
        }
        dsvm_dispose(&result);
    }
    c->target_exists=!error;
    if(error){c->error=error;c->status=cu_error_status(error);}
    else if(t->out->cancelled || v.saw_error)c->status=CU_PARTIAL;
    else if(c->running==CU_YES && t->hit_count>start)c->status=CU_RUNNING;
    else if(t->hit_count>start)c->status=CU_FOUND;
    else if(c->unrecognized)c->status=CU_UNKNOWN;
    else if(c->protected_entries)c->status=CU_UNSUPPORTED;
    else c->status=v.saw_entry?CU_NOT_FOUND:CU_EMPTY;
    if(error==ERROR_OUTOFMEMORY || error==ERROR_ARITHMETIC_OVERFLOW)t->out->error=error;

}
void cu_dispose(CuResult *r)
{
    if(!r)return;
    CuTask *t=r->internal;
    for(size_t i=0;i<r->count;i++)free(r->items[i].path);
    free(r->items);
    if(t){
        for(size_t i=0;i<t->hit_count;i++)free(t->hits[i].path);
        for(size_t i=0;i<ARRAYSIZE(t->roots);i++)free(t->roots[i]);
        for(size_t i=0;i<t->protected_count;i++)free(t->protected_roots[i]);
        free(t->protected_roots);
        free(t->hits);free(t->ends);free(t->custom);free(t->config);free(t);
    }
    memset(r,0,sizeof(*r));
}
DWORD cu_detect_at(const CuOptions *o,CuResult *r,const wchar_t *const roots[ROOT_COUNT],const CuObservation apps[4])
{
    if(!r)return ERROR_INVALID_PARAMETER;
    memset(r,0,sizeof(*r));
    if(!o || !o->categories || (o->categories&~CU_ALL))return r->error=ERROR_INVALID_PARAMETER;
    CuTask *t=calloc(1,sizeof(*t));if(!t)return r->error=ERROR_OUTOFMEMORY;
    t->out=r;t->options=o;r->internal=t;
    r->error=cu_load(t,o->rules_file,&r->error_line);
    if(roots){
        for(size_t i=0;i<ARRAYSIZE(t->roots);i++)if(!(t->roots[i]=_wcsdup(roots[i])))r->error=ERROR_OUTOFMEMORY;
    }else if(!r->error)r->error=cu_roots(t);
    if(t->custom_count && !r->error){
        t->protected_roots=calloc(t->custom_count,sizeof(*t->protected_roots));
        if(!t->protected_roots)r->error=ERROR_OUTOFMEMORY;
    }
    for(size_t i=0;i<t->custom_count && !r->error;i++){
        wchar_t *valid=NULL;
        r->error=cu_custom_path(t,&t->custom[i],&valid);
        if(!r->error && t->custom[i].enabled && t->custom[i].risk==4){
            r->error=ds_path(valid,&t->protected_roots[t->protected_count]);
            if(!r->error)t->protected_count++;
        }
        free(valid);
    }
    if(r->error)return r->error;
    if(apps)memcpy(t->apps,apps,sizeof(t->apps));else cu_processes(t);
    for(size_t i=0;i<cu_builtin_count+t->custom_count && cu_continue(t);i++){
        const CuRule *rule=i<cu_builtin_count?cu_builtin+i:t->custom+(i-cu_builtin_count);
        if(rule->enabled && (o->categories&rule->category) && rule->risk!=4)cu_provide(t,rule);
    }
    if(!r->error)r->error=cu_group(t);
    if(!r->error && !r->cancelled)cu_continue(t);
    for(size_t i=0;i<r->count;i++){
        CuCandidate *c=&r->items[i];
        if(c->status>=CU_DENIED || (c->status==CU_IN_USE && c->error)){
            c->totals.incomplete=true;r->partial=true;
        }
        if(r->cancelled || r->error)c->totals.incomplete=true;
    }
    t->options=NULL;return r->error;
}
DWORD cu_detect(const CuOptions *o,CuResult *r)
{
    return cu_detect_at(o,r,NULL,NULL);
}
