#include "automation_ui.h"
#include "cache_plan.h"
#include <objbase.h>
#include <shellapi.h>
#define WORDS(zh,en) ex_word(a,L##zh,L##en)

static const wchar_t *cat_label(App *a,unsigned category)
{
    return category==CU_SYSTEM ? WORDS("Windows","Windows") : WORDS("应用","Apps");
}
static const wchar_t *status_label(App *a,CuStatus s)
{
    const wchar_t *zh[]={L"已发现",L"未发现",L"目标为空",L"应用运行中",L"文件占用",L"访问被拒绝",L"部分完成",L"受保护或不支持",L"未知",L"检测失败"};
    const wchar_t *en[]={L"Found",L"Not found",L"Empty",L"App running",L"In use",L"Denied",L"Incomplete",L"Unavailable",L"Unknown",L"Error"};
    return ex_word(a,zh[s],en[s]);
}
static CleanupPage *page(App *a)
{
    if(!a->cleanup){a->cleanup=calloc(1,sizeof(*a->cleanup));if(a->cleanup){a->cleanup->scope=CU_ALL;a->cleanup->expanded=CU_GROUPS;}}
    return a->cleanup;
}
bool cu_ui_busy(const App *a){return a->cleanup && a->cleanup->thread;}
void cu_ui_cancel(App *a){if(cu_ui_busy(a))SetEvent(a->cleanup->cancel);}
static bool progress(size_t rows,uint64_t files,void *ctx)
{
    CleanupPage *p=ctx;InterlockedExchange64(&p->observed,(LONG64)files);
    if(WaitForSingleObject(p->cancel,0)!=WAIT_TIMEOUT)return false;
    LONG n=(LONG)(rows>LONG_MAX?LONG_MAX:rows);
    if(InterlockedExchange(&p->progress,n)!=n && !InterlockedExchange(&p->queued,1))PostMessageW(p->window,CU_NOTIFY,0,0);
    return true;
}
static DWORD WINAPI worker(void *ctx)
{
    CleanupPage *p=ctx;
    HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
    if(FAILED(hr))p->result.error=(DWORD)hr;
    else{
        DWORD e=cu_detect(&p->options,&p->result);
        if(!e)e=cu_summary(&p->result,p->scope,CU_GROUPS,&p->total);
        for(unsigned i=0;!e && i<CU_GROUPS;i++)
            e=cu_summary(&p->result,p->scope,(CuGroup)i,&p->groups[i]);
        if(e)p->result.error=e;
        else cache_prepare(p);
        CoUninitialize();
    }
    PostMessageW(p->window,CU_NOTIFY,0,0);return 0;
}
bool cu_ui_collect(App *a)
{
    CleanupPage *p=a->cleanup;
    if(!p || !p->thread || WaitForSingleObject(p->thread,0)!=WAIT_OBJECT_0)return false;
    CloseHandle(p->thread);CloseHandle(p->cancel);p->thread=p->cancel=NULL;p->completed=true;am_unlock(a);
#ifdef CU_FIXTURE
    if(p->handling){cache_finish(a,p);return true;}
#endif
    if(p->result.error)return true;
    GetLocalTime(&p->at);recent_save(a,true);
    for(size_t i=0;i<p->result.count;i++)p->group_count[p->result.items[i].rule.group]++;
    return true;
}
static void reset_result(CleanupPage *p)
{
    cache_free(p);recent_rules_free(p);cu_dispose(&p->result);
    p->completed=p->restored=p->retired=false;p->expanded=CU_GROUPS;
    p->offset=p->visible_count=0;
    memset(p->group_count,0,sizeof(p->group_count));
    memset(p->groups,0,sizeof(p->groups));
    memset(&p->total,0,sizeof(p->total));
}
void cu_ui_release(App *a)
{
    CleanupPage *p=a->cleanup;if(!p)return;
    if(p->thread){SetEvent(p->cancel);WaitForSingleObject(p->thread,INFINITE);CloseHandle(p->thread);CloseHandle(p->cancel);}
    cache_free(p);recent_rules_free(p);cu_dispose(&p->result);free(p);a->cleanup=NULL;
}
static void start(App *a,CleanupPage *p)
{
    if(p->thread || !am_lock(a,true))return;
    reset_result(p);
    p->observed=0;p->progress=p->queued=0;p->window=a->hwnd;
    p->options=(CuOptions){p->scope,NULL,progress,p};
    int n=swprintf(p->config,ARRAYSIZE(p->config),L"%ls\\config\\cleanup.rules",a->baseDir);
    if(n<0 || (size_t)n>=ARRAYSIZE(p->config)){am_unlock(a);p->result.error=ERROR_FILENAME_EXCED_RANGE;p->completed=true;return;}
    p->options.rules_file=p->config;
    p->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    if(p->cancel)p->thread=CreateThread(NULL,0,worker,p,0,NULL);
    if(!p->thread){p->result.error=GetLastError();am_unlock(a);if(p->cancel)CloseHandle(p->cancel);p->cancel=NULL;p->completed=true;}
}
static void sizes(App *a,const CuTotals *t,wchar_t *logical,wchar_t *allocated)
{
    const wchar_t *unknown=WORDS("未知","Unknown");
    if(!t->files && t->incomplete)wcscpy_s(logical,64,unknown);
    else if(!t->logical)wcscpy_s(logical,64,L"0 B");
    else size_text(a,t->logical,logical,64);
    if((t->incomplete || t->unknown) && t->files==t->unknown)wcscpy_s(allocated,64,unknown);
    else if(!t->allocated)wcscpy_s(allocated,64,L"0 B");
    else size_text(a,t->allocated,allocated,64);
}
static void detail(App *a,const CuCandidate *c)
{
    const CuRule *r=&c->rule;
    size_t cap=wcslen(c->path)+wcslen(r->name)+wcslen(r->impact)+wcslen(r->impact_zh)+
               wcslen(r->match)+wcslen(r->exclude)+2048;
    wchar_t *s=calloc(cap,sizeof(*s));
    if(!s)return;
    const CuTotals *t=&c->totals;
    wchar_t logical[64],allocated[64];
    sizes(a,t,logical,allocated);
    if(t->files || !t->incomplete)swprintf(logical,64,L"%llu B",t->logical);
    if(t->files>t->unknown || (!t->unknown && !t->incomplete))swprintf(allocated,64,L"%llu B",t->allocated);
    if(!c->target_exists && !t->files){
        wcscpy_s(logical,64,WORDS("未测得","Not measured"));
        wcscpy_s(allocated,64,WORDS("未测得","Not measured"));
    }
    swprintf(s,cap,L"%ls  ·  %ls  ·  R%u  ·  %ls%ls\n%ls\n\n%ls\n%ls\n%ls  %ls\n%ls  %ls%ls%ls\n\n"
        L"%ls  %llu     %ls  %ls\n%ls  %ls     %ls  %llu\n%ls  %llu     %ls  %llu\n\n%ls  %ls\n%ls\n%ls  %lu",
        cat_label(a,r->category),cu_group_name(r->group),r->risk,status_label(a,c->status),
        t->incomplete?WORDS("  ·  统计不完整","  ·  Incomplete"):L"",r->id,
        ex_word(a,r->purpose_zh,r->purpose),ex_path(c->path),
        WORDS("识别依据","Matched by"),r->match,WORDS("规则范围","Rule scope"),r->target[0]?r->target:L"%TEMP%",
        *r->exclude?WORDS("  排除 ","  Excluding "):L"",r->exclude,
        WORDS("已识别文件","Files observed"),t->files,WORDS("逻辑大小","Logical"),logical,
        WORDS("已知分配","Known allocation"),allocated,WORDS("分配未知的文件","Unknown allocations"),t->unknown,
        WORDS("用途未知，未计入","Unrecognized"),c->unrecognized,WORDS("受保护，未计入","Protected"),c->protected_entries,
        WORDS("影响","Impact"),ex_word(a,r->impact_zh,r->impact),
        cu_management_uri(r)?WORDS("管理入口 · 本页的「Windows 存储设置」","Manage via Windows Storage settings on this page"):
                            WORDS("浏览器内按 Ctrl+Shift+Del，核对并只选缓存","In the browser use Ctrl+Shift+Del. Select only cache."),
        WORDS("系统状态码","System code"),c->error);
    gui_message(a,s,ex_word(a,r->name_zh,r->name),MB_OK|MB_ICONINFORMATION);
    free(s);
}
void cu_ui_action(App *a,int id)
{
    CleanupPage *p=page(a);
    if(!p)return;
    if(id==CU_CANCEL){cu_ui_cancel(a);return;}
    if(p->thread || recent_busy(a) || a->report)return;
    if(p->plan && p->plan->stage==ASK && id==CU_STORAGE)return;
    if(cache_action(a,p,id)){gui_redraw(a);return;}
    if(id==CU_SCOPE || id==CU_SCOPE+1 || id==CU_UNIFIED){
        unsigned next=id==CU_UNIFIED?CU_ALL:id==CU_SCOPE?CU_SYSTEM:CU_APPLICATIONS;
        if(a->report)return;
        if(next!=p->scope){reset_result(p);p->scope=next;}
    }else if(id==CU_START)start(a,p);
    else if(id==CU_STORAGE && (p->scope==CU_SYSTEM || p->scope==CU_ALL)){
#ifdef CU_FIXTURE
        a->banner=T_cancelled;
#else
        if((INT_PTR)ShellExecuteW(a->hwnd,L"open",L"ms-settings:storagesense",NULL,NULL,SW_SHOWNORMAL)<=32)
            gui_message(a,WORDS("无法打开设置。请在 Windows 中选择「系统 → 存储」。",
                "Unable to open Settings. In Windows, choose System > Storage."),L"DSVM",MB_OK|MB_ICONWARNING);
#endif
        return;
    }else if(id>=CU_EXPAND+CU_EDGE && id<CU_EXPAND+CU_GROUPS && p->scope==CU_APPLICATIONS &&
             p->completed && p->group_count[id-CU_EXPAND]){
        CuGroup g=(CuGroup)(id-CU_EXPAND);
        p->expanded=p->expanded==g?CU_GROUPS:g;p->offset=p->visible_count=0;
    }else if(id==CU_PREV && p->offset>=ARRAYSIZE(p->visible))p->offset-=ARRAYSIZE(p->visible);
    else if(id==CU_NEXT && (p->scope==CU_ALL?p->result.count:p->expanded<CU_GROUPS?p->group_count[p->expanded]:0)>p->offset+ARRAYSIZE(p->visible))
        p->offset+=ARRAYSIZE(p->visible);
    else if(id>=CU_DETAIL && id<CU_DETAIL+(int)p->visible_count){
        detail(a,p->result.items+p->visible[id-CU_DETAIL]);return;
    }
    a->scroll=0;gui_redraw(a);
}

