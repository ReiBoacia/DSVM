#include "cache_plan.h"
#include <shlobj.h>
#include <objbase.h>
#define W(zh,en) ex_word(a,L##zh,L##en)

static int line(Canvas *c,int x,int y,int w,const wchar_t *s,bool strong)
{
    label(c,x,y,w,26,s,F_SMALL,strong?c->a->theme.ink:c->a->theme.muted,0);
    return y+30;
}
static const wchar_t *why(App *a,int reason)
{
    return reason==AVAILABLE?W("可估算","Estimate available"):W("仅检测或由应用管理","Detection or app only");
}
static void open_bin(App *a)
{
    HRESULT hr=E_FAIL;
#ifndef CU_FIXTURE
    PIDLIST_ABSOLUTE pidl=NULL;
    hr=SHGetKnownFolderIDList(&FOLDERID_RecycleBinFolder,0,NULL,&pidl);
    if(SUCCEEDED(hr) && pidl)hr=SHOpenFolderAndSelectItems(pidl,0,NULL,0);
    CoTaskMemFree(pidl);
#endif
    if(FAILED(hr)){
        a->banner=T_scanError;
        gui_copy(a->notice,W("无法打开回收站。","Cannot open Recycle Bin."),1024);
    }
}
static void browser_guide(App *a)
{
    gui_message(a,W("在 Edge、Chrome 或 Firefox 中按 Ctrl+Shift+Del。\n\n检查时间范围，仅选择缓存文件或临时缓存。取消勾选历史记录、Cookie、密码和其他数据。核对后再在浏览器中确认。\n\n浏览器决定处理范围。DSVM 不传递所选列表，无法核实处理结果。",
                    "In Edge, Chrome or Firefox, press Ctrl+Shift+Del.\n\nCheck the time range. Select only cached files or temporary cache. Uncheck history, cookies, passwords and other data before confirming in the browser.\n\nThe browser controls the scope. DSVM does not send your selection or verify the outcome."),
                W("浏览器缓存管理","Browser cache controls"),MB_OK|MB_ICONINFORMATION);
}
static void file_info(App *a,CleanupPage *page,CacheItem *i)
{
    CuCandidate *v=page->result.items+i->hit->row;
    const CuRule *rule=&v->rule;size_t n=wcslen(i->hit->path)+wcslen(rule->impact)+wcslen(rule->impact_zh)+wcslen(rule->purpose)+wcslen(rule->purpose_zh)+1024;
    wchar_t *text=calloc(n,sizeof(*text));if(!text)return;
    wchar_t bytes[64];size_text(a,i->hit->file.logical_bytes,bytes,64);
    swprintf(text,n,L"%ls\n%ls  ·  %ls\n\n%ls\n%ls\n%ls\n\n%ls",ex_path(i->hit->path),bytes,why(a,i->reason),
        ex_word(a,rule->purpose_zh,rule->purpose),i->allowed?W("仅供估算，请在浏览器中管理","Estimate only. Manage in your browser."):
        cu_management_uri(rule)?W("交由 Windows 管理","Manage with Windows"):W("保留或在应用内管理","Keep or manage in the app"),
        ex_word(a,rule->impact_zh,rule->impact),rule->id);
    gui_message(a,text,ex_leaf(i->hit->path),MB_OK|MB_ICONINFORMATION);free(text);
}
bool cache_action(App *a,CleanupPage *page,int id)
{
    CachePlan *p=page->plan;
    if(id==CP_BIN){open_bin(a);return true;}
    if(id==CP_GUIDE){browser_guide(a);return true;}
    if(!p || page->thread || page->restored)return false;
    if(id==CP_BACK && p->stage==ASK){p->stage=REVIEW;a->scroll=0;return true;}
#ifdef CU_FIXTURE
    if(id==CP_ACCEPT || id==CP_START){
        if(!cache_start(a,page,id==CP_ACCEPT?MOVING:CHECKING)){
            gui_copy(a->notice,W("任务尚未就绪，请等待其他操作结束后重试。","Wait for other work to finish and retry."),1024);
            a->banner=T_scanError;
        }
        a->scroll=0;a->focus=a->pressed=-1;return true;
    }
#else
    if(id==CP_START && p->stage==REVIEW && p->sums[CU_GROUPS].count){
        p->stage=ASK;a->scroll=0;a->focus=a->pressed=-1;return true;
    }
    if(id==CP_ACCEPT || id==CP_RECOVERY)return false;
#endif
    if(p->stage!=REVIEW)return p->stage==ASK || id!=CU_START;
    if(id==CP_ALL || id==CP_CLEAR_SELECTION || id==CP_TOGGLE || (id>=CP_GROUP && id<CP_GROUP+CU_GROUPS)){
        CuGroup g=id>=CP_GROUP?(CuGroup)(id-CP_GROUP):CU_GROUPS;
        bool on=id==CP_ALL || (id!=CP_CLEAR_SELECTION && p->sums[g].count<p->sums[g].possible);
        for(size_t k=0;k<p->count;k++)if(g==CU_GROUPS || p->items[k].group==g)cache_select(p,&p->items[k],on);
    }else if(id==CP_RULES)p->rulesOpen=!p->rulesOpen;
    else if(id==CP_APPS)p->allOpen=!p->allOpen;
    else if(id>=CU_EXPAND && id<CU_EXPAND+CU_GROUPS){
        CuGroup g=(CuGroup)(id-CU_EXPAND);page->expanded=page->expanded==g?CU_GROUPS:g;
        p->start=p->shown=0;
    }else if(id==CP_RIGHT)p->start+=6;
    else if(id==CP_LEFT && p->start>=6)p->start-=6;
    else if(id>=CP_FILE && id<CP_FILE+(int)p->shown){
        CacheItem *i=p->items+p->visible[id-CP_FILE];cache_select(p,i,!i->selected);
    }else if(id>=CP_INFO && id<CP_INFO+(int)p->shown)file_info(a,page,p->items+p->visible[id-CP_INFO]);
    else return false;
    return true;
}
static void check(Canvas *c,int id,int x,int y,size_t n,size_t all)
{
    App *a=c->a;Theme *t=&a->theme;bool hot=a->hot==id || a->focus==id;
    box(c,x+5,y+5,20,20,4,n?t->accent:t->surface,hot?t->ink:n?t->accent:all?t->muted:t->line);
    if(n)label(c,x,y,30,30,n==all?L"\xe73e":L"\xe738",F_ICON,t->accentInk,DT_CENTER);
    hit(c,id,x,y,30,30,all!=0);
}
static void metric(Canvas *c,int x,int y,int w,const wchar_t *key,const wchar_t *value,bool primary)
{
    Theme *t=&c->a->theme;
    box(c,x,y,w,72,9,primary?t->selected:t->surface,t->line);
    label(c,x+12,y+7,w-22,22,key,F_SMALL,t->muted,0);
    label(c,x+12,y+30,w-20,34,value,F_SUBTITLE,t->ink,0);
}
static int group_files(Canvas *c,int x,int y,int w,CleanupPage *page,CuGroup g)
{
    App *a=c->a;CachePlan *p=page->plan;Theme *t=&a->theme;size_t seen=0;
    wchar_t amount[64],buf[240];
    for(size_t k=0;k<p->count;k++){
        CacheItem *i=p->items+k;if(i->group!=g || seen++<p->start)continue;
        if(p->shown>=6)break;
        int j=(int)p->shown;p->visible[p->shown++]=k;
        int id=CP_INFO+j;bool active=i->selected || a->hot==id;
        box(c,x,y,w,60,6,active?t->selected:t->surface,a->focus==id?t->ink:t->line);
        check(c,CP_FILE+j,x+6,y+14,i->selected,i->allowed);
        label(c,x+43,y+5,w-157,24,ex_leaf(i->hit->path),F_BODY,t->ink,0);
        size_text(a,i->hit->file.logical_bytes,amount,64);
        label(c,x+w-114,y+5,102,24,amount,F_BODY,t->ink,DT_RIGHT);
        swprintf(buf,240,L"%ls · %.186ls",i->group==CU_WINDOWS?W("Windows 管理","Windows"):why(a,i->reason),ex_path(i->hit->path));
        label(c,x+43,y+30,w-55,22,buf,F_SMALL,t->muted,DT_PATH_ELLIPSIS);
        hit(c,id,x+40,y,w-40,60,true);y+=64;
    }
    if(!seen)label(c,x+12,y,w-20,24,W("没有可列出的文件","No files to list"),F_SMALL,t->muted,0);
    if(!seen)y+=28;
    if(p->start || seen>p->shown){
        button(c,CP_LEFT,x,y,108,28,W("上一页","Previous"),0,p->start>0);
        button(c,CP_RIGHT,x+114,y,108,28,W("下一页","Next"),0,seen>p->start+p->shown);
        y+=34;
    }
    return y;
}
static int group_row(Canvas *c,int x,int y,int w,CleanupPage *page,CuGroup g)
{
    App *a=c->a;CachePlan *p=page->plan;Theme *t=&a->theme;CacheSum *s=p->sums+g;
    bool parent=g==CU_GROUPS,open=parent?p->allOpen:page->expanded==g;
    int id=parent?CP_APPS:CU_EXPAND+(int)g;
    wchar_t value[64],found[64],buf[200];
    const wchar_t *name=parent?W("应用程序缓存","Application caches"):g==CU_WINDOWS?W("系统及临时文件","System and temporary files"):
        g==CU_USER_RULE?W("其他 · 仅检测","Other · detection only"):cu_group_name(g);
    const CuTotals *details=(unsigned)g<CU_GROUPS?&page->groups[g]:NULL;
    uint64_t bytes=details?details->logical:0;
    if(parent)for(int j=CU_EDGE;j<=CU_FIREFOX;j++)bytes+=page->groups[j].logical;
    size_text(a,bytes,found,64);size_text(a,s->logical,value,64);
    box(c,x,y,w,52,8,a->hot==id?t->selected:t->surface,a->focus==id?t->ink:t->line);
    if(parent || (g>=CU_EDGE && g<=CU_FIREFOX))check(c,parent?CP_TOGGLE:CP_GROUP+(int)g,x+6,y+11,s->count,s->possible);
    label(c,x+42,y,26,52,g==CU_WINDOWS?L"\xe770":L"\xe774",F_ICON,semantic(t,g==CU_WINDOWS?L"system":L"application"),DT_CENTER);
    label(c,x+76,y,w/2-70,52,name,F_BODY,t->ink,0);
    if(s->possible)swprintf(buf,200,W("已选 %ls / %ls","Selected %ls / %ls"),value,found);
    else swprintf(buf,200,L"%ls  ·  %ls",g==CU_WINDOWS?W("Windows 管理","Windows"):
        details && g!=CU_USER_RULE && details->files?W("只读或占用","Read only or busy"):W("仅检测","Detection"),found);
    label(c,x+w/2,y,w/2-40,52,buf,F_SMALL,t->muted,DT_RIGHT);
    label(c,x+w-36,y,30,52,open?L"\xe70e":L"\xe70d",F_ICON,t->ink,DT_CENTER);
    hit(c,id,x+40,y,w-40,52,true);y+=58;
    if(open && !parent)y=group_files(c,x+16,y,w-16,page,g);
    return y;
}

