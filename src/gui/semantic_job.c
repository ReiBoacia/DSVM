#include "hub.h"
#include "semantic_ui.h"
#include "automation_ui.h"
#include <string.h>
#include <shlwapi.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
bool sm_busy(const App *a){return a->sem&&a->sem->thread;}
bool sm_background(const App *a){return sm_busy(a)&&a->sem->background;}
bool sm_active(const App *a){return a->product&&a->product->panel==SM_OPEN&&a->sem;}
static void free_set(SmSet *s)
{
    for(int k=0;k<26;++k)rc_slices_free(&s->pending[k]);
    rc_ledger_free(&s->ledger);
    dsvm_semantic_free(&s->result);ex_data_release(&s->inventory,&s->owners);
    if(s->browse){ex_inventory_free(s->browse);free(s->browse);}
    free(s->scope);*s=(SmSet){0};
}
static void free_view(SmView *v)
{
    free(v->ids);free(v->buckets);*v=(SmView){0};
}
void sm_cancel(App *a)
{
    if(sm_busy(a)){a->sem->cancelling=true;SetEvent(a->sem->stop);}
}
static void close_handles(App *a)
{
    SemPanel *p=a->sem;
    CloseHandle(p->thread);p->thread=NULL;CloseHandle(p->stop);p->stop=NULL;
    if(!p->searching)am_unlock(a);
}
void sm_free(App *a)
{
    if(a->report&&a->report->type==RP_SEMANTIC)rp_release(a);
    SemPanel *p=a->sem;if(!p)return;
    if(p->thread){sm_cancel(a);WaitForSingleObject(p->thread,INFINITE);close_handles(a);}
    free_view(&p->view);free_view(&p->next);free_set(&p->display);free_set(&p->incoming);
    free(p->scope);free(p);a->sem=NULL;
}
static bool stopped(const SemPanel *p){return WaitForSingleObject(p->stop,0)!=WAIT_TIMEOUT;}
static bool scanning(const DsvmTaskProgress *progress,const wchar_t *unused,void *ctx)
{
    SemPanel *p=ctx;(void)unused;
    if(stopped(p))return false;
    ULONGLONG now=GetTickCount64();
    if(now-p->last>=60){
        AcquireSRWLockExclusive(&p->state_lock);p->scan=*progress;
        ReleaseSRWLockExclusive(&p->state_lock);p->last=now;
    }
    return true;
}
static bool observing(const SemProgress *progress,void *ctx)
{
    SemPanel *p=ctx;
    if(stopped(p))return false;
    AcquireSRWLockExclusive(&p->state_lock);
    p->identifying=true;p->progress=*progress;p->scan=p->incoming.inventory.progress;
    ReleaseSRWLockExclusive(&p->state_lock);
    return true;
}
void sm_status(App *a,DsvmTaskProgress *scan,SemProgress *progress,bool *identifying)
{
    SemPanel *p=a->sem;
    AcquireSRWLockShared(&p->state_lock);
    *scan=p->scan;*progress=p->progress;*identifying=p->identifying;
    ReleaseSRWLockShared(&p->state_lock);
}
static DWORD fresh(SemPanel *p)
{
    SmSet *s=&p->incoming;
    const wchar_t *roots[64];size_t n=0;
    wchar_t *copy=_wcsdup(s->scope);if(!copy)return ERROR_OUTOFMEMORY;
    for(wchar_t *q=copy;*q;){
        q+=wcsspn(q,L"\r\n");if(!*q)break;
        if(n>=64){free(copy);return ERROR_TOO_MANY_NAMES;}
        roots[n++]=q;q+=wcscspn(q,L"\r\n");if(*q)*q++=0;
    }
    if(!n){free(copy);return ERROR_BAD_PATHNAME;}
    DsvmTaskOptions scan={0};scan.deep=true;scan.parallel_metadata=true;
    scan.progress=scanning;scan.context=p;
    DsvmPhase phase=dsvm_analyze(roots,n,&scan,&s->inventory);
    s->scan_ms=GetTickCount64()-p->start;free(copy);
    if(stopped(p)||phase==DSVM_STOPPED)return ERROR_CANCELLED;
    if(phase!=DSVM_DONE&&phase!=DSVM_INCOMPLETE)return s->inventory.error?s->inventory.error:ERROR_GEN_FAILURE;
    s->partial=phase==DSVM_INCOMPLETE;
    return 0;
}
/* Index the same scan for the directory list/map. The explorer can release or
   replace its view while a worker still uses the immutable inventory. */
