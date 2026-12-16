#include "hub.h"
#include "semantic_ui.h"
#include "product.h"
#define W(zh,en) ex_word(a,L##zh,L##en)
static bool set_scope(App *a,const wchar_t *scope,int page)
{
    if(!scope || a->job.thread || ex_busy(a) || a->browser->modal)return false;
    wchar_t *copy=_wcsdup(scope);if(!copy)return false;
    free(a->browser->scope);a->browser->scope=copy;ex_restore(a,copy);
    if(page==1)a->hub.view.files=1;
    gui_action(a,NAV+page);recent_visit(a,true);return true;
}
static void history_filter(HUI *h)
{
    h->only=h->a=h->b=0;h->count=0;h->pick=0;h->selected=SIZE_MAX;
    h->path[0]=h->volume[0]=h->search[0]=0;h->view=H_SUMMARY;free(h->dir);h->dir=NULL;
}
void pr_action(App *a,int id)
{
    Product *p=a->product;HUI *h=a->history;
    if(id==PR_EXPORT){rp_dialog(a);return;}
    if(id>=PR_CANCEL && id<PR_CANCEL+PJ_COUNT){pr_stop(a,id-PR_CANCEL);return;}
    if(id>=PR_DRIVE && id<PR_DRIVE+130){
        int slot=(id-PR_DRIVE)%26,kind=(id-PR_DRIVE)/26;
        if(!a->present[slot])return;
        DsvmVolume *v=&a->volumes[slot];
        const wchar_t *scope=a->results[slot].scope;
        if(!scope || _wcsnicmp(ex_path(scope),v->root,3))scope=v->root;
        if(kind<3)set_scope(a,scope,kind+1);
        else{
            history_filter(h);gui_copy(h->volume,*v->guid?v->guid:v->root,100);
            if(wcslen(scope)>3)gui_copy(h->path,scope,1024);
            gui_action(a,NAV+kind+2);
        }
        return;
    }
    if(id>=PR_RESULT && id<PR_RESULT+AM_BATCH){
        Automation *u=a->automation;size_t row=u->offset+(size_t)(id-PR_RESULT);
        if(row<u->model.h.records && u->model.h.log[row].snapshot>0){
            history_filter(h);h->only=u->model.h.log[row].snapshot;gui_action(a,NAV+6);
        }
        return;
    }
    if(id<PR_TASKS || id>PR_CLOSE)return;
    if(id==PR_CLOSE || id==p->panel){
        p->panel=p->previous;p->previous=0;a->scroll=p->panel?0:p->scroll;
        if(p->first && !p->panel){p->first=false;gui_persist(a);}
    }else{
        if(!p->panel)p->scroll=a->scroll;
        p->previous=p->panel;p->panel=id;a->scroll=0;
    }
    a->hot=a->focus=a->pressed=-1;gui_redraw(a);
}
static const ViewRow *current(App *a,int id)
{
    if(a->page<1 || a->page>3 || ex_busy(a) || a->job.thread)return NULL;
    Browser *b=a->browser;Inventory *s=&b->cache;Projection *p=b->pages+a->page-1;
    if(!p->ready || p->error || !s->scope || !b->scope || wcscmp(s->scope,b->scope) || s->stale ||
        (a->page==3 && !s->verified))return NULL;
    if(a->page==1 && (b->views[0].map||b->views[0].mixed) && id>=EX_TILE){
        if(id>=EX_TILE && id<EX_TILE+EX_TILES-1 && (size_t)(id-EX_TILE)<(p->laidOut?p->shown:p->tilesCount))return &p->tiles[id-EX_TILE].row;
    }else if(id>=EX_ROW && id<EX_ROW+EX_BATCH && p->offset+(size_t)(id-EX_ROW)<p->count)
        return p->rows+p->offset+(size_t)(id-EX_ROW);
    return NULL;
}
static const wchar_t *past(App *a,int id)
{
    HUI *s=a->history;HistGrid *g=&s->grid;
    if(s->thread || s->shown!=a->page || id<HV_ROWS || id>=HV_ROWS+8 || (size_t)(id-HV_ROWS)>=g->rows)return NULL;
    wchar_t **v=g->cells+g->cols*(size_t)(id-HV_ROWS);
    if(a->page==6)return v[2];
    if(a->page==5 && s->view==H_DIRS)return v[0];
    if(a->page==5 && s->view==H_EVENTS)return v[3]?v[3]:v[2];
    return NULL;
}
static size_t related(const Inventory *s,const ViewRow *v)
{
    if(v->kind==ROW_GROUP)return v->index;
    if(v->kind==ROW_FILE && s->verified && s->groupOf && v->index<s->data.count && s->groupOf[v->index])
        return s->groupOf[v->index]-1;
    return SIZE_MAX;
}
bool pr_command(App *a,int id,int cmd)
{
    if(a->dialog || a->product->panel || a->closing)return false;
    const ViewRow *v=current(a,id);Browser *b=a->browser;Inventory *s=&b->cache;
    if(!v){
        const wchar_t *old=past(a,id);if(!old)return false;
        if(cmd==PR_PATH)return ex_copy(a->hwnd,ex_path(old));
        if(cmd==PR_NAME)return ex_copy(a->hwnd,ex_leaf(old));
        a->history->selected=(size_t)(id-HV_ROWS);
        if(cmd==PR_INFO){hu_action(a,HV_INFO);return true;}
        if(cmd!=PR_FOLDER || a->page!=5)return false;
        wchar_t *copy=_wcsdup(ex_path(old));if(!copy)return false;
        if(a->history->view==H_EVENTS){wchar_t *cut=wcsrchr(copy,L'\\');if(!cut){free(copy);return false;}cut[cut==copy+2?1:0]=0;}
        bool ok=set_scope(a,copy,1);free(copy);
        if(ok){a->banner=T_welcomeText;gui_copy(a->notice,W("历史路径已填入，尚未验证当前状态。","Historical path selected. Its current location is unverified."),1024);}
        return ok;
    }
    if(cmd==PR_INFO){ex_details(a,v);return true;}
    if(cmd==PR_GROUP){
        size_t k=related(s,v);if(k>=s->data.group_count)return false;
        b->views[2].group=k;ex_projection_free(b->pages+2);gui_action(a,NAV+3);return true;
    }
    if(v->kind==ROW_GROUP)return false;
    if(cmd==PR_NAME)return ex_copy(a->hwnd,v->name);
    if(cmd==PR_PATH)return ex_copy(a->hwnd,ex_path(v->path));
    if(cmd==PR_LOCATION || cmd==PR_SELECT){ex_locate(a->hwnd,v,cmd==PR_LOCATION?151:152);return true;}
    size_t dir=v->kind==ROW_DIR?v->index:s->data.entries[v->index].directory;
    if(dir>=s->data.dir_count)return false;
    if(cmd==PR_SCOPE)return set_scope(a,ex_path(s->data.dirs[dir].directory.path),1);
    if(cmd!=PR_FOLDER)return false;
    a->hub.view.files=1;
    b->views[0].directory=dir;ex_projection_free(b->pages);gui_action(a,NAV+1);return true;
}
void pr_context(App *a,POINT pt,int id)
{
    if(a->dialog || a->product->panel || a->closing)return;
    const ViewRow *v=current(a,id);bool old=past(a,id)!=NULL;
    if(!v && !old)return;
    HMENU m=CreatePopupMenu();if(!m)return;
    bool file=v && v->kind!=ROW_GROUP;
    const wchar_t *names[]={W("打开目录","Open folder"),W("在资源管理器中定位","Select in Explorer"),W("复制名称","Copy name"),
        W("复制完整路径","Copy full path"),W("查看详细信息","Details"),old?W("填入历史目录（未验证）","Use historical folder (unverified)"):W("转到目录分析","Browse folder"),
        W("查看重复组","Show duplicate group"),W("设为新的分析范围","Set as analysis scope")};
    bool enabled[]={file,file,file||old,file||old,true,file||(old && a->page==5),v && related(&a->browser->cache,v)!=SIZE_MAX,file};
    for(int i=0;i<8;i++)AppendMenuW(m,MF_OWNERDRAW|(enabled[i]?MF_ENABLED:MF_GRAYED),PR_LOCATION+i,names[i]);
    a->focus=id;a->browser->modal=a->history->modal=true;gui_redraw(a);
    int cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,a->hwnd,NULL);
    DestroyMenu(m);a->browser->modal=a->history->modal=false;
    if(cmd)pr_command(a,id,cmd);
}
bool pr_key(App *a,WPARAM key,bool ctrl,bool alt)
{
    if(a->closing || a->dialog || a->browser->modal || a->history->modal || a->automation->modal)return false;
    if(sm_key(a,key,ctrl,alt))return true;
    if(alt && (key==VK_LEFT || key==VK_RIGHT))return trail_go(a,key==VK_RIGHT);
    if(ctrl && key==VK_OEM_COMMA){gui_action(a,NAV+7);return true;}
    if(a->product->panel){
        if(key==VK_ESCAPE || (alt && key==VK_LEFT))gui_action(a,PR_CLOSE);
        else return false;
        return true;
    }
    bool browse=a->page>=1 && a->page<=3;
    if(ctrl && key=='O'){
        if(!browse)gui_action(a,NAV+1);
        gui_action(a,EX_SCOPE);
    }else if(ctrl && key=='F'){
        if(browse)gui_action(a,EX_FILTER);
        else if(a->page==6 || (a->page==5 && (a->history->view==H_EVENTS || a->history->view==H_DIRS)))hu_action(a,HV_FILTER);
        else return false;
    }else if(ctrl && key=='C')return pr_command(a,a->focus,PR_PATH);
    else if(key==VK_F5){
        if(!a->page || a->automation->open)volume_start(a);
        else if(browse && !ex_busy(a)){ex_projection_free(a->browser->pages+a->page-1);ex_query(a);}
        else if(a->indexes->open)im_action(a,IM_REFRESH);
        else if(a->page>=5)hu_request(a,HW_LOAD);
        gui_redraw(a);
    }else if((alt && key==VK_LEFT) || key==VK_ESCAPE){
        if(a->indexes->open)im_action(a,IM_BACK);
        else if(a->automation->open)am_action(a,AM_BACK);
        else if(a->detail>=0)gui_action(a,BACK);
        else if(a->page==3 && a->browser->views[2].group!=SIZE_MAX)ex_action(a,EX_BACK);
        else if(a->page==1 && alt)ex_action(a,EX_UP);
        else if(a->page==6 && a->history->pick){a->history->pick=0;gui_action(a,NAV+5);}
        else return false;
    }else return false;
    return true;
}

