#include "index_ui.h"
#include "automation_ui.h"
#include <string.h>

const wchar_t *ex_word(const App *a,const wchar_t *zh,const wchar_t *en)
{
    return (a->prefs.language==1 || (!a->prefs.language && PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE))?zh:en;
}
bool ex_init(App *a)
{
    Browser *b=calloc(1,sizeof(*b));if(!b) return false;
    a->browser=b;b->hwnd=a->hwnd;InitializeSRWLock(&b->lock);
    for(int i=0;i<3;i++) {
        ViewRequest *v=&b->views[i];v->page=i+1;v->directory=v->group=SIZE_MAX;
        v->filter.asc=false;v->filter.sort=i==0?2:1;v->allocationMap=i==0;
        if(i==1){memcpy(v->filter.size,L"100MiB",sizeof(L"100MiB"));v->filter.minimum=100ULL<<20;}
        memcpy(v->filter.limit,L"0",sizeof(L"0"));
    }
    return true;
}
bool ex_busy(const App *a) {return a->browser && a->browser->thread;}
void ex_cancel(App *a) {if(ex_busy(a)) SetEvent(a->browser->event);}
static void signal_ui(Browser *b)
{
    if(!InterlockedExchange(&b->queued,1)) PostMessageW(b->hwnd,EX_NOTIFY,0,0);
}
static bool progress(const DsvmTaskProgress *p,const wchar_t *path,void *ctx)
{
    Browser *b=ctx;
    if(WaitForSingleObject(b->event,0)!=WAIT_TIMEOUT) return false;
    ULONGLONG now=GetTickCount64();
    if(now-b->tick>=90 || p->phase!=b->status.counts.phase) {
        AcquireSRWLockExclusive(&b->lock);b->status.counts=*p;
        if(path) gui_copy(b->status.path,path,1024);
        ReleaseSRWLockExclusive(&b->lock);b->tick=now;signal_ui(b);
    }
    return true;
}
static void issue(const wchar_t *path,const wchar_t *operation,DWORD error,void *ctx)
{
    Browser *b=ctx;(void)operation;
    AcquireSRWLockExclusive(&b->lock);
    if(!*b->status.issuePath) {b->status.code=error;gui_copy(b->status.issuePath,path,1024);}
    ReleaseSRWLockExclusive(&b->lock);
}
static DsvmPhase analyze(Browser *b,Inventory *s)
{
    wchar_t *copy=_wcsdup(s->scope);size_t n=1;
    if(!copy) {s->data.error=ERROR_OUTOFMEMORY;return DSVM_ERROR;}
    for(const wchar_t *p=copy;*p;p++) if(*p==L'\n') n++;
    const wchar_t **roots=calloc(n,sizeof(*roots));DsvmPhase phase=DSVM_ERROR;
    if(roots) {
        n=0;wchar_t *p=copy;
        while(*p) {
            while(*p==L'\r'||*p==L'\n') p++;
            if(!*p) break;
            roots[n++]=p;while(*p && *p!=L'\r' && *p!=L'\n') p++;
            if(*p) *p++=0;
        }
        DsvmTaskOptions opts={0};opts.deep=true;opts.parallel_metadata=true;opts.duplicates=s->verified;
        opts.context=b;opts.issue=issue;opts.progress=progress;opts.rules_file=*b->rules?b->rules:NULL;
        phase=ix_scan(roots,n,&opts,&b->index,&s->data);free(roots);
    } else s->data.error=ERROR_OUTOFMEMORY;
    free(copy);return phase;
}
static DWORD WINAPI work(void *ctx)
{
    Browser *b=ctx;
    if(b->scan) {
        Inventory *s=&b->incoming;s->scope=b->runScope;b->runScope=NULL;s->verified=b->origin==3;
        GetLocalTime(&s->at);DsvmPhase phase=analyze(b,s);s->status=b->status;
        if(phase==DSVM_DONE || phase==DSVM_INCOMPLETE) {
            DWORD err=ex_index(s);if(err) {s->data.error=err;phase=DSVM_ERROR;}
        }
        s->data.progress.phase=phase;s->status=b->status;s->status.counts=s->data.progress;
        if(!s->status.code) s->status.code=s->data.error;
    } else b->result.error=ex_project(b,&b->cache,&b->request,&b->result);
    signal_ui(b);return 0;
}
static bool start(App *a,bool scan)
{
    Browser *b=a->browser;if(!b || b->thread || a->closing || a->job.thread) return false;
    if(scan && !am_lock(a,true))return false;
    b->invalidated=false;b->scan=scan;b->origin=a->page;b->status=(Snapshot){0};b->tick=0;
    b->status.counts.phase=scan?DSVM_SCANNING:DSVM_FILTERING;
    b->event=CreateEventW(NULL,TRUE,FALSE,NULL);
    b->index=im_request(a,b->event);
    if(b->event) b->thread=CreateThread(NULL,0,work,b,0,NULL);
    if(!b->thread) {
        DWORD err=GetLastError();if(scan)am_unlock(a);if(b->event) CloseHandle(b->event);b->event=NULL;
        a->banner=T_scanError;swprintf(a->notice,1024,L"%ls (%lu)",tr(a,T_scanError),err);return false;
    }
    return true;
}
bool ex_scan(App *a)
{
    Browser *b=a->browser;if(!b || !b->scope || !*b->scope || hu_saving(a) || ex_busy(a)||a->job.thread) return false;
    b->runInsights=false;
    b->runScope=_wcsdup(b->scope);if(!b->runScope) return false;
    if(swprintf(b->rules,32768,L"%ls\\config\\classification.rules",a->baseDir)<0) {free(b->runScope);b->runScope=NULL;return false;}
    if(GetFileAttributesW(b->rules)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND) *b->rules=0;
    if(start(a,true)) return true;
    free(b->runScope);b->runScope=NULL;return false;
}
void ex_query(App *a)
{
    Browser *b=a->browser;
    if(!b || b->modal || a->page<1 || a->page>3 || ex_busy(a) || a->closing || a->job.thread) return;
    Inventory *s=&b->cache;
    if(!b->scope || !s->scope || wcscmp(b->scope,s->scope) || s->stale ||
       (s->data.progress.phase!=DSVM_DONE && s->data.progress.phase!=DSVM_INCOMPLETE) || (a->page==3&&!s->verified)) return;
    Projection *p=b->pages+a->page-1;if(p->ready) return;
    b->request=b->views[a->page-1];start(a,false);
}
static void clear_pages(Browser *b)
{
    b->resume=0;
    for(int i=0;i<3;i++) {
        ex_projection_free(b->pages+i);b->views[i].directory=b->views[i].group=SIZE_MAX;
    }
}
static void retire(Browser *b,const Inventory *next)
{
    b->cache.insightsPending=false;
    if(b->parked.scope && next->scope && !wcscmp(b->parked.scope,next->scope))ex_inventory_free(&b->parked);
    if(!b->cache.scope || b->cache.stale || !next->scope || !wcscmp(b->cache.scope,next->scope) ||
       b->cache.data.count>50000){ex_inventory_free(&b->cache);return;}
    ex_inventory_free(&b->parked);b->parked=b->cache;b->cache=(Inventory){0};
}
bool ex_restore(App *a,const wchar_t *scope)
{
    Browser *b=a->browser;
    if(recent_busy(a) || !scope || !b || b->thread || b->modal || a->job.thread || hu_saving(a) || a->report ||
       !b->parked.scope || b->parked.stale || wcscmp(scope,b->parked.scope) || (b->cache.scope && !wcscmp(scope,b->cache.scope)))return false;
    b->cache.insightsPending=b->parked.insightsPending=false;
    clear_pages(b);Inventory old=b->cache;b->cache=b->parked;b->parked=old;
    if(b->cache.branches && b->cache.first!=SIZE_MAX && b->cache.branches[b->cache.first].sibling==SIZE_MAX)
        b->views[0].directory=b->cache.first;
    a->history->hidden=false;a->history->lastSaved=0;return true;
}
void ex_take_overview(App *a,Inventory *s)
{
    Browser *b=a->browser;
    if(!s)return;
    if(b && !b->thread) {
        wchar_t *scope=_wcsdup(s->scope);
        if(scope) {
            clear_pages(b);retire(b,s);b->cache=*s;*s=(Inventory){0};
            free(b->scope);b->scope=scope;
            if(b->cache.branches && b->cache.first!=SIZE_MAX && b->cache.branches[b->cache.first].sibling==SIZE_MAX)b->views[0].directory=b->cache.first;
            if(!a->closing && !b->cache.restored && !b->cache.owners)hu_new_scan(a);
            ex_query(a);
        }
    }
    ex_inventory_free(s);free(s);
}
bool ex_collect(App *a)
{
    Browser *b=a->browser;
    if(!b || b->modal || !b->thread || WaitForSingleObject(b->thread,0)!=WAIT_OBJECT_0) return false;
    CloseHandle(b->thread);CloseHandle(b->event);b->thread=b->event=NULL;
    if(b->scan) {
        am_unlock(a);
        clear_pages(b);retire(b,&b->incoming);
        b->cache=b->incoming;b->incoming=(Inventory){0};
        b->cache.stale=b->invalidated;
        b->cache.insightsPending=b->runInsights&&!b->invalidated&&!a->prefs.skipInsights&&!a->closing;
        b->runInsights=false;
        if(b->cache.data.dir_count && b->cache.branches && b->cache.first!=SIZE_MAX && b->cache.branches[b->cache.first].sibling==SIZE_MAX)
            b->views[0].directory=b->cache.first;
        summary_observe(a,&b->cache);recent_save(a,false);if(!a->closing && !b->cache.restored && !b->cache.owners)hu_new_scan(a);
    } else {
        Projection *p=b->pages+b->origin-1;ex_projection_free(p);*p=b->result;p->ready=true;b->result=(Projection){0};
        if(b->resume==b->origin){
            if(b->resumeOffset<p->count)p->offset=b->resumeOffset;
            if(b->resumeSelection<=p->count)p->selection=b->resumeSelection;
            b->resume=0;
        }
    }
    ex_query(a);return true;
}
void ex_mark_stale(App *a)
{
    Browser *b=a->browser;if(!b)return;
    b->cache.stale=b->parked.stale=true;
    b->cache.insightsPending=b->parked.insightsPending=false;
    if(b->thread && b->scan){b->invalidated=true;ex_cancel(a);}
}
void ex_release(App *a)
{
    Browser *b=a->browser;if(!b)return;
    if(b->thread) {ex_cancel(a);WaitForSingleObject(b->thread,INFINITE);CloseHandle(b->thread);CloseHandle(b->event);}
    clear_pages(b);ex_projection_free(&b->result);ex_inventory_free(&b->parked);ex_inventory_free(&b->cache);ex_inventory_free(&b->incoming);
    free(b->scope);free(b->runScope);free(b);a->browser=NULL;
}