static DWORD analyze(SemPanel *p)
{
    SmSet *s=&p->incoming;
    if(!s->borrowed){DWORD err=fresh(p);if(err)return err;}
    else s->partial=s->inventory.progress.phase==DSVM_INCOMPLETE;
    SemOptions opt={0};opt.mode=p->mode;opt.accelerator=p->cpuOnly?SEM_CPU:SEM_AUTO;opt.progress=observing;opt.context=p;
    opt.focus_file=s->focus_file;opt.focus_dir=s->focus_dir;opt.focus=s->focus;
    if(s->focus_file||s->focus_dir)opt.mode=SEM_DEEP;
    SemHistory h={&p->display.inventory,&p->display.result};
    if(p->display.ready)opt.history=&h;
    opt.deadline=p->start+(opt.mode==SEM_DEEP?900000u:600000u);
    DWORD e=dsvm_semantic(&s->inventory,&opt,&s->result);if(e)return e;
    if(stopped(p))return ERROR_CANCELLED;
    rc_ledger_build(s,p->stop);
    rc_slices_build(s,p->stop);
    if(stopped(p))return ERROR_CANCELLED;
    if(!s->borrowed){
        Inventory *b=calloc(1,sizeof(*b));if(!b)return ERROR_OUTOFMEMORY;
        s->browse=b;b->scope=_wcsdup(s->scope);
        if(!b->scope||!ex_data_share(&b->data,&b->owners,&s->inventory,&s->owners))return ERROR_OUTOFMEMORY;
        b->status.counts=s->inventory.progress;b->status.code=s->inventory.error;
        GetLocalTime(&b->at);e=ex_index(b);if(e)return e;
    }
    return 0;
}
static DWORD WINAPI process(void *ctx)
{
    SemPanel *p=ctx;
    DWORD err=p->searching?0:analyze(p);
    if(!err)err=sm_filter_rows(p);
    if(!p->searching)p->incoming.total_ms=GetTickCount64()-p->start;
    p->result_code=err;
    PostMessageW(p->hwnd,SM_NOTIFY,0,0);return err;
}
static void reset_pos(SemPanel *p){p->offset=p->picked=0;p->wheel=0;}
static SmFilter clean(void)
{
    SmFilter f={0};f.role=-1;return f;
}
static bool set_scope(SemPanel *p,const wchar_t *scope)
{
    if(!scope||!*scope||p->thread)return false;
    wchar_t *copy=_wcsdup(scope);if(!copy){p->error=ERROR_OUTOFMEMORY;return false;}
    free(p->scope);p->scope=copy;return true;
}
enum {FRESH,CURRENT,TARGET_FILE,TARGET_DIR,AUTOMATIC};
static void launch(App *a,const SmFilter *spec,int how,uint32_t index)
{
    SemPanel *p=a->sem;
    if(!p||p->thread||a->closing)return;
    p->background=how==AUTOMATIC;
    if(p->background)how=CURRENT;
    bool focus=how==TARGET_FILE||how==TARGET_DIR;
    if(!spec){
        if(focus&&(!p->display.ready||!set_scope(p,p->display.scope)))return;
        if(how==CURRENT&&(!sm_can_use(a)||!set_scope(p,a->browser->cache.scope)))return;
        if(!p->scope||!*p->scope||a->job.thread||ex_busy(a)||recent_busy(a)||!am_lock(a,!p->background)){
            p->error=ERROR_BUSY;return;
        }
        SmSet *s=&p->incoming;
        s->scope=_wcsdup(p->scope);s->focus_file=how==TARGET_FILE;s->focus_dir=how==TARGET_DIR;s->focus=index;
        if(how==CURRENT){
            Inventory *b=&a->browser->cache;
            s->borrowed=ex_data_share(&s->inventory,&s->owners,&b->data,&b->owners);
        }else if(focus)
            s->borrowed=ex_data_share(&s->inventory,&s->owners,&p->display.inventory,&p->display.owners);
        if(!s->scope||(how!=FRESH&&!s->borrowed)){
            free_set(s);am_unlock(a);p->error=ERROR_OUTOFMEMORY;return;
        }
    }
    if(!spec&&a->browser)a->browser->cache.insightsPending=false;
    p->scan=(DsvmTaskProgress){0};p->progress=(SemProgress){0};p->identifying=false;
    p->cpuOnly=a->prefs.cpuOnly;
    p->zh=*W("中","en")==L'中';p->dragging=false;
    p->searching=spec!=NULL;p->cancelling=false;p->next.spec=spec?*spec:clean();
    if(how==TARGET_DIR)p->next.spec.directory=index+1;
    p->start=GetTickCount64();p->last=0;p->result_code=p->error=0;
    p->stop=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(p->stop)p->thread=CreateThread(NULL,0,process,p,0,NULL);
    if(!p->thread){
        p->error=GetLastError();
        if(p->stop){CloseHandle(p->stop);p->stop=NULL;}
        free_set(&p->incoming);if(!spec)am_unlock(a);
    }else PostMessageW(a->hwnd,SM_NOTIFY,0,0);
}
static void run(App *a,const SmFilter *q){launch(a,q,FRESH,0);}
static bool publish(App *a)
{
    SmSet *s=&a->sem->display;
    if(!s->browse||a->closing||ex_busy(a)||!a->browser||a->browser->modal||a->job.thread||
       recent_busy(a)||hu_saving(a)||a->report)return false;
    Inventory *b=s->browse;s->browse=NULL;
    summary_observe(a,b);
    ex_take_overview(a,b);
    rc_slices_attach(a);
    return sm_same(a);
}
bool sm_poll(App *a)
{
    SemPanel *p=a->sem;if(!p)return false;
    if(!p->thread)return p->display.browse&&publish(a);
    if(WaitForSingleObject(p->thread,0)!=WAIT_OBJECT_0){
        if(p->background&&a->browser&&a->browser->cache.stale&&!p->cancelling)sm_cancel(a);
        return sm_active(a)||(p->background&&a->page<=3);
    }
    close_handles(a);
    if(p->background&&(!a->browser||a->browser->cache.stale||
       p->incoming.owners!=a->browser->cache.owners))p->cancelling=true;
    p->error=p->cancelling?ERROR_CANCELLED:p->result_code;
    if(!p->searching&&(p->mode==SEM_DEEP||p->incoming.focus_dir||p->incoming.focus_file))rc_last(a,p);
    if(!p->error){
        if(!p->searching){
            if(p->incoming.borrowed&&p->incoming.owners==p->display.owners){
                p->incoming.browse=p->display.browse;p->display.browse=NULL;
            }
            rc_invalidate(a,true);
            free_set(&p->display);p->display=p->incoming;p->incoming=(SmSet){0};
            p->display.ready=true;p->ascending=false;p->more=false;p->prior=false;
            p->display.generation=++a->hub.generation;
            if(!publish(a))rc_slices_attach(a);
        }else if(p->next.spec.dimension!=p->view.spec.dimension||p->next.spec.by_name!=p->view.spec.by_name)
            p->ascending=false;
        free_view(&p->view);p->view=p->next;p->next=(SmView){0};reset_pos(p);
        if(!p->searching&&p->display.focus_file)for(size_t i=0;i<p->view.count;i++){
            if(p->view.ids[i]==p->display.focus){p->picked=i;p->offset=i;break;}
        }
    }
    free_view(&p->next);free_set(&p->incoming);p->searching=p->cancelling=false;
    if(sm_active(a)&&!a->dialog){a->scroll=0;a->focus=p->display.ready?SM_FILTER:SM_START;a->hot=a->pressed=-1;}
    return true;
}
static bool installed(const App *a,const wchar_t *relative)
{
    wchar_t *file=calloc(32768,sizeof(wchar_t));if(!file)return false;
    DWORD attr=INVALID_FILE_ATTRIBUTES;
    if(swprintf(file,32768,L"%ls\\%ls",a->baseDir,relative)>0)attr=GetFileAttributesW(file);
    free(file);
    return attr!=INVALID_FILE_ATTRIBUTES&&!(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
void rc_probe_pack(App *a)
{
    a->hub.packChecked=true;
    a->hub.hasPack=installed(a,L"DSVM-Reason.exe")&&installed(a,L"packs\\lrm\\model.gguf")&&
        installed(a,L"packs\\lrm\\adapter.gguf")&&installed(a,L"packs\\lrm\\llama.dll");
}
static void detect_packs(App *a)
{
    SemPanel *p=a->sem;
    p->has_kb=installed(a,L"packs\\knowledge\\semantics.sqlite");
    p->has_so=installed(a,L"packs\\so\\model.bin");
    rc_probe_pack(a);p->has_lrm=a->hub.hasPack;
}
static bool ensure_panel(App *a)
{
    if(!a->sem){
        a->sem=calloc(1,sizeof(*a->sem));
        if(!a->sem){a->banner=T_scanError;gui_redraw(a);return false;}
        a->sem->mode=SEM_SMART;a->sem->shown=15;a->sem->hwnd=a->hwnd;
        a->sem->view.spec.role=-1;InitializeSRWLock(&a->sem->state_lock);
    }
    return true;
}
/* Triggered once per explicit, foreground scan. Never turn a restored record
   or an automated inventory refresh into a new content read. The cache and
   the background thread each own a reference to the same immutable rows. */
bool sm_auto_poll(App *a)
{
    Browser *b=a->browser;
    if(!b||!b->cache.insightsPending)return false;
    Inventory *s=&b->cache;
    if(a->closing||a->prefs.skipInsights||s->stale||s->restored||!s->data.count||
       !b->scope||!s->scope||wcscmp(b->scope,s->scope)||
       (s->data.progress.phase!=DSVM_DONE&&s->data.progress.phase!=DSVM_INCOMPLETE)){
        s->insightsPending=false;return false;
    }
    if(a->scanGate||a->dialog||b->modal||a->report||hu_saving(a)||!sm_can_use(a))return false;
    s->insightsPending=false;
    if(sm_same(a)||!ensure_panel(a))return false;
    SemPanel *p=a->sem;
    if(sm_active(a)&&p->scope&&wcscmp(p->scope,s->scope))return false;
    detect_packs(a);
    launch(a,NULL,AUTOMATIC,0);
    return true;
}
static void open_semantic(App *a)
{
    if(!ensure_panel(a))return;
    SemPanel *p=a->sem;
    if(!p->scope&&!p->thread){
        const wchar_t *scope=a->page>=1&&a->page<=3?a->browser->scope:NULL;
        if(!a->page&&a->detail>=0&&a->detail<26){
            scope=a->results[a->detail].scope;
            if(!scope&&a->present[a->detail])scope=a->volumes[a->detail].root;
        }
        if(scope&&*scope)p->scope=_wcsdup(scope);
    }
    detect_packs(a);
    if(a->product->panel!=SM_OPEN){
        if(!a->product->panel)a->product->scroll=a->scroll;
        a->product->previous=a->product->panel==PR_TASKS?0:a->product->panel;
        a->product->panel=SM_OPEN;
    }
    a->scroll=0;a->hot=a->pressed=-1;a->focus=p->thread?SM_CANCEL:p->scope?SM_START:SM_PICK;
    gui_redraw(a);
}
static size_t mapped(const SemPanel *p,size_t pos){return p->ascending?p->view.count-1-pos:pos;}
uint32_t sm_id(const SemPanel *p,size_t pos)
{
    return p->view.ids&&pos<p->view.count?p->view.ids[mapped(p,pos)]:UINT32_MAX;
}
static size_t last_top(const SemPanel *p){return p->view.count>p->shown?p->view.count-p->shown:0;}
/* Recompute the hit map every frame but only repaint pixels affected by
   movement of this list. A tooltip, a hot control outside it, missing
   geometry, a pending scan or an outer scroll invalidates the full panel. */
bool sm_scroll_band(const App *a,RECT *rect)
{
    const SemPanel *p=a->sem;
    if(!p||!a->product||a->product->panel!=SM_OPEN||p->thread||!p->display.ready||
       p->more||a->dialog||a->scroll||a->product->hover||p->track_h<=0||
       (a->hot>=0&&a->hot!=SM_TRACK&&(a->hot<SM_ROW||a->hot>=SM_END)))return false;
    for(size_t k=0;k<a->hitCount;k++){
        const Hit *hit=a->hits+k;
        if(hit->id!=SM_ROW)continue;
        RECT rc;
        if(!GetClientRect(a->hwnd,&rc))return false;
        rc.left=hit->rect.left-gui_scale(a,8);
        rc.top=hit->rect.top-gui_scale(a,8);
        if(rc.left<0||rc.top<1||rc.top>=rc.bottom||rc.left>=rc.right)return false;
        *rect=rc;
        return true;
    }
    return false;
}
static void position(App *a,size_t n)
{
    SemPanel *p=a->sem;
    if(!p->shown||!p->view.count)return;
    p->offset=n>last_top(p)?last_top(p):n;
    if(p->picked<p->offset)p->picked=p->offset;
    if(p->picked>=p->offset+p->shown)p->picked=p->offset+p->shown-1;
    if(a->focus>=SM_ROW&&a->focus<SM_END)a->focus=SM_ROW+(int)(p->picked-p->offset);
    RECT r;
    bool partial=sm_scroll_band(a,&r);
    a->hot=-1;InvalidateRect(a->hwnd,partial?&r:NULL,FALSE);
}
bool sm_wheel(App *a,int delta)
{
    if(a->dialog||!sm_active(a)||sm_busy(a)||!a->sem->display.ready||a->sem->more)return false;
    SemPanel *p=a->sem;if(!last_top(p))return false;
    if((delta>0&&a->scroll)||(delta<0&&a->scroll<a->scrollMax&&p->offset>=last_top(p)))return false;
    p->wheel+=delta;int steps=p->wheel/WHEEL_DELTA;p->wheel%=WHEEL_DELTA;
    if(steps){
        int64_t pos=(int64_t)p->offset-(int64_t)steps*3;
        position(a,pos>0?(size_t)pos:0);
    }
    return true;
}
bool sm_track(App *a,UINT msg,int y)
{
    SemPanel *p=a->sem;if(!p)return false;
    if(msg==WM_CAPTURECHANGED){p->dragging=false;return false;}
    if(!sm_active(a)||a->dialog||p->thread||!p->view.count||
       (msg==WM_LBUTTONDOWN?a->pressed!=SM_TRACK:!p->dragging))return false;
    int span=p->track_h-p->thumb_h;if(span<1||!last_top(p))return false;
    int py=MulDiv(y,96,(int)a->dpi)-p->track_y;
    if(msg==WM_LBUTTONDOWN){
        int top=(int)(p->offset*(size_t)span/last_top(p));
        p->grab=py>=top&&py<top+p->thumb_h?py-top:p->thumb_h/2;
        p->dragging=true;SetCapture(a->hwnd);
    }
    py-=p->grab;if(py<0)py=0;if(py>span)py=span;
    position(a,((size_t)py*last_top(p)+(size_t)span/2)/(size_t)span);
    if(msg==WM_LBUTTONUP){p->dragging=false;a->pressed=-1;ReleaseCapture();}
    return true;
}
void sm_focus(App *a,bool dir,uint32_t i)
{
    if(!a->sem||!a->sem->display.ready||sm_busy(a)||sm_previous(a))return;
    SemPanel *p=a->sem;
    if(i>=(dir?p->display.result.dir_count:p->display.result.count))return;
    open_semantic(a); /* A focused check is deep without changing the next drive scan. */
    launch(a,NULL,dir?TARGET_DIR:TARGET_FILE,i);
    gui_redraw(a);
}
static void drill(App *a,size_t pos)
{
    SemPanel *p=a->sem;SmFilter spec=p->view.spec;
    const SmBucket *b=p->view.buckets+mapped(p,pos);
    p->previous=spec;p->prior=true;
    spec.dimension=SM_FILES;spec.by_name=false;
    switch(p->view.spec.dimension){
    case SM_GROUPS:
        spec.group=b->key+1;
        if(b->key==SG_APP||b->key==SG_GAME||b->key==SG_PLATFORM)spec.dimension=SM_PROGRAMS;
        if(b->key==SG_USER||b->key==SG_APPDATA)spec.dimension=SM_USES;
        break;
    case SM_TYPES:spec.type=b->key+1;break;
    case SM_USES:spec.role=(int)b->key;break;
    case SM_DETAILS:spec.detail=b->key+1;break;
    case SM_ATTRIBUTION:spec.attribution=b->key+1;break;
    case SM_PROGRAMS:spec.app=b->key+1;break;
    case SM_OWNERS:spec.owner=b->key+1;break;
    case SM_MODULES:spec.module=b->key+1;break;
    case SM_STORES:spec.platform=b->key+1;if(b->key)spec.dimension=SM_PROGRAMS;break;
    default:return;
    }
    run(a,&spec);
}
static void tree(App *a)
{
    SemPanel *p=a->sem;Browser *b=a->browser;
    if(!sm_same(a)||!b||ex_busy(a))return;
    uint32_t i=sm_id(p,p->picked);
    size_t dir=i<p->display.result.count?b->cache.data.entries[i].directory:
        p->view.spec.directory?p->view.spec.directory-1:b->views[0].directory;
    wchar_t *copy=_wcsdup(b->cache.scope);if(!copy)return;
    free(b->scope);b->scope=copy;
    a->hub.view.files=1;
    b->views[0].directory=dir;ex_projection_free(b->pages);
    gui_action(a,NAV+1);
}
static void from_page(App *a,int id)
{
    Browser *b=a->browser;
    if(id==SM_RECHECK){
        if(!b||!b->cache.scope||!b->cache.restored||ex_busy(a)||sm_busy(a)||a->closing)return;
        open_semantic(a);
        if(a->sem&&set_scope(a->sem,b->cache.scope)){
            launch(a,NULL,FRESH,0);
        }
        return;
    }
    if(id==SM_USE_CACHE){
        if(!sm_can_use(a))return;
        open_semantic(a);if(a->sem)launch(a,NULL,CURRENT,0);return;
    }
    SemPanel *p=a->sem;if(!p||!p->display.ready||sm_busy(a))return;
    SmFilter q=clean();
    if(id>=SM_CARD&&id<SM_CARD+SG_COUNT){
        q.group=(uint32_t)(id-SM_CARD)+1;
        q.dimension=q.group==SG_USER+1||q.group==SG_APPDATA+1?SM_USES:
            q.group==SG_APP+1||q.group==SG_GAME+1||q.group==SG_PLATFORM+1?SM_PROGRAMS:SM_FILES;
    }else if(id==SM_REVIEW)q.filter=SM_UNKNOWN;
    else if(id==SM_APPS)q.dimension=SM_PROGRAMS;
    else if(id==SM_OVERVIEW)q.dimension=SM_GROUPS;
    else if(id>=SM_DIM&&id<SM_DIM+SM_NDIM)q.dimension=id-SM_DIM;
    else{
        if(!sm_same(a)||!b||b->thread||!b->pages[0].ready)return;
        size_t dir=b->views[0].directory,sel=b->pages[0].selection;
        const ViewRow *r=sel&&sel<=b->pages[0].count?b->pages[0].rows+sel-1:NULL;
        if(id==SM_DIR_INFO){
            if(r&&r->kind==ROW_FILE)sm_details(a,(uint32_t)r->index);
            return;
        }
        if(id==SM_TREE_DEEP){
            if(r)sm_focus(a,r->kind==ROW_DIR,(uint32_t)r->index);
            else if(dir<b->cache.data.dir_count)sm_focus(a,true,(uint32_t)dir);
            return;
        }
        if(r&&r->kind==ROW_DIR)dir=r->index;
        if(dir<b->cache.data.dir_count)q.directory=(uint32_t)dir+1;
        q.dimension=id==SM_DIR_APPS?SM_PROGRAMS:id==SM_DIR_USES?SM_USES:id==SM_DIR_TYPES?SM_TYPES:SM_FILES;
    }
    open_semantic(a);p->prior=p->more=false;run(a,&q);
}
void sm_action(App *a,int id)
{
    if(id==SM_OPEN){
        const wchar_t *current=NULL;
        if(!sm_active(a)&&a->page>=1&&a->page<=3)current=a->browser->scope;
        else if(!a->page&&a->detail>=0&&a->detail<26){
            current=a->results[a->detail].scope;
            if(!current&&a->present[a->detail])current=a->volumes[a->detail].root;
        }
        else if(!a->page&&a->detail<0&&a->hub.view.drive>0&&a->hub.view.drive<=26){
            int k=a->hub.view.drive-1;
            if(a->present[k]&&a->volumes[k].accessible&&*a->volumes[k].guid)current=a->volumes[k].root;
        }
        open_semantic(a);
        if(a->sem&&current&&!sm_busy(a))set_scope(a->sem,current);
        return;
    }
    if(id==SM_CANCEL){
        if(a->browser)a->browser->cache.insightsPending=false;
        sm_cancel(a);gui_redraw(a);return;
    }
    if(!sm_active(a)){from_page(a,id);return;}
    SemPanel *p=a->sem;
    if(p->thread)return;
    if(id==SM_EXPORT){if(rp_available(a,RP_SEMANTIC))rp_dialog(a);return;}
    if(id==SM_PICK){
        if(sm_choose(a,&p->scope)){p->error=0;a->focus=SM_START;a->scroll=0;detect_packs(a);}
    }else if(id>=SM_MODE&&id<SM_MODE+3){
        p->mode=(SemMode)(id-SM_MODE);p->error=0;
    }else if(id==SM_START||id==SM_USE_CACHE){
        detect_packs(a);launch(a,NULL,id==SM_USE_CACHE?CURRENT:FRESH,0);
        if(p->thread){a->focus=SM_CANCEL;a->scroll=0;}
    }else if(id==SM_CLEAR){
        if(a->report&&a->report->type==RP_SEMANTIC)return;
        for(int k=0;k<26;k++)rc_slices_free(a->hub.slices+k);
        rc_invalidate(a,true);free_view(&p->view);free_set(&p->display);p->view.spec=clean();p->prior=p->more=false;
        reset_pos(p);p->error=0;a->scroll=0;a->focus=SM_PICK;
    }else if(p->display.ready){
        SmFilter spec=p->view.spec;
        if(id==SM_APP_RANK||id==SM_GAME_RANK||id==SM_RANK_ALL){
            if(spec.dimension!=SM_PROGRAMS)return;
            spec.group=id==SM_APP_RANK?SG_APP+1:id==SM_GAME_RANK?SG_GAME+1:0;
            spec.app=0;spec.by_name=false;p->ascending=false;run(a,&spec);
        }else if(id==SM_SEARCH||id==SM_RESET||id==SM_CHARGE||id==SM_BACK||
           (id>=SM_DIM&&id<SM_DIM+SM_NDIM)||(id>=SM_FILTER&&id<SM_FILTER+SM_NFILTER)){
            if(id==SM_SEARCH){if(!sm_find(a,&spec))return;spec.dimension=SM_FILES;}
            else if(id==SM_BACK){if(!p->prior)return;spec=p->previous;p->prior=false;}
            else if(id==SM_RESET){spec=clean();p->prior=false;}
            else if(id==SM_CHARGE)spec.charge=!spec.charge;
            else if(id>=SM_DIM){spec.dimension=id-SM_DIM;spec.by_name=false;}
            else spec.filter=id-SM_FILTER;
            p->more=false;run(a,&spec);
        }else if(id==SM_ORDER||id==SM_NAME){
            if(spec.by_name!=(id==SM_NAME)){spec.by_name=id==SM_NAME;run(a,&spec);}
            else{p->ascending=!p->ascending;reset_pos(p);}
        }else if(id==SM_SUMMARY){p->more=!p->more;a->scroll=0;}
        else if(id==SM_PREV&&p->offset){position(a,p->offset>p->shown?p->offset-p->shown:0);p->picked=p->offset;}
        else if(id==SM_NEXT&&p->shown&&p->offset<last_top(p)){position(a,p->offset+p->shown);p->picked=p->offset;}
        else if(id==SM_TREE)tree(a);
        else if(id==SM_INFO||id==SM_FILE_DEEP||id==SM_DIR_DEEP){
            uint32_t i=sm_id(p,p->picked);
            if(i<p->display.result.count){
                if(id==SM_INFO)sm_details(a,i);
                else if(id==SM_FILE_DEEP)sm_focus(a,false,i);
                else sm_focus(a,true,(uint32_t)p->display.inventory.entries[i].directory);
            }
        }else if(id>=SM_ROW&&id<SM_END){
            size_t slot=(size_t)(id-SM_ROW),i=p->offset+slot;
            if(i<p->view.count&&slot<p->shown){
                if(p->view.buckets)drill(a,i);
                else if(i==p->picked)sm_details(a,sm_id(p,i));
                else p->picked=i;
            }
        }
    }
    gui_redraw(a);
}
bool sm_key(App *a,WPARAM key,bool ctrl,bool alt)
{
    if(ctrl&&key=='I'&&!alt){gui_action(a,SM_OPEN);return true;}
    if(!sm_active(a))return false;
    SemPanel *p=a->sem;
    if(key==VK_ESCAPE||(alt&&key==VK_LEFT))gui_action(a,p->thread?SM_CANCEL:p->prior?SM_BACK:PR_CLOSE);
    else if(ctrl&&key=='O')gui_action(a,SM_PICK);
    else if(ctrl&&key=='F')gui_action(a,SM_SEARCH);
    else if(key==VK_F5)gui_action(a,SM_START);
    else if(!p->more&&(key==VK_NEXT||key==VK_PRIOR))gui_action(a,key==VK_NEXT?SM_NEXT:SM_PREV);
    else if(!p->more&&(key==VK_UP||key==VK_DOWN||key==VK_HOME||key==VK_END)){
        if(p->thread||!p->view.count||!p->shown)return false;
        if(key==VK_UP&&p->picked)p->picked--;
        if(key==VK_DOWN&&p->picked+1<p->view.count)p->picked++;
        if(key==VK_HOME)p->picked=0;
        if(key==VK_END)p->picked=p->view.count-1;
        if(p->picked<p->offset)position(a,p->picked);
        if(p->picked>=p->offset+p->shown)position(a,p->picked+1-p->shown);
        a->focus=SM_ROW+(int)(p->picked-p->offset);gui_redraw(a);
    }else return false;
    return true;
}

void sm_choose_mode(App *a,int mode)
{
    if(mode<SEM_BASIC||mode>SEM_DEEP||sm_busy(a)||a->job.thread||!ensure_panel(a))return;
    a->sem->mode=(SemMode)mode;
    a->sem->error=0;
    gui_redraw(a);
}
void sm_slice(App *a,int k,int axis,unsigned key)
{
    if(!sm_same(a)||sm_busy(a)||k<0||k>=26)return;
    SmFilter f=clean();f.charge=true;f.drive=(unsigned)k+1;
    if(axis==RC_USE)f.role=(int)key;
    else if(axis==RC_TYPE)f.type=key+1;
    else if(axis==RC_FORMAT)f.format=key+1;
    else if(axis==RC_INSTALL)f.app=key+1;
    else return;
    open_semantic(a);
    SemPanel *p=a->sem;
    if(!set_scope(p,p->display.scope))return;
    p->prior=p->more=false;run(a,&f);
}
void sm_show_card(App *a,uint32_t card)
{
    SemPanel *p=a->sem;
    if(!p||p->thread||!p->display.ready||card>=p->display.ledger.count||!sm_same(a))return;
    SmFilter f=clean();f.rcCard=card+1;
    open_semantic(a);p->prior=p->more=false;run(a,&f);
}
