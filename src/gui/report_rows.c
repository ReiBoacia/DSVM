#include "semantic_ui.h"
#include "internal.h"
#include <string.h>
#define HEAD(...) const wchar_t *cols[]={__VA_ARGS__};if(!rp_columns(r,cols,ARRAYSIZE(cols)))return false
#define ROW(...) do{ const wchar_t *values[]={__VA_ARGS__}; \
    _Static_assert(ARRAYSIZE(values)==ARRAYSIZE(cols),"column count"); \
    if(!rp_row(r,cols,values,ARRAYSIZE(cols)))return false; }while(0)
#define N(v) number((wchar_t[32]){0},(uint64_t)(v))
static const wchar_t *number(wchar_t *out,uint64_t v){swprintf(out,32,L"%llu",v);return out;}
static bool volumes(Report *r)
{
    HEAD(L"drive",L"label",L"filesystem",L"total_bytes",L"used_bytes",L"free_bytes",L"space_known",L"sample_filetime",
         L"last_scan_local",L"last_mode",L"last_index_state",L"last_phase");
    for(size_t i=0;i<r->count;i++){
        DsvmVolume *d=r->disks+i;bool known=d->volume_space_known;SYSTEMTIME t=r->times[i];wchar_t when[48];
        if(t.wYear)swprintf(when,48,L"%04u-%02u-%02u %02u:%02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
        ROW(d->root,r->hide?NULL:d->label,d->filesystem,known?N(d->total):NULL,known?N(d->used):NULL,
            known?N(d->free):NULL,known?L"yes":L"no",ex_time(r->sample)?N(ex_time(r->sample)):NULL,
            t.wYear?when:NULL,t.wYear?(r->verified[i]?L"full_with_verification":ix_mode(r->indexes[i].actual,false)):NULL,t.wYear?ix_state(r->indexes[i].state,false):NULL,
            t.wYear?N(r->phases[i]):NULL);
    }
    return true;
}
typedef struct{uint64_t known,missing;} Allocation;
static bool categories(Report *r,const DsvmAnalysis *d)
{
    HEAD(L"dimension",L"category",L"paths",L"logical_bytes",L"known_allocated_bytes",L"unknown_allocations");
    for(int f=0;f<2;f++){
        size_t n=f?d->format_count:d->usage_count;const DsvmCategory *cats=f?d->format:d->usage;
        Allocation *alloc=calloc(n?n:1,sizeof(*alloc));if(!alloc){r->error=ERROR_OUTOFMEMORY;return false;}
        for(size_t i=0;i<d->count;i++){
            if(!(i&1023) && rp_stopped(r))break;
            const DsvmEntry *e=d->entries+i;size_t k=f?e->format:e->usage;
            if(k>=n){r->error=ERROR_INVALID_DATA;break;}
            if(!e->file.allocated_known)alloc[k].missing++;
            else if(!ds_add(alloc[k].known,e->file.allocated_bytes,&alloc[k].known)){r->error=ERROR_ARITHMETIC_OVERFLOW;break;}
        }
        for(size_t i=0;i<n && !rp_stopped(r);i++){
            const wchar_t *v[]={f?L"format":L"usage",cats[i].name,N(cats[i].files),N(cats[i].logical),
                alloc[i].missing==cats[i].files?NULL:N(alloc[i].known),N(alloc[i].missing)};
            if(!rp_row(r,cols,v,ARRAYSIZE(v)))break;
        }
        free(alloc);if(r->error)return false;
    }
    return true;
}
static bool directory_rows(Report *r,const DsvmAnalysis *d,const Projection *p)
{
    HEAD(L"name",L"path",L"files",L"direct_bytes",L"logical_bytes",L"known_allocated_bytes",L"unknown_allocations",
         L"unique_logical_bytes",L"unique_known_allocated_bytes");
    for(size_t j=0;j<p->count;j++){
        const ViewRow *v=p->rows+j;if(v->kind!=ROW_DIR)continue;
        const DsvmAnalysisDir *b=d->dirs+v->index;const DsvmDirectory *dir=&b->directory;
        bool missing=v->files && v->files==b->unknown_allocation;
        const wchar_t *leaf=ex_leaf(dir->path);
        ROW(r->hide && wcschr(leaf,L'\\')?NULL:leaf,r->hide?NULL:ex_path(dir->path),N(v->files),N(dir->direct_bytes),N(dir->tree_bytes),
            missing?NULL:N(b->path_allocated),N(b->unknown_allocation),N(b->unique_logical),missing?NULL:N(b->unique_allocated));
    }
    return true;
}
static bool file_rows(Report *r,const DsvmAnalysis *d,const Projection *p)
{
    HEAD(L"name",L"path",L"format",L"purpose",L"logical_bytes",L"allocated_bytes",L"allocation_known",L"modified_filetime",L"links");
    for(size_t j=0;j<p->count;j++){
        const DsvmEntry *e=d->entries+p->rows[j].index;const DsvmFile *f=&e->file;
        ROW(f->name,r->hide?NULL:ex_path(f->path),d->format[e->format].name,d->usage[e->usage].name,
            N(f->logical_bytes),f->allocated_known?N(f->allocated_bytes):NULL,f->allocated_known?L"yes":L"no",
            ex_time(f->modified)?N(ex_time(f->modified)):NULL,f->identity_known?N(f->links):NULL);
    }
    return true;
}
static bool duplicate_rows(Report *r,const DsvmAnalysis *d,const Projection *p)
{
    HEAD(L"group",L"object",L"name",L"path",L"logical_bytes",L"allocated_bytes",L"allocation_known",L"objects_in_group",
        L"group_redundant_bytes_once",L"group_reclaim_estimate_once",L"uncertain_objects");
    for(size_t i=0;i<p->count;i++){
        size_t k=p->rows[i].index;const DsvmGroup *g=&d->groups[k];
        for(size_t j=0;j<g->count;j++){
            const DsvmEntry *e=d->entries+g->members[j];
            for(size_t a=0;a<e->paths;a++){
                const DsvmFile *f=&e[a].file;
                ROW(N(k+1),N(j+1),f->name,r->hide?NULL:ex_path(f->path),N(f->logical_bytes),
                    f->allocated_known?N(f->allocated_bytes):NULL,f->allocated_known?L"yes":L"no",N(g->count),
                    j||a?NULL:N(g->redundant_logical),j||a?NULL:N(g->reclaim_known),N(g->uncertain_objects));
            }
        }
    }
    return true;
}
static int largest(const void *x,const void *y)
{
    const ViewRow *a=x,*b=y;
    return a->logical==b->logical?wcscmp(a->path,b->path):a->logical>b->logical?-1:1;
}
static bool projected(Report *r)
{
    const Inventory *inv=r->inventory;const DsvmAnalysis *d=&inv->data;
    if(r->type==RP_CLASSES)return categories(r,d);
    Projection p={0};bool ok=false;
    if(r->type==RP_DIRS && !r->filtered){
        p.rows=calloc(d->dir_count?d->dir_count:1,sizeof(*p.rows));if(!p.rows){r->error=ERROR_OUTOFMEMORY;return false;}
        for(size_t i=0;i<d->dir_count;i++){
            if(!(i&1023) && rp_stopped(r))break;
            ViewRow *v=p.rows+p.count++;v->index=i;v->kind=ROW_DIR;v->files=inv->branches[i].files;
            v->path=d->dirs[i].directory.path;v->logical=d->dirs[i].directory.tree_bytes;
        }
        if(!r->error)qsort(p.rows,p.count,sizeof(*p.rows),largest);
    }else{
        Browser *work=calloc(1,sizeof(*work));if(!work){r->error=ERROR_OUTOFMEMORY;return false;}
        work->event=r->cancel;
        r->error=ex_project(work,inv,&r->request,&p);free(work);
        if(!r->error && r->type==RP_GROUPS && r->filtered && r->request.group!=SIZE_MAX){
            if(!p.count){ex_projection_free(&p);return false;}
            p.count=1;p.rows[0].index=r->request.group;
        }
    }
    if(!rp_stopped(r))ok=r->type==RP_DIRS?directory_rows(r,d,&p):r->type==RP_FILES?file_rows(r,d,&p):duplicate_rows(r,d,&p);
    ex_projection_free(&p);return ok;
}
static bool cache_rows(Report *r)
{
    HEAD(L"category",L"rule",L"status",L"path",L"observed_filetime",L"files",L"candidate_logical_bytes",
        L"candidate_known_allocated_bytes",L"unknown_allocations",L"candidate_coverage",L"error");
    for(size_t i=0;i<r->cleanup->count;i++){
        const CuCandidate *c=r->cleanup->items+i;const CuTotals *t=&c->totals;
        bool valid=c->target_exists && (t->files || c->status==CU_EMPTY || c->status==CU_FOUND);
        ROW(cu_category_name(c->rule.category),c->rule.id,cu_status_name(c->status),r->hide?NULL:c->path,
            ex_time(c->detected)?N(ex_time(c->detected)):NULL,valid?N(t->files):NULL,valid?N(t->logical):NULL,
            valid && (!t->files || t->unknown<t->files)?N(t->allocated):NULL,valid?N(t->unknown):NULL,
            !valid?L"unknown":t->incomplete?L"partial":L"observed",c->error?N(c->error):NULL);
    }
    return true;
}
static bool task_rows(Report *r)
{
    HEAD(L"task_id",L"utc_filetime_minutes",L"trigger",L"status",L"mode",L"reason",L"files",L"logical_bytes",L"snapshot",L"error",L"snapshot_error");
    for(size_t i=0;i<r->activity.records;i++){
        AuRecord *v=r->activity.log+i;bool data=v->state==AU_DONE || v->state==AU_PARTIAL;
        ROW(N(v->id),N(v->at),v->manual?L"manual":L"scheduled",N(v->state),data?ix_mode(v->actual,false):NULL,
            v->reason || v->actual?ix_reason(v->reason,false):NULL,data?N(v->files):NULL,data?N(v->logical):NULL,
            v->snapshot?N(v->snapshot):NULL,N(v->code),N(v->save_error));
    }
    return true;
}
static bool sensitive(const wchar_t *column)
{
    return wcsstr(column,L"path") && !wcsstr(column,L"paths") && !wcsstr(column,L"growth")
        ?true:!wcscmp(column,L"key") || !wcscmp(column,L"scope") || !wcscmp(column,L"drives") || !wcscmp(column,L"volumes");
}
static bool history_row(void *context,const wchar_t *const *names,const wchar_t *const *row,size_t n)
{
    Report *r=context;
    if(!row)return rp_columns(r,names,n);
    const wchar_t *values[64];
    if(n>ARRAYSIZE(values)){r->error=ERROR_INVALID_DATA;return false;}
    for(size_t i=0;i<n;i++)values[i]=r->hide && sensitive(names[i])?NULL:row[i];
    return rp_row(r,names,values,n);
}
static bool history_rows(Report *r)
{
    History *h=NULL;HistError e={0};HistGrid g={0};HistQuery q={0};
    int rc=hist_open(r->database,false,r->cancel,&h,&e);
    /* hist_open(read-only) holds a consistent transaction across all pages. */
    if(r->type==RP_CHANGES){
        q.a=r->a;q.b=r->b;
        if(!rc && r->table!=H_TREND)rc=hist_compare(h,q.a,q.b,&e);
        if(!rc && r->table!=H_TREND){
            for(int i=0;i<2 && !rc;i++){
                HistQuery info={0};info.a=i?q.b:q.a;
                rc=hist_query(h,H_INSPECT,&info,&g,&e);
                if(!rc && g.rows){
                    FILETIME t;SYSTEMTIME st;uint64_t n=_wcstoui64(g.cells[i?11:10],NULL,10);
                    t=(FILETIME){(DWORD)n,(DWORD)(n>>32)};
                    if(FileTimeToSystemTime(&t,&st)){
                        wchar_t *v=i?r->ended:r->began;
                        swprintf(v,48,L"%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,st.wMilliseconds);
                        r->meta[4+i]=v;
                    }
                    if(!i)r->meta[8]=L"complete";
                    if(g.cells[7]){
                        size_t at=wcslen(r->modes);
                        swprintf(r->modes+at,64-at,L"%ls%ls",at?L" / ":L"",g.cells[7]);r->meta[7]=r->modes;
                    }
                    if(!g.cells[5] || !wcscmp(g.cells[5],L"0"))r->meta[8]=L"partial";
                }
                hist_grid_free(&g);
            }
        }
        if(r->filtered){q.directory=r->dir;q.search=r->search;}
    }else if(r->filtered){q.a=r->only;q.volume=r->volume;q.path=r->match;}
    q.order=r->order;
    if(!rc && !rp_stopped(r))rc=hist_stream(h,r->table,&q,history_row,r,&e);
    hist_grid_free(&g);if(h)hist_close(h);
    if(rc && !rp_stopped(r))r->error=ERROR_READ_FAULT;
    return !r->error;
}
/* The scan gate pins the same inventory for the complete write. Identifiers
   in a hidden export are local row references, never names or path hashes. */
static bool insight_rows(Report *r)
{
    const SmSet *set=&r->insights->display;
    const DsvmSemantic *s=&set->result;
    const DsvmAnalysis *a=&set->inventory;
    if(!set->ready||s->count!=a->count||s->count!=r->inventory->data.count)return false;
    const wchar_t *cols[]={L"row",L"path",L"logical_bytes",L"charged_bytes",L"mode",L"summary",
        L"type",L"type_state",L"type_basis",L"format",L"format_state",L"format_basis",
        L"location",L"location_state",L"location_basis",L"purpose",L"purpose_state",L"purpose_basis",
        L"detail",L"detail_state",L"detail_basis",L"file_owner",L"owner_state",L"owner_basis",
        L"module",L"module_state",L"module_basis",L"location_id",L"owner_id",L"module_id",
        L"conflicts",L"support",L"needs",L"checked_flags",L"suffix_hint",L"directory_word_hint",L"store_entry_type",L"engine_check",L"catalog_note",
        L"layout_hint",L"layout_scope",L"layout_rule",L"layout_evidence",L"allocation_state",L"membership_state"};
    if(!rp_columns(r,cols,ARRAYSIZE(cols)))return false;
    for(size_t j=0;j<r->semantic_count;j++){
        if((j&127u)==0&&rp_stopped(r))return false;
        uint32_t i=r->semantic_ids?r->semantic_ids[j]:(uint32_t)j;
        if(i>=s->count)return false;
        const SemFile *f=s->rows+i;
        const DsvmFile *item=&a->entries[i].file;
        const wchar_t *v[ARRAYSIZE(cols)]={0};
        wchar_t n[10][32]={{0}},text[600]={0};
        swprintf(n[0],32,L"%u",i+1);v[0]=n[0];v[1]=r->hide?NULL:ex_path(item->path);
        swprintf(n[1],32,L"%llu",item->logical_bytes);v[2]=n[1];
        swprintf(n[2],32,L"%llu",sem_charge(a,i));v[3]=n[2];
        v[4]=f->assessed==SEM_BASIC?L"basic":f->assessed==SEM_SMART?L"smart":L"deep";
        if(!r->hide){sem_description(s,f,r->chinese,text,ARRAYSIZE(text));v[5]=text;}
        unsigned conflicts=0;
        for(unsigned k=0;k<SL_COUNT+2;k++){
            SemFact fact=k<SL_COUNT?f->facts[k]:(k==SL_COUNT?f->owner_fact:f->module_fact);
            if(sem_conflict(fact))conflicts|=1u<<k;
            unsigned at=6+k*3;
            if(k<SL_COUNT){
                if(k==SL_SCOPE&&r->hide)v[at]=sem_group_name(fact.value,r->chinese);
                else v[at]=sem_fact_name(s,f,k,r->chinese);
            }else if(!r->hide)v[at]=sem_relation_name(s,fact,r->chinese);
            v[at+1]=sem_conflict(fact)?L"conflict":sem_known(fact)?L"checked":sem_trust(fact)==ST_LIKELY?L"inferred":
                sem_trust(fact)==ST_HINT?L"hint":L"unresolved";
            v[at+2]=sem_basis_name(fact.basis,r->chinese);
        }
        swprintf(n[3],32,L"%u",f->scope);v[27]=n[3];
        swprintf(n[4],32,L"%u",(unsigned)f->owner_fact.value);v[28]=n[4];
        swprintf(n[5],32,L"%u",(unsigned)f->module_fact.value);v[29]=n[5];
        swprintf(n[6],32,L"%u",conflicts);v[30]=n[6];
        v[31]=sem_special(f,r->chinese);v[32]=sem_need(f,r->chinese);
        swprintf(n[7],32,L"%u",f->checks);v[33]=n[7];v[34]=sem_suffix_hint(f->public_hint,r->chinese);
        v[35]=sem_directory_hint(f->directory_hint,r->chinese);v[36]=sem_store_kind(f->store_kind,r->chinese);v[37]=sem_engine_note(f,r->chinese);
        v[38]=sem_catalog_note(s,f,r->chinese);
        wchar_t rule[64];
        if(f->layout_rule&&!r->hide){
            v[39]=sem_layout_label(s,f->layout_rule,r->chinese);
            v[40]=sem_layout_location(s,f)?L"location_only":L"candidate";
            swprintf(rule,ARRAYSIZE(rule),L"%hs",sem_layout_id(s,f->layout_rule));v[41]=rule;
            v[42]=sem_layout_basis(s,f->layout_rule,r->chinese);
        }
        v[43]=sem_allocation_text(sem_allocation(a,i),r->chinese);
        v[44]=sem_attribution_text(sem_attribution(f),r->chinese);
        if(!rp_row(r,cols,v,ARRAYSIZE(v)))return false;
    }
    return !rp_stopped(r);
}
bool rp_data(Report *r)
{
    switch(r->type){
    case RP_SEMANTIC:return r->insights&&insight_rows(r);
    case RP_VOLUMES:return volumes(r);
    case RP_TASKS:return task_rows(r);
    case RP_CACHE:return cache_rows(r);
    case RP_HISTORY:case RP_CHANGES:return history_rows(r);
    default:return projected(r);
    }
}