static int group_card(Canvas *c,int x,int y,int w,CuGroup group)
{
    App *a=c->a;CleanupPage *p=a->cleanup;Theme *t=&a->theme;
    int id=CU_EXPAND+(int)group;
    bool open=p->expanded==group;
    const CuTotals *s=p->groups+group;
    wchar_t line[160],logical[64],allocated[64];sizes(a,s,logical,allocated);
    box(c,x,y,w,62,8,open || a->hot==id?t->selected:t->surface,a->focus==id?t->ink:t->line);
    COLORREF hue=semantic(t,group==CU_EDGE?L"@directory":group==CU_FIREFOX?L"game-resource":group==CU_CHROME?L"user":L"application");
    label(c,x+12,y,26,62,group==CU_USER_RULE?L"\xe713":L"\xe774",F_ICON,hue,DT_CENTER);
    if(p->total.logical)bar(c,x+50,y+54,w-104,4,ratio_of(s->logical,p->total.logical),hue);
    label(c,x+50,y+6,w-95,24,group==CU_USER_RULE?WORDS("自定义规则","Custom rules"):cu_group_name(group),F_BODY,t->ink,0);
    swprintf(line,ARRAYSIZE(line),WORDS("%llu 个文件   ·   逻辑 %ls%ls","%llu files   ·   Logical %ls%ls"),
        s->files,logical,s->incomplete?WORDS("   ·   不完整","   ·   Partial"):L"");
    bool no_match=!s->incomplete && !s->files;
    label(c,x+50,y+30,w>=540?w-312:w-96,24,no_match?WORDS("未发现匹配项","No matching items"):line,F_SMALL,t->muted,0);
    if(w>=540 && !no_match){
        swprintf(line,ARRAYSIZE(line),WORDS("已知分配  %ls","Known allocation  %ls"),allocated);
        label(c,x+w-250,y,200,62,line,F_BODY,t->ink,DT_RIGHT);
    }
    label(c,x+w-38,y,28,62,open?L"\uE70E":L"\uE70D",F_ICON,t->ink,DT_CENTER);
    hit(c,id,x,y,w,62,true);
    return y+69;
}
static const wchar_t *item_icon(const CuRule *r)
{
    if(!wcscmp(r->id,L"system.thumbnails"))return L"\uE91B";
    if(!wcscmp(r->id,L"system.directx") || wcsstr(r->id,L".gpucache"))return L"\uE950";
    if(!wcscmp(r->id,L"system.update-download"))return L"\uE895";
    if(!wcscmp(r->id,L"system.delivery-optimization"))return L"\uE8EF";
    if(wcsstr(r->id,L".code-cache"))return L"\uE943";
    return r->group==CU_WINDOWS || r->group==CU_USER_RULE?L"\uE8B7":L"\uE774";
}
static int item_card(Canvas *c,int x,int y,int w,size_t row)
{
    App *a=c->a;CleanupPage *p=a->cleanup;Theme *t=&a->theme;
    CuCandidate *v=p->result.items+row;const CuRule *r=&v->rule;
    const CuTotals *s=&v->totals;
    int id=CU_DETAIL+(int)p->visible_count;
    p->visible[p->visible_count++]=row;
    int h=w<520?141:120;
    wchar_t line[256],logical[64],allocated[64];sizes(a,s,logical,allocated);
    box(c,x,y,w,h,8,a->hot==id?t->selected:t->surface,a->focus==id?t->ink:t->line);
    COLORREF tint=semantic(t,r->group==CU_WINDOWS?L"system":L"application");
    label(c,x+11,y+9,28,25,item_icon(r),F_ICON,tint,DT_CENTER);
    if(p->total.logical)bar(c,x+16,y+h-10,w-32,4,ratio_of(s->logical,p->total.logical),tint);
    label(c,x+47,y+7,w-78,27,ex_word(a,r->name_zh,r->name),F_BODY,t->ink,0);
    label(c,x+w-34,y+8,24,24,L"\uE76C",F_ICON,t->muted,DT_CENTER);
    label(c,x+16,y+36,w-32,21,ex_word(a,r->purpose_zh,r->purpose),F_SMALL,t->muted,0);
    swprintf(line,ARRAYSIZE(line),L"%.72ls   ·   %.158ls",r->group==CU_USER_RULE?WORDS("自定义","Custom"):cu_group_name(r->group),ex_path(v->path));
    label(c,x+16,y+57,w-32,21,line,F_SMALL,t->muted,DT_PATH_ELLIPSIS);
    swprintf(line,ARRAYSIZE(line),L"%ls%ls",status_label(a,v->status),
             s->incomplete?WORDS("  ·  不完整","  ·  Partial"):L"");
    label(c,x+16,y+83,w<520?w-32:176,24,line,F_SMALL,t->ink,0);
    if(!v->target_exists && !s->files)
        wcscpy_s(line,ARRAYSIZE(line),v->status==CU_NOT_FOUND?WORDS("未发现匹配项","No match"):WORDS("数量及空间未知","Count and size unknown"));
    else swprintf(line,ARRAYSIZE(line),WORDS("文件 %ls   ·   已知占用 %ls   ·   未知 %llu","Logical %ls   ·   Known %ls   ·   Unknown %llu"),
                  logical,allocated,s->unknown);
    label(c,x+(w<520?16:194),y+(w<520?106:83),w-(w<520?32:210),24,line,F_SMALL,t->ink,w<520?0:DT_RIGHT);
    hit(c,id,x,y,w,h,true);
    return y+h+8;
}
int cu_ui_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;CleanupPage *p=page(a);Theme *t=&a->theme;if(!p)return y;
    if(p->handling || (!p->thread && p->plan && p->plan->stage!=REVIEW))return cache_draw(c,x,y,w,p);
    wchar_t line[320],logical[64],allocated[64];
    int half=w<510?(w-16)/3:144;
    button(c,CU_UNIFIED,x,y,half,30,WORDS("全部来源","All sources"),p->scope==CU_ALL?2:0,!p->thread);
    for(int i=0;i<2;i++){
        unsigned cat=1u<<i;
        button(c,CU_SCOPE+i,x+(i+1)*(half+8),y,half,30,cat_label(a,cat),p->scope==cat?2:0,!p->thread);
    }
    y+=38;
    if(p->scope==CU_ALL && !p->thread && !p->restored && !p->result.error && !p->result.cancelled &&
       (p->plan || !p->completed)){
        y=cache_draw(c,x,y,w,p);
        if(!p->plan || !p->plan->rulesOpen)return y;
        goto rules;
    }
    button(c,p->thread?CU_CANCEL:CU_START,x,y,116,34,
        p->thread?WORDS("取消","Cancel"):p->completed?WORDS("重新检测","Scan again"):WORDS("开始检测","Detect"),1,true);
    if(p->scope!=CU_APPLICATIONS)
        button(c,CU_STORAGE,x+124,y,w-124<214?w-124:214,34,WORDS("Windows 存储设置","Windows Storage settings"),0,!p->thread);
    else label(c,x+128,y,w-128,34,WORDS("浏览器内按 Ctrl+Shift+Del，核对并只选缓存","In the browser use Ctrl+Shift+Del. Select only cache."),F_SMALL,t->muted,0);
    y+=44;
    label(c,x,y,w,22,WORDS("只读检测 · 如需选择，请使用全部来源重新分析","Detection only · Rescan All sources to select files."),F_SMALL,t->muted,0);
    y+=32;
    if(p->thread){
        swprintf(line,ARRAYSIZE(line),WORDS("正在检测  ·  %ld 个目标","Detecting  ·  %ld targets"),InterlockedCompareExchange(&p->progress,0,0));
        label(c,x,y,w,30,line,F_SUBTITLE,t->ink,0);return y+40;
    }
    if(!p->completed){
        label(c,x,y,w,28,p->scope==CU_ALL?WORDS("一次查看临时文件、系统缓存与应用缓存","Check temporary files, Windows caches and app caches together"):p->scope!=CU_APPLICATIONS?WORDS("临时文件、缩略图、着色器与更新缓存","Temporary files, thumbnails, shaders and updates"):
              WORDS("检测后可展开应用，查看各项缓存。","Expand applications after detection to inspect caches."),F_BODY,t->ink,0);
        return y+40;
    }
    if(p->result.error){
        swprintf(line,ARRAYSIZE(line),WORDS("检测失败  ·  错误 %lu  ·  规则行 %zu","Detection failed  ·  Error %lu  ·  Rule line %zu"),p->result.error,p->result.error_line);
        label(c,x,y,w,30,line,F_BODY,t->ink,0);return y+40;
    }
    sizes(a,&p->total,logical,allocated);
    const wchar_t *state=p->result.cancelled?WORDS("已取消 · 不完整","Cancelled · Incomplete"):
        p->total.incomplete?WORDS("统计不完整","Incomplete"):WORDS("检测完成","Complete");
    swprintf(line,ARRAYSIZE(line),WORDS("%ls   ·   已识别 %llu 个文件","%ls   ·   %llu files identified"),state,p->total.files);
    label(c,x,y,w,28,line,F_SUBTITLE,t->ink,0);y+=29;
    swprintf(line,ARRAYSIZE(line),WORDS("文件大小 %ls   ·   已知占用 %ls   ·   占用未知 %llu 项","Logical %ls   ·   Known allocation %ls   ·   Unknown %llu"),
             logical,allocated,p->total.unknown);
    label(c,x,y,w,24,line,F_BODY,t->ink,0);y+=34;