static int stage_view(Canvas *c,int x,int y,int w,CleanupPage *page)
{
    App *a=c->a;Theme *t=&a->theme;CachePlan *p=page->plan;
    wchar_t logical[64],allocated[64],buf[256];CacheSum *s=p->sums+CU_GROUPS;
    size_text(a,s->logical,logical,64);size_text(a,s->allocated,allocated,64);
    label(c,x,y,w,42,W("复核所选缓存","Review selected caches"),F_SUBTITLE,t->ink,0);y+=48;
    swprintf(buf,256,W("已选 %zu 项 · 文件 %ls · 预计可释放 %ls","Selected %zu · Size %ls · Estimated savings %ls"),s->count,logical,allocated);
    label(c,x,y,w,30,buf,F_BODY,t->ink,0);y+=36;
    for(int g=CU_EDGE;g<=CU_FIREFOX;g++)if(p->sums[g].count){
        swprintf(buf,256,L"%ls   ·   %zu",cu_group_name((CuGroup)g),p->sums[g].count);
        y=line(c,x+8,y,w-16,buf,true);
    }
    y=line(c,x,y,w,W("估算依据为已知分配量。请在浏览器内重新选择并确认范围。","Estimates use known allocation. Review and confirm the scope in your browser."),false);
    y=line(c,x,y,w,W("DSVM 已处理 0 项，已移出 0 B。外部操作与剩余空间变化未核实。","DSVM processed 0 files and moved 0 B. External results and free space changes are unverified."),false);
    button(c,CP_BACK,x,y+8,140,36,W("返回选择","Go back"),0,true);
    button(c,CP_GUIDE,x+150,y+8,195,36,W("浏览器管理指引","Browser controls"),1,true);
    return y+56;
}
int cache_draw(Canvas *c,int x,int y,int w,CleanupPage *page)
{
    App *a=c->a;Theme *t=&a->theme;CachePlan *p=page->plan;
    if(p && p->stage!=REVIEW)return stage_view(c,x,y,w,page);
    CacheSum empty={0},*s=p?p->sums+CU_GROUPS:&empty;
    wchar_t buf[380],value[64],known[64],possible[64];
    int cols=w<640?2:4,width=(w+10)/cols;
    const wchar_t *keys[]={W("发现容量","Detected size"),W("已选文件","Selected files"),W("所选大小","Selected size"),W("预计可释放","Potential savings")};
    for(int j=0;j<4;j++){
        if(!p)gui_copy(value,L"—",64);
        else if(!j)size_text(a,page->total.logical,value,64);
        else if(j==1)swprintf(value,64,L"%zu",s->count);
        else size_text(a,j==2?s->logical:s->allocated,value,64);
        metric(c,x+(j%cols)*width,y+(j/cols)*80,width-10,keys[j],value,j==3);
    }
    y+=cols==4?82:162;
    if(p){
        size_text(a,s->eligible,possible,64);size_text(a,page->total.allocated,known,64);
        swprintf(buf,380,W("可估算 %ls · 已知占用 %ls · 未知 %llu 项%ls","Estimable %ls · Known %ls · Unknown %llu%ls"),
            possible,known,page->total.unknown,page->total.incomplete?W(" · 结果不完整"," · Partial"):L"");
        label(c,x,y,w,25,buf,F_SMALL,t->muted,0);y+=28;
    }
    int part=(w+8)/4;
    button(c,CU_START,x,y,part-8,36,p?W("重新分析","Rescan"):W("开始分析","Analyze"),p?0:1,true);
    button(c,CP_ALL,x+part,y,part-8,36,W("全选可估算项","Select eligible"),0,s->count<s->possible);
    button(c,CP_CLEAR_SELECTION,x+part*2,y,part-8,36,W("取消全选","Clear"),0,s->count!=0);
    button(c,CP_START,x+part*3,y,part-8,36,W("复核估算","Review"),1,s->count!=0);y+=46;
    y=line(c,x,y,w,W("仅估算已知占用。可恢复移出已禁用，同卷移动释放 0 B。外部清理结果未核实。","Estimates only. Recovery moves are off and free 0 B. External outcomes are unverified."),false);
    if(p){
        p->shown=0;
        y=group_row(c,x,y,w,page,CU_GROUPS);
        if(p->allOpen)for(int j=CU_EDGE;j<=CU_FIREFOX;j++)if(page->groups[j].files)y=group_row(c,x+16,y,w-16,page,(CuGroup)j);
        y=group_row(c,x,y,w,page,CU_WINDOWS);
        if(page->group_count[CU_USER_RULE])y=group_row(c,x,y,w,page,CU_USER_RULE);
    }else{
        y=line(c,x,y,w,W("关闭浏览器后重新分析，可选择网页缓存估算容量。","Close browsers before scanning to estimate selected web caches."),false);
    }
    int third=(w-12)/3;
    button(c,CU_STORAGE,x,y+6,third,34,W("Windows 存储","Windows Storage"),0,true);
    button(c,CP_GUIDE,x+third+6,y+6,third,34,W("浏览器管理指引","Browser controls"),0,true);
    button(c,CP_BIN,x+2*third+12,y+6,third,34,W("打开回收站","Recycle Bin"),0,true);y+=50;
    if(p){
        button(c,CP_RULES,x,y,w,32,p->rulesOpen?W("收起检测详情","Hide detection details"):W("查看检测详情","Detection details"),0,true);y+=42;
    }
    return y;
}