/* Each entry owns a snapshot of view settings. Directory/group indices
   are valid only for the same inventory generation and path. */
typedef struct Place {
    int page,detail,tab,scroll,view,panel;
    RcView rc;
    wchar_t *scope,*folder;
    FILETIME generation;
    ViewRequest *request;
    size_t offset,selection;
} Place;
static void drop_place(Place *p)
{
    if(!p)return;
    free(p->scope);free(p->folder);free(p->request);free(p);
}
static Place *capture_place(App *a)
{
    Place *p=calloc(1,sizeof(*p));if(!p)return NULL;
    p->page=a->page;p->detail=a->detail;p->tab=a->settingsTab;p->scroll=a->scroll;
    p->view=a->view;p->panel=a->product->panel;p->rc=a->hub.view;
    if(p->page>=1 && p->page<=3){
        Browser *b=a->browser;Inventory *inv=&b->cache;int k=p->page-1;
        p->request=malloc(sizeof(ViewRequest));
        if(!p->request || (b->scope && !(p->scope=_wcsdup(b->scope)))){drop_place(p);return NULL;}
        *p->request=b->views[k];p->offset=b->pages[k].offset;p->selection=b->pages[k].selection;
        if(inv->scope && p->scope && !wcscmp(inv->scope,p->scope)){
            p->generation=inv->data.started;
            if(!k && p->request->directory<inv->data.dir_count)
                p->folder=_wcsdup(inv->data.dirs[p->request->directory].directory.path);
        }
    }
    return p;
}
static void push_place(Place **stack,int *n,Place *p)
{
    if(!p)return;
    if(*n==48){drop_place(stack[0]);memmove(stack,stack+1,47*sizeof(Place *));--*n;}
    stack[(*n)++]=p;
}
void trail_free(App *a)
{
    Product *p=a->product;if(!p)return;
    while(p->prevCount)drop_place(p->prev[--p->prevCount]);
    while(p->nextCount)drop_place(p->next[--p->nextCount]);
}
static bool moved(App *a,const Place *p)
{
    if(a->page!=p->page || a->detail!=p->detail || a->settingsTab!=p->tab || a->product->panel!=p->panel)return true;
    const RcView *v=&a->hub.view;
    if(v->overview!=p->rc.overview||v->drive!=p->rc.drive||v->files!=p->rc.files||v->category!=p->rc.category||
       v->map!=p->rc.map||v->tools!=p->rc.tools)return true;
    if(!p->request)return false;
    Browser *b=a->browser;ViewRequest *q=b->views+a->page-1;
    return q->directory!=p->request->directory || q->group!=p->request->group ||
        q->map!=p->request->map || q->mixed!=p->request->mixed ||
        wcscmp(p->scope?p->scope:L"",b->scope?b->scope:L"");
}
void gui_action(App *a,int id)
{
    Product *u=a->product;
    if(!u || u->travel || a->closing || a->dialog){gui_dispatch(a,id);return;}
    Place *p=capture_place(a);u->travel=true;
    gui_dispatch(a,id);u->travel=false;
    if(p && moved(a,p)){
        push_place(u->prev,&u->prevCount,p);
        while(u->nextCount)drop_place(u->next[--u->nextCount]);
    }else drop_place(p);
}
bool trail_go(App *a,bool next)
{
    Product *u=a->product;Browser *b=a->browser;
    if(!u || a->dialog || a->closing || u->travel || b->modal || a->history->modal || a->automation->modal)return false;
    if(ex_busy(a) || a->job.thread || a->report || hu_saving(a) || recent_busy(a))return false;
    int *n=next?&u->nextCount:&u->prevCount;
    if(!*n)return false;
    Place *p=(next?u->next:u->prev)[--*n],*now=capture_place(a);
    if(p->detail>=0 && !a->present[p->detail])goto invalid;
    if(p->request){
        if(ex_time(p->generation)){
            Inventory *v=&b->cache;
            if(!v->scope || wcscmp(v->scope,p->scope))v=&b->parked;
            if(!v->scope || wcscmp(v->scope,p->scope) || v->stale ||
               ex_time(v->data.started)!=ex_time(p->generation) ||
               (p->folder && (p->request->directory>=v->data.dir_count ||
                 wcscmp(p->folder,v->data.dirs[p->request->directory].directory.path))) ||
               (p->request->group!=SIZE_MAX && p->request->group>=v->data.group_count))goto invalid;
            if(v==&b->parked && !ex_restore(a,p->scope))goto invalid;
        }
        free(b->scope);b->scope=p->scope;p->scope=NULL;
        int k=p->page-1;
        if(memcmp(&b->views[k],p->request,sizeof(*p->request)))ex_projection_free(b->pages+k);
        b->views[k]=*p->request;
        if(b->pages[k].ready){b->pages[k].offset=p->offset;b->pages[k].selection=p->selection;}
        else {b->resume=k+1;b->resumeOffset=p->offset;b->resumeSelection=p->selection;}
    }
    push_place(next?u->prev:u->next,next?&u->prevCount:&u->nextCount,now);
    u->travel=true;gui_dispatch(a,NAV+p->page);u->travel=false;
    a->hub.view=p->rc;
    if(a->hub.view.drive&&!a->present[a->hub.view.drive-1])a->hub.view.drive=0;
    rc_invalidate(a,false);
    a->detail=p->detail;a->view=p->view;a->settingsTab=p->tab;u->panel=p->panel;a->scroll=p->scroll;
    drop_place(p);gui_redraw(a);return true;
invalid:
    drop_place(now);drop_place(p);a->banner=T_deviceChanged;
    gui_copy(a->notice,W("原位置已不可用，请选择其他位置或重新分析。","That location is no longer available. Choose another or analyze again."),1024);
    a->scroll=0;gui_redraw(a);return true;
}
int rail_width(const App *a){return rc_side(a)>66?rc_side(a):66+a->product->rail;}
double gui_now(void)
{
    LARGE_INTEGER t,hz;QueryPerformanceFrequency(&hz);QueryPerformanceCounter(&t);
    return 1000.*(double)t.QuadPart/(double)hz.QuadPart;
}
static double refresh_ms(HWND hwnd)
{
    MONITORINFOEXW m={0};m.cbSize=sizeof(m);
    DEVMODEW mode={0};mode.dmSize=sizeof(mode);
    if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),(MONITORINFO *)&m) &&
       EnumDisplaySettingsW(m.szDevice,ENUM_CURRENT_SETTINGS,&mode) &&
       mode.dmDisplayFrequency>=30 && mode.dmDisplayFrequency<=360)return 1000./mode.dmDisplayFrequency;
    return 1000./60;
}
void rail_to(App *a,bool expand)
{
    Product *p=a->product;int target=expand&&rc_side(a)==66&&!a->hub.drawer?136:0;
    if(p->railTarget==target)return;
    p->railTarget=target;p->railStart=p->rail;
    BOOL animate=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0);
    if(!p->clock)p->clock=CreateWaitableTimerExW(NULL,NULL,2,TIMER_MODIFY_STATE|SYNCHRONIZE);
    if(!p->clock)p->clock=CreateWaitableTimerW(NULL,FALSE,NULL);
    p->frameInterval=refresh_ms(a->hwnd);
    p->railAt=gui_now()+(expand?0:180);
    p->nextFrame=p->railAt+p->frameInterval;
    if(!animate || a->theme.contrast || !p->clock || p->rail==target){
        p->rail=target;gui_redraw(a);
    }
}
void rail_step(App *a)
{
    Product *p=a->product;double now=gui_now();
    if(now<p->railAt)return;
    int old=p->rail;
    double t=(now-p->railAt)/200.;
    if(t>=1)p->rail=p->railTarget;
    else {t=t*t*(3-2*t);p->rail=p->railStart+(int)((p->railTarget-p->railStart)*t);}
    if(p->rail!=old){
        RECT band={0,0,gui_scale(a,204),gui_scale(a,a->height)};
        InvalidateRect(a->hwnd,a->product->hover?NULL:&band,FALSE);
    }
}
/* Wait on input and a one-shot high-resolution clock only while moving. */
BOOL gui_next(App *a,MSG *msg)
{
    Product *p=a->product;
    while(p && p->clock && p->rail!=p->railTarget){
        if(!IsWindowVisible(a->hwnd) || IsIconic(a->hwnd)){p->rail=p->railTarget;break;}
        double now=gui_now();
        if(now>=p->nextFrame){
            rail_step(a);
            p->nextFrame+=p->frameInterval;
            if(p->nextFrame<=now)p->nextFrame=now+p->frameInterval;
            if(p->rail==p->railTarget)break;
        }
        if(PeekMessageW(msg,NULL,0,0,PM_REMOVE))return msg->message!=WM_QUIT;
        LARGE_INTEGER due;due.QuadPart=-(LONGLONG)((p->nextFrame-now)*10000.)-1;
        if(!SetWaitableTimer(p->clock,&due,0,NULL,NULL,FALSE) ||
           MsgWaitForMultipleObjectsEx(1,&p->clock,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE)==WAIT_FAILED){
            p->rail=p->railTarget;gui_redraw(a);break;
        }
    }
    return GetMessageW(msg,NULL,0,0);
}
const wchar_t *advanced_hint(App *a,int id)
{
    if(id==1302)return W("复核估算和管理步骤。DSVM 不会移出或删除文件。","Review estimates and management steps. DSVM never moves or deletes cache files.");
    if(id>=1330 && id<1346)return W("勾选单个文件，点击文件名可查看位置、用途与影响。","Check a file to select it. Click its name for location, purpose and impact.");
    switch(id){
    case IM_MODE+IX_DELTA:return W("保留快速扫描偏好，当前版本使用完整扫描。","Retain your preference. This version always runs a full scan.");
    case IM_MODE+IX_AUTO:return W("本版本自动模式执行完整扫描。","Automatic mode uses a full scan in this version.");
    case IM_TOGGLE:case IM_OPEN:return W("本机索引默认关闭。此版本不复用变更日志，仍会完整扫描。","Local indexing is off by default. This version uses full scans.");
    case EX_METRIC:return W("点击切换磁盘占比、目录占比和文件大小。实际占用按已知分配计算，硬链接只计一次。","Cycle through disk share, folder share and file size. Known disk usage counts hard links once.");
    case AM_DISKS:case AM_OPEN:return W("为磁盘设置剩余空间提醒。仅在启用后监控。","Set free space alerts. Monitoring starts only when you enable it.");
    case SAVE_RESULTS:return W("在本机保留最近结果和路径，便于重启后查看。不会保存文件内容。","Keeps recent results and paths on this PC so you can reopen them. File contents are excluded.");
    case HV_AUTO:case HV_SAVE:return W("保存独立的历史快照，用来比较两次分析的变化。会额外占用磁盘空间。","Keep a separate snapshot to compare changes over time. This uses additional disk space.");
    default:return NULL;
    }
}