rules:
    p->visible_count=0;
    if(p->restored){
        swprintf(line,320,WORDS("上次分析 %04u/%02u/%02u %02u:%02u，位置可能已变化","Last analyzed %04u/%02u/%02u %02u:%02u. Locations may have changed."),
            p->at.wYear,p->at.wMonth,p->at.wDay,p->at.wHour,p->at.wMinute);
        label(c,x,y,w,23,line,F_SMALL,t->muted,0);y+=27;
    }
    if(p->scope==CU_ALL){
        const size_t count=p->result.count;
        if(count>ARRAYSIZE(p->visible)){
            button(c,CU_PREV,x,y,92,28,WORDS("上一页","Previous"),0,p->offset>0);
            button(c,CU_NEXT,x+98,y,92,28,WORDS("下一页","Next"),0,p->offset+ARRAYSIZE(p->visible)<count);
            swprintf(line,320,L"%zu – %zu / %zu",p->offset+1,p->offset+ARRAYSIZE(p->visible)<count?p->offset+ARRAYSIZE(p->visible):count,count);
            label(c,x+206,y,w-210,28,line,F_SMALL,t->muted,0);y+=35;
        }
        for(size_t i=p->offset;i<count && p->visible_count<ARRAYSIZE(p->visible);i++)y=item_card(c,x,y,w,i);
        return y;
    }
    for(unsigned g=0;g<CU_GROUPS;g++){
        if(!p->group_count[g])continue;
        if(g!=CU_WINDOWS){
            y=group_card(c,x,y,w,(CuGroup)g);
            if(g!=(unsigned)p->expanded)continue;
        }
        size_t n=0;
        for(size_t i=0;i<p->result.count && p->visible_count<ARRAYSIZE(p->visible);i++){
            if((unsigned)p->result.items[i].rule.group!=g || n++<p->offset)continue;
            y=item_card(c,x,y,w,i);
        }
        if(p->group_count[g]>ARRAYSIZE(p->visible)){
            button(c,CU_PREV,x,y,94,30,WORDS("上一页","Previous"),0,p->offset>0);
            button(c,CU_NEXT,x+102,y,94,30,WORDS("下一页","Next"),0,p->offset+p->visible_count<p->group_count[g]);
            y+=40;
        }
    }
    return y;
}
