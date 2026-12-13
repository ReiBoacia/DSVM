#include "index_ui.h"
#define W(zh,en) ex_word(a,L##zh,L##en)
static const unsigned intervals[]={1,7,30};
bool im_init(App *a)
{
    IndexUI *u=a->indexes=calloc(1,sizeof(*u));
    return u && !ix_path(a->settingsPath,u->db) &&
        swprintf(u->rules,32768,L"%ls\\config\\classification.rules",a->baseDir)>0;
}
bool im_busy(App *a){return a->indexes && a->indexes->thread;}
void im_cancel(App *a){if(im_busy(a))SetEvent(a->indexes->cancel);}
IxRequest im_request(App *a,HANDLE event)
{
    return (IxRequest){a->indexes?a->indexes->db:NULL,a->prefs.indexed,a->prefs.scanMode,a->prefs.verifyDays,event};
}
static bool running(const DsvmTaskProgress *p,const wchar_t *path,void *ctx)
{
    (void)path;IndexUI *u=ctx;
    AcquireSRWLockExclusive(&u->lock);u->progress=*p;ReleaseSRWLockExclusive(&u->lock);
    return WaitForSingleObject(u->cancel,0)==WAIT_TIMEOUT;
}
static DWORD WINAPI manage(void *arg)
{
    IndexUI *u=arg;
    if(u->operation==IM_REMOVE)u->result=ix_remove(u->db,u->list.rows[u->item].id,u->cancel);
    if(u->operation==IM_REBUILD){
        DsvmTaskOptions o={0};DsvmAnalysis data={0};
        o.deep=true;o.progress=running;o.context=u;
        if(GetFileAttributesW(u->rules)!=INVALID_FILE_ATTRIBUTES || GetLastError()!=ERROR_FILE_NOT_FOUND)o.rules_file=u->rules;
        ix_rebuild(&u->list.rows[u->item],&o,&u->request,&data);
        u->last=data.index;
        u->result=u->last.state!=IX_VALID && u->last.state!=IX_STALE;
        dsvm_analysis_free(&data);
    }
    u->error=ix_list(u->db,u->offset,IM_BATCH,&u->incoming);
    return 0;
}
bool im_start(App *a,int op,size_t item)
{
    IndexUI *u=a->indexes;
    if(!u || u->thread || a->closing)return false;
    if(op!=IM_REFRESH){
        if(item>=u->list.count || (op==IM_REBUILD && !a->prefs.indexed) || !am_lock(a,true))return false;
    }
    u->progress=(DsvmTaskProgress){0};u->operation=op;u->item=item;u->result=u->error=0;
    u->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    u->request=im_request(a,u->cancel);
    if(u->cancel)u->thread=CreateThread(NULL,0,manage,u,0,NULL);
    if(!u->thread){
        if(u->cancel)CloseHandle(u->cancel);
        u->cancel=NULL;u->error=1;
        if(op!=IM_REFRESH)am_unlock(a);
    }
    gui_redraw(a);return u->thread!=NULL;
}
bool im_collect(App *a)
{
    if(!im_busy(a))return false;
    IndexUI *u=a->indexes;
    if(WaitForSingleObject(u->thread,0)!=WAIT_OBJECT_0)return false;
    CloseHandle(u->thread);CloseHandle(u->cancel);u->thread=u->cancel=NULL;
    if(u->operation!=IM_REFRESH)am_unlock(a);
    ix_free(&u->list);u->list=u->incoming;u->incoming=(IxPage){0};
    return true;
}
void im_free(App *a)
{
    IndexUI *u=a->indexes;if(!u)return;
    im_cancel(a);
    if(u->thread){WaitForSingleObject(u->thread,INFINITE);im_collect(a);}
    ix_free(&u->list);free(u);a->indexes=NULL;
}
void im_action(App *a,int id)
{
    IndexUI *u=a->indexes;Settings old=a->prefs;
    if(id==IM_OPEN || id==IM_BACK){
        a->automation->open=false;a->page=7;u->open=id==IM_OPEN;a->focus=-1;a->scroll=0;
        if(u->open && !u->thread){u->offset=0;im_start(a,IM_REFRESH,0);}
    }else if(id==IM_CANCEL)im_cancel(a);
    else if(id>=IM_MODE && id<IM_MODE+3){
        a->prefs.scanMode=(unsigned)(id-IM_MODE);
        if(!gui_persist(a))a->prefs=old;
    }else if(!u->open || u->thread)return;
    else if(id==IM_TOGGLE || (id>=IM_DAYS && id<IM_DAYS+3)){
        if(a->scanGate)return;
        if(id==IM_TOGGLE){
            if(!old.indexed && gui_message(a,
                W("在本机保存所选扫描范围的文件名、路径、大小、时间、标识及分类。手动与定时扫描都会使用该设置。扫描记录占用额外磁盘空间，不保存正文。可随时关闭、重建或移除扫描记录。是否启用？",
                  "Store names, paths, sizes, times, IDs and categories locally for your selected manual and scheduled scans? This uses extra disk space. File contents are excluded. You can disable, rebuild or remove indexes here."),
                W("启用快速扫描记录","Enable persistent indexing"),MB_YESNO|MB_DEFBUTTON2|MB_ICONINFORMATION)!=IDYES)return;
            a->prefs.indexed=!old.indexed;
        }else a->prefs.verifyDays=intervals[id-IM_DAYS];
        if(!gui_persist(a))a->prefs=old;
    }else if(id==IM_NEXT || id==IM_PREV || id==IM_REFRESH){
        if(id==IM_NEXT && u->list.more)u->offset+=IM_BATCH;
        if(id==IM_PREV && u->offset>=IM_BATCH)u->offset-=IM_BATCH;
        im_start(a,IM_REFRESH,0);
    }else if(id>=IM_REBUILD){
        int op=id>=IM_REMOVE?IM_REMOVE:IM_REBUILD;size_t k=(size_t)(id-op);
        if(k>=u->list.count || a->scanGate)return;
        const wchar_t *title=op==IM_REMOVE?W("仅移除此范围的扫描记录？文件及历史不变","Remove only this index? Files and history stay intact"):
            W("完整扫描并重建此范围的扫描记录？","Run a full scan and rebuild this index?");
        if(gui_message(a,ex_path(u->list.rows[k].path),title,MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)==IDYES)
            im_start(a,op,k);
    }
    gui_redraw(a);
}
static void stamp(uint64_t ticks,wchar_t *s)
{
    if(ticks)au_stamp((AuTime)(ticks/600000000),s);else lstrcpyW(s,L"—");
}
static int feedback(Canvas *c,int x,int y,int w,const IxReport *r)
{
    App *a=c->a;Theme *t=&a->theme;bool cn=*W("中","E")==L'中';
    wchar_t s[320],full[32],delta[32];stamp(r->full_at,full);stamp(r->incremental_at,delta);
    bool compact=w<600;int h=compact?144:92;
    box(c,x,y,w,h,10,t->surface,t->line);
    swprintf(s,320,W("实际模式  %ls    ·    扫描记录%ls    ·    %ls","Actual  %ls    ·    Index %ls    ·    %ls"),
        ix_mode(r->actual,cn),ix_state(r->state,cn),ix_reason(r->reason,cn));
    if(compact)swprintf(s,320,L"%ls   ·   %ls",ix_mode(r->actual,cn),ix_state(r->state,cn));
    label(c,x+14,y+6,w-28,26,s,F_BODY,t->ink,0);
    if(compact){y+=26;label(c,x+14,y+6,w-28,26,ix_reason(r->reason,cn),F_SMALL,t->muted,0);}
    swprintf(s,320,W("重新分析  %llu    ·    复用  %llu    ·    %llu ms","Rechecked  %llu    ·    Reused  %llu    ·    %llu ms"),
        r->examined,r->reused,r->elapsed_ms);
    label(c,x+14,y+33,w-28,24,s,F_SMALL,t->muted,0);
    swprintf(s,320,W("上次完整  %ls","Last full  %ls"),full);
    label(c,x+14,y+58,compact?w-28:w/2-18,24,s,F_SMALL,t->muted,0);
    swprintf(s,320,W("上次增量  %ls","Last incremental  %ls"),delta);
    label(c,x+14+(compact?0:w/2),y+(compact?84:58),compact?w-28:w/2-18,24,s,F_SMALL,t->muted,0);
    return y+h+10-(compact?26:0);
}
int im_modes(Canvas *c,int x,int y,int w,const IxReport *r,bool busy)
{
    App *a=c->a;bool cn=*W("中","E")==L'中';
    const wchar_t *labels[]={W("完整扫描","Full"),W("快速（回退完整）","Quick (full fallback)"),W("自动（完整）","Auto (full)")};
    bool compact=w<580;int group=compact?w:w-198;
    if(group>536)group=536;
    for(int i=0;i<3;i++)
        button(c,IM_MODE+i,x+i*(group+6)/3,y,(group+6)/3-6,34,labels[i],a->prefs.scanMode==(unsigned)i?2:0,!busy);
    const wchar_t *status=a->prefs.indexed?W("快速扫描记录已启用  ›","Quick scan data on  ›"):W("快速扫描记录未启用  ›","Quick scan data off  ›");
    if(busy && a->prefs.indexed)status=ix_state(a->prefs.scanMode==IX_FULL?IX_BUILDING:IX_UPDATING,cn);
    button(c,IM_OPEN,compact?x:x+w-190,y+(compact?40:0),compact?230:190,32,status,2,!busy);
    y+=compact?86:46;
    return r?feedback(c,x,y,w,r):y;
}
int im_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;IndexUI *u=a->indexes;Theme *t=&a->theme;
    bool busy=im_busy(a),cn=*W("中","E")==L'中',compact=w<610;
    wchar_t s[512],size[64],date[32];
    button(c,IM_BACK,x,y,100,32,W("‹  设置","‹  Settings"),0,true);
    label(c,x+116,y,w-116,32,W("快速扫描记录","Quick scan records"),F_SUBTITLE,t->ink,0);y+=46;
    box(c,x,y,w,compact?154:106,12,t->surface,t->line);
    label(c,x+16,y+10,w-160,34,W("快速扫描记录","Quick scan records"),F_BODY,t->ink,0);
    button(c,IM_TOGGLE,x+w-128,y+10,112,34,a->prefs.indexed?W("已启用","On"):W("已关闭","Off"),a->prefs.indexed?1:0,!busy&&!a->scanGate);
    int inner=compact?w-32:300;
    label(c,x+16,y+55,compact?w-32:w-345,32,W("定期完整验证","Full verification interval"),F_BODY,t->ink,0);
    for(int i=0;i<3;i++){
        swprintf(s,512,W("%u 天","%u d"),intervals[i]);
        button(c,IM_DAYS+i,(compact?x+16:x+w-316)+inner*i/3,y+(compact?100:55),inner/3-6,32,s,
            a->prefs.verifyDays==intervals[i]?1:0,!busy&&!a->scanGate);
    }
    y+=compact?166:118;
    label(c,x+4,y,w-8,24,W("仅保存在本机。关闭后保留已有扫描记录，历史快照单独管理。","Local only. Turning indexing off keeps existing entries. History is separate."),F_SMALL,t->muted,0);
    y+=38;
    if(busy){
        label(c,x,y,w-110,34,u->operation==IM_REBUILD?W("正在重新建立扫描记录…","Rebuilding index…"):W("正在读取或更新扫描记录…","Reading or updating index…"),F_BODY,t->ink,0);
        if(u->operation!=IM_REFRESH)button(c,IM_CANCEL,x+w-100,y,100,32,tr(a,T_cancel),0,true);
        return y+48;
    }
    if(u->operation==IM_REBUILD)y=feedback(c,x,y,w,&u->last);
    if(u->error || (u->operation==IM_REMOVE && u->result)){
        swprintf(s,512,W("操作失败  ·  %ls  ·  SQLite %d","Operation failed  ·  %ls  ·  SQLite %d"),
            ix_state(u->list.state,cn),u->error?u->error:u->result);
        label(c,x,y,w,28,s,F_BODY,t->ink,0);y+=36;
    }
    size_text(a,u->list.bytes,size,64);
    swprintf(s,512,W("本地范围    %ls","Local scopes    %ls"),size);
    label(c,x,y,compact?w:w-232,32,s,F_SUBTITLE,t->ink,0);if(compact)y+=40;
    button(c,IM_REFRESH,x+w-218,y,108,32,tr(a,T_refresh),0,true);
    button(c,IM_PREV,x+w-102,y,48,32,L"‹",0,u->offset>0);
    button(c,IM_NEXT,x+w-48,y,48,32,L"›",0,u->list.more);y+=46;
    if(!u->list.count && !u->error){
        label(c,x,y,w,32,W("本页无扫描记录。启用后扫描一个文件夹即可建立。","No scopes on this page. Enable indexing and scan a folder."),F_BODY,t->muted,0);y+=42;
    }
    for(size_t i=0;i<u->list.count;i++){
        IxScope *p=&u->list.rows[i];stamp(p->updated,date);
        int h=compact?156:108;
        box(c,x,y,w,h,10,t->surface,t->line);
        label(c,x+16,y+9,w-32,26,ex_path(p->path),F_BODY,t->ink,DT_PATH_ELLIPSIS);
        unsigned state=p->state;
        if(state==IX_VALID && (au_now()-p->full_at/600000000)>=a->prefs.verifyDays*1440ull)state=IX_STALE;
        swprintf(s,512,L"%ls   ·   %ls   ·   %ls",p->fs,ix_state(state,cn),ix_reason(state==IX_STALE && p->state==IX_VALID?IX_AGE:p->reason,cn));
        label(c,x+16,y+39,w-32,24,s,F_SMALL,t->ink,0);
        swprintf(s,512,W("%llu 个文件    ·    更新于 %ls","%llu files    ·    Updated %ls"),p->files,date);
        label(c,x+16,y+67,compact?w-32:w-252,24,s,F_SMALL,t->muted,0);
        int top=y+(compact?106:62);
        button(c,IM_REBUILD+(int)i,x+w-222,top,100,32,W("重建","Rebuild"),0,a->prefs.indexed&&!a->scanGate);
        button(c,IM_REMOVE+(int)i,x+w-112,top,96,32,W("移除","Remove"),0,!a->scanGate);
        y+=h+10;
    }
    return y;
}
