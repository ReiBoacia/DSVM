#include "hub.h"
#include "semantic_ui.h"
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
static bool chinese(const App *a){return *W("中","en")==L'中';}
static const wchar_t *describe(const App *a,unsigned k)
{
    if(k==SEM_BASIC)return W("用文件结构、安装记录和目录判断，不调用模型。","Checks signatures, folders and installs without AI.");
    if(k==SEM_DEEP)return W("在智能分析的基础上，进一步核对部分疑难文件。","Adds a local model review of selected unresolved files.");
    return W("推荐使用智能模式。结合目录、文件结构和本机模型，证据不足时保留未知。","Smart is recommended. It combines folder context, file structure and an offline model.");
}
static int controls(Canvas *c,int x,int y,int w)
{
    App *a=c->a;SemPanel *p=a->sem;Theme *t=&a->theme;bool busy=sm_busy(a);
    bool wide=w>=680;bool ready=p->display.ready;
    int cell=wide?73:(w+5)/3-5;
    int heading=w-(wide?340:88);
    bool summary_link=!busy&&ready&&sm_same(a)&&p->display.ledger.count&&heading>=270;
    label(c,x,y,summary_link?heading-128:heading,39,W("文件分析","File insights"),F_TITLE,t->ink,0);
    if(summary_link)button(c,RC_RESUME,x+heading-126,y+4,122,30,W("查看分类","Categories"),0,true);
    button(c,PR_CLOSE,x+w-78,y+3,78,30,W("返回","Back"),0,true);
    int tx=wide?x+w-328:x;
    if(!wide)y+=42;
    for(int k=0;k<3;k++)button(c,SM_MODE+k,tx+k*(cell+5),y+3,cell,30,sm_mode(a,k),p->mode==(SemMode)k?2:0,!busy);
    y+=wide?44:41;
    wchar_t path[1024]={0};const wchar_t *scope=p->scope;
    if(scope){
        unsigned n=1;for(const wchar_t *q=scope;*q;q++)if(*q=='\n'&&q[1])n++;
        const wchar_t *first=ex_path(scope);size_t len=wcscspn(first,L"\r\n");
        if(n>1)swprintf(path,1024,W("%u 个位置  ·  %.*ls","%u locations  ·  %.*ls"),n,(int)(len<930?len:930),first);
        else gui_copy(path,first,1024);
    }else gui_copy(path,W("请选择文件夹或磁盘","Choose folders or volumes"),1024);
    bool can=scope&&*scope&&!a->job.thread&&!ex_busy(a)&&!recent_busy(a);
    bool cached=(!ready||!sm_same(a)||p->mode!=p->display.result.mode)&&sm_can_use(a)&&scope&&!wcscmp(a->browser->cache.scope,scope);
    box(c,x,y,w,39,8,t->surface,t->line);
    button(c,SM_PICK,x+4,y+4,84,31,W("选择位置","Location"),0,!busy);
    label(c,x+100,y,w-220,39,path,F_SMALL,t->ink,DT_PATH_ELLIPSIS);
    button(c,busy?SM_CANCEL:SM_START,x+w-105,y+4,101,31,
        busy?(p->cancelling?W("取消中","Stopping"):tr(a,T_cancel)):
        ready?W("重新分析","Run again"):W("开始分析","Analyze"),1,busy?!p->cancelling:can);
    y+=46;
    if(cached){
        button(c,SM_USE_CACHE,x,y,w,31,W("使用当前文件列表分析，省去重新扫描","Use the current list and skip the rescan"),0,true);y+=38;
    }
    if(!ready||(!busy&&p->mode!=p->display.result.mode)){
        const wchar_t *mode_note=describe(a,p->mode);
        if(!p->has_kb)mode_note=W("缺少核心知识库，只显示能独立确认的信息。","Core knowledge is missing. Only independent observations are available.");
        else if(p->mode==SEM_DEEP&&!p->has_lrm)mode_note=W("未安装可选深度包。本次仍可运行常规检查。","The optional deep pack is absent. Standard checks still work.");
        else if(p->mode!=SEM_BASIC&&!p->has_so)mode_note=W("缺少轻量模型，仍可使用目录和结构证据。","Lightweight model unavailable. Folder and structure checks remain available.");
        label(c,x,y,w,23,mode_note,F_SMALL,t->muted,0);y+=29;
    }
    return y;
}
static int intro(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;
    y+=12;
    label(c,x,y,w,34,W("空间用在了哪里","Where your space goes"),F_SUBTITLE,t->ink,0);y+=44;
    const wchar_t *name[]={W("软件和游戏","Applications and games"),W("个人文件","Personal files"),W("待确认文件","Files to review")};
    const wchar_t *desc[]={W("查看各安装目录占用，区分程序组件与第三方依赖。","Compare install folders, components and third-party libraries."),
        W("按视频、图片、文档等用途查看大小和所在位置。","Browse videos, pictures and documents by size and location."),
        W("保留已有线索，可单独复核一个文件或目录。","Keep known facts and review a single file or folder in depth.")};
    const wchar_t *icon[]={L"\xe7fc",L"\xe8b7",L"\xe946"};
    for(int i=0;i<3;i++){
        box(c,x,y,w,72,10,t->surface,t->line);
        box(c,x+13,y+14,44,44,9,t->selected,t->selected);label(c,x+13,y+14,44,44,icon[i],F_ICON,t->ink,DT_CENTER);
        label(c,x+72,y+7,w-84,28,name[i],F_BODY,t->ink,0);
        label(c,x+72,y+34,w-84,26,desc[i],F_SMALL,t->muted,0);y+=81;
    }
    label(c,x,y,w,24,p->mode!=SEM_DEEP&&!p->has_lrm?
        W("基础和智能模式可独立运行。深度复核需要可选模型包。","Basic and Smart run independently. Deep review needs the optional pack."):
        W("文件只在本机读取。关闭程序后不保留用途推理结果。","Read-only analysis. Insights stay in this session."),F_SMALL,t->muted,0);
    return y+32;
}
static int working(Canvas *c,int x,int y,int w)
{
    App *a=c->a;SemPanel *p=a->sem;Theme *t=&a->theme;
    DsvmTaskProgress scan;SemProgress stage;bool sem;
    sm_status(a,&scan,&stage,&sem);
    wchar_t b[260],size[64];size_text(a,scan.logical,size,64);
    const wchar_t *name=p->searching?W("筛选结果","Filtering results"):
        sem?sem_stage_name(stage.stage,chinese(a)):W("清点文件","Reading inventory");
    box(c,x,y,w,160,12,t->surface,t->line);
    label(c,x+18,y+11,w-134,34,name,F_SUBTITLE,t->ink,0);
    swprintf(b,260,L"%.1f s",(double)(GetTickCount64()-p->start)/1000);
    label(c,x+w-125,y+13,106,30,b,F_BODY,t->muted,DT_RIGHT);
    if(sem){
        swprintf(b,260,W("当前步骤   %llu / %llu   ·   %llu 个文件   ·   %ls","This step   %llu / %llu   ·   %llu files   ·   %ls"),
             stage.done,stage.total,scan.files,size);
    }else if(p->searching)gui_copy(b,W("正在按用途与关键词筛选。","Matching purposes and search terms."),260);
    else swprintf(b,260,W("已发现 %llu 个文件    ·    %ls","Found %llu files    ·    %ls"),scan.files,size);
    label(c,x+18,y+48,w-36,24,b,F_BODY,t->ink,0);
    if(sem&&stage.total)bar(c,x+18,y+84,w-36,6,ratio_of(stage.done,stage.total),t->accent);
    else{
        int pos=(int)((GetTickCount64()-p->start)%2400);if(pos>1200)pos=2400-pos;
        int span=w-36,len=span/5;bar(c,x+18,y+84,span,6,0,t->accent);
        box(c,x+18+pos*(span-len)/1200,y+84,len,6,3,t->accent,t->accent);
    }
    if(sem){
        size_text(a,stage.bytes,size,64);
        swprintf(b,260,W("检查 %llu 次  ·  已读取 %ls","Checks %llu  ·  Read %ls"),
            stage.probes,size);
    }else gui_copy(b,W("取消后保留上一次成功的结果。","Stopping keeps the last completed result."),260);
    label(c,x+18,y+105,w-36,32,b,F_SMALL,t->muted,0);
    return y+176;
}
static int metrics(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;
    SmSet *s=&p->display;DsvmSemantic *o=&s->result;bool zh=chinese(a);
    wchar_t text[632],val[64],amount[64];
    size_text(a,o->bytes_read,val,64);size_text(a,o->eligible.charged,amount,64);
    swprintf(text,632,W("清点 %.2f 秒  ·  总计 %.2f 秒  ·  读取 %ls  ·  %llu 次探测","Inventory %.2f s   ·   Total %.2f s   ·   Read %ls   ·   %llu probes"),
        s->scan_ms/1000.,s->total_ms/1000.,val,o->probes);
    if(s->borrowed)swprintf(text,632,W("复用已有清单  ·  本轮识别 %.2f 秒  ·  读取 %ls  ·  %llu 次探测",
        "Inventory reused   ·   Analysis %.2f s   ·   Read %ls   ·   %llu probes"),s->total_ms/1000.,val,o->probes);
    label(c,x,y,w,28,text,F_SMALL,t->ink,0);y+=32;
    swprintf(text,632,W("已知实际占用 %ls   ·   已复用 %llu 条   ·   部分未读 %llu   ·   读取拒绝 %llu","Known disk usage %ls   ·   Reused %llu   ·   Skipped %llu   ·   Denied %llu"),
        amount,o->history_hits,o->skipped,o->denied);
    label(c,x,y,w,26,text,F_SMALL,t->muted,0);y+=34;
    swprintf(text,632,W("实际占用未知 %llu 项  ·  硬链接已在别处计入 %llu 条  ·  逻辑大小按路径统计",
        "Unknown allocation for %llu items   ·   %llu aliases counted elsewhere   ·   Logical size counts paths"),
        o->allocation[SA_ALLOCATION_UNKNOWN].files,o->allocation[SA_ALREADY_COUNTED].files);
    label(c,x,y,w,26,text,F_SMALL,t->muted,0);y+=32;
    label(c,x,y,w,29,W("文件归属与空间","Membership and space"),F_SUBTITLE,t->ink,0);y+=33;
    for(unsigned j=0;j<SA_COUNT;j++){
        static const unsigned order[]={SA_VERIFIED,SA_CANDIDATE,SA_LOCATION,SA_CONFLICT,SA_UNRESOLVED};
        unsigned k=order[j];const SemVolume *space=o->attribution+k;
        size_text(a,space->bytes,val,64);size_text(a,space->charged,amount,64);
        swprintf(text,632,W("%llu 项   ·   逻辑 %ls   ·   已知占用 %ls","%llu files   ·   Logical %ls   ·   Known on disk %ls"),space->files,val,amount);
        int start=w>=600?188:w*4/10;
        label(c,x,y,start-6,25,sem_attribution_text(k,zh),F_SMALL,t->ink,0);
        label(c,x+start,y,w-start,25,text,F_SMALL,t->muted,DT_RIGHT);y+=28;
    }
    y+=7;
    for(unsigned k=0;k<SL_COUNT;k++){
        const SemCoverage *m=o->levels+k;
        size_text(a,m->checked.bytes,val,64);
        swprintf(text,632,W("L%u   %ls    ·    已核实 %llu 项    ·    %ls","L%u   %ls    ·    Verified %llu    ·    %ls"),
            k+1,sem_level_name(k,zh),m->checked.files,val);
        box(c,x,y,w,63,7,t->surface,t->line);
        label(c,x+13,y+2,w-26,28,text,F_BODY,t->ink,0);
        swprintf(text,632,W("推断 %llu     提示 %llu     冲突 %llu     缺少证据 %llu","Inferred %llu    Hints %llu    Conflicts %llu    Missing %llu"),
            m->likely.files,m->hint.files,m->conflict.files,m->missing.files);
        label(c,x+13,y+29,w-26,24,text,F_SMALL,t->muted,0);y+=69;
    }
    swprintf(text,632,W("文件归属已核实 %llu 项  ·  模块或模组 %llu 项  ·  归属冲突 %llu 项",
        "Verified membership %llu   ·   Module or mod %llu   ·   Conflicts %llu"),
        o->owners.checked.files,o->modules.checked.files,o->owners.conflict.files);
    label(c,x,y,w,26,text,F_SMALL,t->ink,0);y+=27;
    if(o->public_loaded){
        swprintf(text,632,W("公开索引   Steam 相符 %llu  ·  WinGet 相符 %llu  ·  引擎相符 %llu / 待核对 %llu",
            "Offline catalog   Steam %llu   ·   WinGet %llu   ·   Engine matches %llu / Review %llu"),
            o->public_agree,o->winget_matches,o->engine_agree,o->engine_review);
    }else if(o->public_error)swprintf(text,632,W("公开索引不可用（%lu），已保留其他本地判断","Public index unavailable (%lu). Other local checks are retained"),o->public_error);
    else gui_copy(text,W("本次未使用公开索引","Public index off for this run"),632);
    label(c,x,y,w,26,text,F_SMALL,o->public_error?t->ink:t->muted,0);y+=29;
    if(o->layout_error||o->layout_index){
        if(o->layout_index)swprintf(text,632,W("目录模板   文件候选 %llu  ·  仅位置 %llu  ·  同级冲突 %llu",
            "Layouts   File candidates %llu   ·   Location only %llu   ·   Ties %llu"),
            o->layout_files,o->layout_locations,o->layout_ties);
        else swprintf(text,632,W("目录模板不可用（%lu），保留独立证据","Layout pack unavailable (%lu). Other evidence retained."),o->layout_error);
        label(c,x,y,w,26,text,F_SMALL,t->muted,0);y+=29;
    }
    swprintf(text,632,W("SO   %llu 次推理  ·  通过校验 %llu    /    LRM   %llu 次推理  ·  通过校验 %llu",
        "SO   %llu calls  ·  %llu verified    /    LRM   %llu calls  ·  %llu verified"),o->so_calls,o->so_accepted,o->lrm_calls,o->lrm_accepted);
    label(c,x,y,w,30,text,F_SMALL,t->ink,0);y+=29;
    swprintf(text,632,W("LRM 补证 %llu 次  ·  新证据 %llu 条  ·  组件错误码  %lu / %lu / %lu",
        "LRM requests %llu  ·  New evidence %llu  ·  Component errors  %lu / %lu / %lu"),
        o->lrm_requests,o->lrm_new_evidence,o->dkb_error,o->so_error,o->lrm_error);
    label(c,x,y,w,26,text,F_SMALL,t->muted,0);y+=31;
    if(o->mode==SEM_DEEP){
        rc_result_status(a,o,text,632);
        label(c,x,y,w,26,text,F_BODY,t->ink,0);y+=27;
        swprintf(text,632,W("显卡 %llu 次  ·  处理器 %llu 次  ·  显卡层数 %u / %u  ·  特化适配器 %ls",
            "GPU %llu calls  ·  CPU %llu calls  ·  GPU layers %u / %u  ·  adapter %ls"),
            o->lrm_gpu_calls,o->lrm_cpu_calls,o->lrm_cuda_info.layers,o->lrm_device.total_layers,
            o->lrm_device.adapter?W("已加载","loaded"):W("未加载","not loaded"));
        label(c,x,y,w,26,text,F_SMALL,t->muted,0);y+=31;
    }
    int half=(w-6)/2;
    button(c,SM_FILTER+SM_MODEL,x,y,half,32,W("查看模型参与项","Model-reviewed files"),0,true);
    button(c,SM_CLEAR,x+half+6,y,w-half-6,32,W("关闭语义结果","Close insights"),0,true);
    return y+44;
}
static int summary(Canvas *c,int x,int y,int w)
{
    App *a=c->a;SemPanel *p=a->sem;SmSet *s=&p->display;DsvmSemantic *o=&s->result;
    Theme *t=&a->theme;wchar_t b[512],size[64];
    size_text(a,o->eligible.bytes,size,64);
    const wchar_t *how=s->focus_file?W("单文件复核","File review"):s->focus_dir?W("目录复核","Folder review"):sm_mode(a,o->mode);
    if(w>=750&&o->count&&o->eligible.bytes){
        SemVolume known=o->levels[SL_USE].checked;
        swprintf(b,512,W("%ls   ·   %zu 个文件，%ls   ·   已知用途 %llu 项（%.1f%%），占逻辑大小 %.1f%%   ·   待确认 %llu 项",
            "%ls   ·   %zu files, %ls   ·   %llu known (%.1f%%), %.1f%% of logical size   ·   %llu pending"),
            how,o->count,size,known.files,100.0*ratio_of(known.files,o->count),
            100.0*ratio_of(known.bytes,o->eligible.bytes),o->unclassified.files);
    }else swprintf(b,512,W("%ls   ·   %zu 个文件   ·   %ls   ·   已知用途 %llu   ·   待确认 %llu",
        "%ls   ·   %zu files   ·   %ls   ·   %llu known   ·   %llu pending"),
        how,o->count,size,o->levels[SL_USE].checked.files,o->unclassified.files);
    label(c,x,y,w-100,29,b,F_SMALL,t->ink,0);
    button(c,SM_SUMMARY,x+w-92,y,92,28,p->more?W("文件列表","Results"):W("高级详情","Details"),p->more?2:0,true);y+=34;
    if(o->mode==SEM_DEEP&&!p->error){
        rc_result_status(a,o,b,512);
        label(c,x,y,w,24,b,F_SMALL,t->muted,0);y+=26;
    }
    bool changed=!p->scope||wcscmp(p->scope,s->scope);
    if(sm_previous(a)){
        label(c,x,y,w,23,W("下方是上一次的结果。此位置已有不同的文件清单，需要重新识别。",
            "Previous results. The inventory for this location has changed. Identify it again."),F_SMALL,t->ink,0);y+=27;
    }
    if(s->partial||o->limited||!o->dkb||o->public_error||o->layout_error||o->so_error||changed||o->lrm_limited||o->lrm_error){
        const wchar_t *warning=!o->dkb?W("知识库不可用","Knowledge unavailable"):changed?W("仍显示之前的位置","Previous scope"):
            s->partial?W("部分位置未能清点","Partial scan"):o->limited?W("部分检查超出预算","Some checks reached limits"):
            o->public_error?W("公开知识索引不可用，保留基础知识库","Public index unavailable. Core database retained"):
            o->layout_error?W("目录模板不可用，其他判断已保留","Folder templates unavailable. Other checks retained"):
            o->so_error?W("轻量模型不可用，保留规则结果","Lightweight model unavailable. Rule results retained"):
            o->lrm_error?W("深度模型未安装或不可用，保留常规结果","Deep pack missing or unavailable. Standard checks retained"):
            W("深度复核达到限额，未处理的项目保留常规判断","Deep limit reached. Other items retain standard results");
        swprintf(b,512,L"%ls  ·  %.398ls",warning,ex_path(s->scope));
        label(c,x,y,w,23,b,F_SMALL,t->muted,DT_PATH_ELLIPSIS);y+=27;
    }
    return y;
}
static void choice(wchar_t *dst,size_t cap,const wchar_t *name)
{
    if(!name||!*name)return;
    size_t n=wcslen(dst);
    if(n&&n+4<cap){gui_copy(dst+n,L"  /  ",cap-n);n=wcslen(dst);}
    if(n+1<cap)gui_copy(dst+n,name,cap-n);
}
static int filters(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;SmFilter *s=&p->view.spec;
    int gap=4;bool compact=w<1020;
    bool wrap=w<854;
    int col=(w+gap)/(wrap?5:compact?SM_NDIM:SM_NDIM+1);
    for(int k=0;k<SM_NDIM;k++){
        int pos=wrap?k%5:!compact&&k>SM_PROGRAMS?k+1:k;
        int span=!compact&&k==SM_PROGRAMS?2:1;
        button(c,SM_DIM+k,x+pos*col,y+(wrap?(k/5)*34:0),col*span-gap,29,
            compact&&k==SM_PROGRAMS?W("安装","Apps"):compact&&k==SM_OWNERS?W("归属","Owner"):
            compact&&k==SM_GROUPS?W("位置","Area"):compact&&k==SM_USES?W("用途","Use"):
            compact&&k==SM_DETAILS?W("细分","Detail"):compact&&k==SM_ATTRIBUTION?W("状态","Status"):
            compact&&k==SM_STORES?W("平台","Store"):sm_dimension(a,k),s->dimension==k?2:0,true);
    }
    y+=wrap?69:35;
    if(s->dimension==SM_PROGRAMS){
        int q=w>=620?98:(w+gap)/3;
        button(c,SM_RANK_ALL,x,y,q-gap,27,W("全部范围","All installs"),!s->group?2:0,true);
        button(c,SM_APP_RANK,x+q,y,q-gap,27,W("软件排行","Apps"),s->group==SG_APP+1?2:0,true);
        button(c,SM_GAME_RANK,x+q*2,y,q-gap,27,W("游戏排行","Games"),s->group==SG_GAME+1?2:0,true);
        if(w>=620)label(c,x+3*q+5,y,w-3*q-5,27,W("按安装位置统计。确证归属见“文件归属”。","Counts install locations. See Owner for verified files."),F_SMALL,t->muted,0);
        y+=32;
    }
    bool wide=w>=670;int items=wide?8:5;
    int step=(w+gap)/items;
    for(unsigned k=0;k<SM_MODEL;k++)
        button(c,SM_FILTER+(int)k,x+(int)k*step,y,step-gap,27,sm_filter(a,k),s->filter==(int)k?2:0,true);
    if(!wide){y+=32;step=(w+gap)/3;}
    int start=wide?x+5*step:x;
    button(c,SM_SEARCH,start,y,step-gap,27,W("搜索…","Find…"),*s->term?2:0,true);
    button(c,SM_RESET,start+step,y,step-gap,27,W("重置","Reset"),0,true);
    button(c,SM_CHARGE,start+2*step,y,x+w-start-2*step,27,s->charge?W("已知占用","On disk"):W("逻辑大小","Logical"),s->charge?2:0,true);
    y+=33;
    const DsvmSemantic *o=&p->display.result;
    bool zh=chinese(a);wchar_t b[1024]={0};
    if(s->drive){
        wchar_t root[72];swprintf(root,72,s->charge?W("%lc:  ·  占整盘","%lc:  ·  %% of drive"):W("%lc:  ·  占当前列表","%lc:  ·  %% of list"),L'A'+s->drive-1);
        choice(b,1024,root);
    }
    if(s->format)choice(b,1024,s->format==1?W("格式待确认","Format unknown"):sem_format_friendly(s->format-1,zh));
    if(s->rcCard&&s->rcCard<=p->display.ledger.count){
        wchar_t name[152],detail[172];
        rc_card_label(a,&p->display,&p->display.ledger.cards[s->rcCard-1],name,152,detail,172);
        choice(b,1024,name);choice(b,1024,detail);
    }
    if(s->directory&&s->directory<=o->dir_count)choice(b,1024,ex_leaf(p->display.inventory.dirs[s->directory-1].directory.path));
    if(s->group)choice(b,1024,sm_bucket(o,SM_GROUPS,s->group-1,zh));
    if(s->platform)choice(b,1024,sm_bucket(o,SM_STORES,s->platform-1,zh));
    if(s->app)choice(b,1024,sm_bucket(o,SM_PROGRAMS,s->app-1,zh));
    if(s->owner)choice(b,1024,sm_bucket(o,SM_OWNERS,s->owner-1,zh));
    if(s->module)choice(b,1024,sm_bucket(o,SM_MODULES,s->module-1,zh));
    if(s->type)choice(b,1024,sm_bucket(o,SM_TYPES,s->type-1,zh));
    if(s->role>=0)choice(b,1024,sm_bucket(o,SM_USES,(unsigned)s->role,zh));
    if(s->detail)choice(b,1024,sm_bucket(o,SM_DETAILS,s->detail-1,zh));
    if(s->attribution)choice(b,1024,sm_bucket(o,SM_ATTRIBUTION,s->attribution-1,zh));
    if(s->filter==SM_MODEL)choice(b,1024,sm_filter(a,SM_MODEL));
    if(*s->term)choice(b,1024,s->term);
    if(*b||p->prior){
        int inset=p->prior?84:0;
        if(inset)button(c,SM_BACK,x,y,78,24,W("上一级","Up"),0,true);
        label(c,x+inset,y,w-inset,24,b,F_SMALL,t->muted,0);y+=30;
    }
    return y;
}
static uint64_t chart_basis(const App *a,const SmView *v)
{
    if(!v->spec.charge||!v->spec.drive)return v->bytes;
    unsigned k=v->spec.drive-1;
    if(k>=26||!a->present[k]||!sm_same(a))return 0;
    const DsvmVolume *drive=a->volumes+k;
    const DsvmVolume *seen=ex_volume(&a->browser->cache,drive->root);
    return seen&&*drive->guid&&!_wcsicmp(seen->guid,drive->guid)&&drive->volume_space_known?
        drive->total:0;
}
static void row(Canvas *c,int x,int y,int w,int h,size_t pos)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;SmView *v=&p->view;
    SmSet *s=&p->display;DsvmSemantic *o=&s->result;
    wchar_t title[560]={0},val[96],detail[570],tag[256];
    uint64_t basis=chart_basis(a,v);
    int id=SM_ROW+(int)(pos-p->offset);
    bool picked=pos==p->picked&&!v->buckets,over=a->hot==id;
    COLORREF bg=picked?t->selected:over?t->raised:t->surface;
    if(picked||over||a->focus==id)box(c,x,y,w,h,4,bg,a->focus==id?t->muted:bg);
    if(picked)box(c,x,y+4,3,h-8,1,t->accent,t->accent);
    bool zh=chinese(a);int num=w>=580?110:89;
    if(v->buckets){
        const SmBucket *b=v->buckets+(p->ascending?v->count-1-pos:pos);
        const wchar_t *name=sm_bucket(o,v->spec.dimension,b->key,zh);
        size_text(a,b->bytes,val,96);
        bool apps=v->spec.dimension==SM_PROGRAMS||v->spec.dimension==SM_OWNERS||v->spec.dimension==SM_MODULES;
        int track=w>=630?w/5:0,percent=w>=720?65:0;
        int info=w>=880&&apps?176:85,kind=w>=770&&apps?154:0;
        int cut=w-track-num-46-percent-info-kind;
        if(w>=880&&apps)swprintf(detail,570,W("用途已知 %llu / %llu 项","Known %llu / %llu"),b->known,b->files);
        else swprintf(detail,570,W("%llu 项","%llu files"),b->files);
        label(c,x+10,y,cut,h,name,F_BODY,t->ink,0);
        int col=x+cut+13;
        if(kind&&b->key){
            const wchar_t *group=b->group<SG_COUNT?sem_group_name(b->group,zh):W("多种归属","Mixed");
            const wchar_t *store=b->platform&&b->platform<SP_COUNT?sem_platform_name(b->platform):L"";
            swprintf(tag,256,L"%ls%ls%ls",group,*store?L" · ":L"",store);
            label(c,col,y,kind-4,h,tag,F_SMALL,t->muted,0);
        }
        col+=kind;
        label(c,col,y,info,h,detail,F_SMALL,t->muted,DT_RIGHT);
        col+=info+12;
        if(track)bar(c,col,y+h/2-3,track,6,ratio_of(b->bytes,basis),b->key?t->accent:t->muted);
        if(percent&&basis){
            rc_percent(b->bytes,basis,tag,256);
            label(c,col+track,y,percent,h,tag,F_SMALL,t->muted,DT_RIGHT);
        }
        label(c,x+w-num-21,y,num,h,val,F_BODY,t->ink,DT_RIGHT);
        label(c,x+w-18,y,16,h,L"›",F_BODY,t->muted,DT_CENTER);
    }else{
        uint32_t idf=sm_id(p,pos);if(idf>=o->count)return;
        const SemFile *r=o->rows+idf;const DsvmEntry *e=s->inventory.entries+idf;
        size_text(a,v->spec.charge?sem_charge(&s->inventory,idf):e->file.logical_bytes,val,96);
        if(v->spec.charge){
            unsigned allocation=sem_allocation(&s->inventory,idf);
            if(allocation==SA_ALREADY_COUNTED)gui_copy(val,W("已计入","Counted"),96);
            else if(allocation==SA_ALLOCATION_UNKNOWN)gui_copy(val,W("占用未知","Unknown"),96);
        }
        sem_description(o,r,zh,title,560);
        SemFact use=r->facts[SL_USE],type=r->facts[SL_TYPE];
        const wchar_t *quality=sem_any_conflict(r)?W("需核对","Conflict"):
            sem_known(use)?W("已核实","Verified"):sem_trust(use)==ST_LIKELY?W("推断","Inferred"):
            sem_known(r->owner_fact)?W("归属已知","Owner"):sem_known(type)?W("类型已知","Type only"):W("待确认","Pending");
        bool two=h>=35;
        int status=w>=700?84:0,percent=w>=840?67:0;
        int last=x+w-num-status-9;
        int line=two?(h+1)/2:h,infoWidth=two?w-num-status-20:(w-num-status-percent)*4/10;
        label(c,x+10,y,infoWidth-6,line,e->file.name,F_BODY,t->ink,DT_END_ELLIPSIS);
        if(two)label(c,x+10,y+line,w-num-20,h-line,title,F_SMALL,t->muted,DT_END_ELLIPSIS);
        else label(c,x+infoWidth+14,y,last-x-infoWidth-19-percent,h,title,F_SMALL,t->muted,DT_END_ELLIPSIS);
        if(status)label(c,last,y,status,line,quality,F_SMALL,t->muted,DT_CENTER);
        label(c,x+w-num-8,y,num,line,val,F_SMALL,t->ink,DT_RIGHT);
        if((two||percent)&&basis&&(!v->spec.charge||sem_allocation(&s->inventory,idf)==SA_ALLOCATED)){
            uint64_t amount=v->spec.charge?sem_charge(&s->inventory,idf):e->file.logical_bytes;
            double pc=100.0*ratio_of(amount,basis);
            if(amount&&pc<.05)gui_copy(tag,L"<0.1%",256);
            else swprintf(tag,256,L"%.1f%%",pc);
            label(c,two?x+w-num-8:last-percent-3,y+(two?line:0),two?num:percent,two?h-line:h,tag,F_SMALL,t->muted,DT_RIGHT);
        }
    }
    hit(c,id,x,y,w,h,true);
}
static int results(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;SmView *v=&p->view;
    y=summary(c,x,y,w);
    if(p->more)return metrics(c,x,y,w);
    y=filters(c,x,y,w);
    wchar_t buf[820],size[64];size_text(a,v->bytes,size,64);
    const wchar_t *arrows=p->ascending?L" ↑":L" ↓";
    const wchar_t *az=p->ascending?L" ↓":L" ↑";
    swprintf(buf,820,L"%ls%ls",W("名称","Name"),v->spec.by_name?az:L"");
    button(c,SM_NAME,x,y,79,25,buf,v->spec.by_name?2:0,v->count>1);
    swprintf(buf,820,L"%ls%ls",W("大小","Size"),v->spec.by_name?L"":arrows);
    button(c,SM_ORDER,x+w-92,y,92,25,buf,v->spec.by_name?0:2,v->count>1);
    swprintf(buf,820,W("%zu 项   ·   %ls%ls","%zu files   ·   %ls%ls"),v->files,size,
        v->spec.charge?W("  已知占用"," on disk"):L"");
    if(v->spec.charge&&(v->unknown||v->alias)){
        swprintf(buf,820,W("%zu 项   ·   已知占用 %ls   ·   %llu 项占用未知   ·   %llu 个硬链接已另计",
            "%zu files  ·  %ls on disk  ·  %llu unknown sizes  ·  %llu links counted elsewhere"),
            v->files,size,v->unknown,v->alias);
    }
    int legend=y;y+=30;
    int foot=v->buckets?40:92;
    int space=a->height-y-foot-47;
    int rh=v->buckets?36:w<520||space>=504?42:space>=420?space/12:29;
    int slots=(a->height-y-foot-47)/rh;
    if(slots<3)slots=3;
    if(slots>SM_MAX_ROWS)slots=SM_MAX_ROWS;
    p->shown=(size_t)slots;
    size_t count=v->count;
    if(count<=p->shown)p->offset=0;
    else if(p->offset>count-p->shown)p->offset=count-p->shown;
    if(count&&p->picked>=count)p->picked=count-1;
    if(p->picked>=p->offset+p->shown)p->picked=p->offset+p->shown-1;
    if(p->picked<p->offset)p->picked=p->offset;
    size_t end=p->offset+p->shown;if(end>count)end=count;
    bool has=count>p->shown;
    int h=slots*rh,width=w-(has?18:0);
    int remain=w-190;
    if(width>=738&&v->buckets){
        int track=(width-4)/5,left=width-track-198;
        remain=left-100;
        label(c,x+left,legend,track+65,25,v->spec.drive&&v->spec.charge?W("占整盘","% of drive"):v->spec.charge?W("占已知空间比例","Share of allocated size"):
              W("占逻辑大小比例","Share of logical size"),F_SMALL,t->muted,DT_CENTER);
    }else if(rh>=35&&!v->buckets){
        if(width>=700){
            remain=width-315;
            label(c,x+width-211,legend,94,25,W("用途状态","Use status"),F_SMALL,t->muted,DT_CENTER);
        }
    }else if(width>=775&&!v->buckets){
        int share=width>=844?67:0;
        int start=(width-198-share)*4/10+16;
        remain=start-97;
        if(share)label(c,x+width-278,legend,share,25,v->spec.drive&&v->spec.charge?W("占整盘","% drive"):W("占比","Share"),F_SMALL,t->muted,DT_RIGHT);
        label(c,x+start,legend,width-start-215-share,25,W("文件说明","Description"),F_SMALL,t->muted,0);
        label(c,x+width-205,legend,84,25,W("用途状态","Use status"),F_SMALL,t->muted,DT_CENTER);
    }
    label(c,x+89,legend,remain,25,buf,F_SMALL,t->muted,0);
    box(c,x,y,w,h,7,t->surface,t->line);
    if(!count)label(c,x+12,y,w-24,h,W("没有符合当前筛选条件的文件","No matching files"),F_BODY,t->muted,DT_CENTER);
    for(size_t j=p->offset;j<end;j++)row(c,x+2,y+(int)(j-p->offset)*rh,width-4,rh,j);
    p->track_h=p->thumb_h=0;
    if(has){
        int span=h-8;int thumb=(int)(p->shown*(size_t)span/count);if(thumb<24)thumb=24;
        p->track_y=y+4+c->yoff;p->track_h=span;p->thumb_h=thumb;
        int top=(int)((size_t)(span-thumb)*p->offset/(count-p->shown));
        box(c,x+w-13,y+4,7,span,4,t->raised,t->raised);
        COLORREF col=a->hot==SM_TRACK||p->dragging?t->ink:t->muted;
        box(c,x+w-13,y+4+top,7,thumb,3,col,col);
        hit(c,SM_TRACK,x+w-18,y,18,h,true);
    }
    y+=h+5;
    button(c,SM_PREV,x,y,43,26,L"‹",0,p->offset>0);
    button(c,SM_NEXT,x+47,y,43,26,L"›",0,end<count);
    swprintf(buf,820,L"%zu–%zu / %zu",count?p->offset+1:0,end,count);
    label(c,x+98,y,w-301,26,buf,F_SMALL,t->muted,0);
    button(c,SM_EXPORT,x+w-196,y,85,26,W("导出…","Export…"),0,rp_available(a,RP_SEMANTIC));
    button(c,SM_TREE,x+w-105,y,105,26,W("目录视图","Folders"),0,sm_same(a)&&!ex_busy(a));y+=33;
    if(v->buckets)return y;
    uint32_t idx=sm_id(p,p->picked);
    bool on=idx<p->display.result.count;
    if(on){
        const DsvmEntry *e=&p->display.inventory.entries[idx];
        const DsvmSemantic *s=&p->display.result;const SemFile *file=s->rows+idx;
        int side=file->layout_rule&&w>=580?w*4/10:0;
        label(c,x,y,w-side,22,ex_path(e->file.path),F_SMALL,t->muted,DT_PATH_ELLIPSIS);
        if(side){
            swprintf(buf,820,sem_layout_location(s,file)?W("仅位置  ·  %ls","Location only  ·  %ls"):
                W("模板候选  ·  %ls","Layout candidate  ·  %ls"),sem_layout_label(s,file->layout_rule,*W("中","en")==L'中'));
            label(c,x+w-side+7,y,side-8,22,buf,F_SMALL,t->ink,DT_RIGHT|DT_END_ELLIPSIS);
        }
    }
    y+=26;
    int unit=(w+5)/3;int ids[]={SM_INFO,SM_FILE_DEEP,SM_DIR_DEEP};
    const wchar_t *names[]={W("查看依据","Evidence"),W("深查文件","Review file"),W("深查所在目录","Review folder")};
    for(int k=0;k<3;k++)button(c,ids[k],x+k*unit,y,unit-5,29,names[k],0,on&&(!k||!sm_previous(a)));
    return y+29;
}
int sm_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;SemPanel *p=a->sem;
    if(!p)return y;
    y=controls(c,x,y,w);
    if(p->thread)return working(c,x,y,w);
    if(p->error){
        wchar_t msg[190];
        if(p->error==ERROR_CANCELLED)gui_copy(msg,W("任务已取消。","Task cancelled."),190);
        else if(p->error==ERROR_TOO_MANY_NAMES)gui_copy(msg,W("一次最多选择 64 个位置。","Choose up to 64 locations per run."),190);
        else swprintf(msg,190,W("分析未完成，系统错误 %lu。","Analysis did not finish, system error %lu."),p->error);
        label(c,x,y,w,28,msg,F_BODY,a->theme.ink,0);y+=34;
        if(p->display.ready){
            label(c,x,y,w,24,W("下方保留上一次完成的结果。","Showing the last completed results."),F_SMALL,a->theme.muted,0);
            y+=28;
        }
    }
    return p->display.ready?results(c,x,y,w):intro(c,x,y,w);
}

/* The overview is a single-partition comparison. Review is an independent
   filter, never an extra slice of the location distribution. */
int sm_overview(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Theme *t=&a->theme;SemPanel *p=a->sem;
    if(a->job.thread||a->dialog)return y;
    if(sm_background(a)||(a->browser&&a->browser->cache.insightsPending))return sm_progress_line(c,x,y,w);
    const wchar_t *selected=a->detail>=0&&a->detail<26?a->results[a->detail].scope:NULL;
    if(!p||!p->display.ready||sm_previous(a)||(a->detail>=0&&(!selected||wcscmp(selected,p->display.scope)))){
        if(selected&&sm_can_use(a)&&!wcscmp(selected,a->browser->cache.scope)){
            button(c,SM_USE_CACHE,x,y,w,31,W("分析这份清单的文件用途与软件占用","Show file purposes and installed apps from this inventory"),0,true);return y+40;
        }
        return y;
    }
    const SmSet *s=&p->display;const DsvmSemantic *o=&s->result;
    unsigned keys[SG_COUNT];int n=0;
    for(unsigned k=0;k<SG_COUNT;k++)if(o->groups[k].files){
        int j=n++;while(j>0&&o->groups[keys[j-1]].bytes<o->groups[k].bytes){keys[j]=keys[j-1];j--;}
        keys[j]=k;
    }
    bool enabled=!p->thread;int cols=w>940?4:w>=660?3:2;
    int height=106+((n+cols-1)/cols)*55;
    box(c,x,y,w,height,10,t->surface,t->line);
    int left=x+12;
    int width=w-24;int step=(width+5)/cols;
    wchar_t title[600],size[68];size_text(a,o->eligible.bytes,size,68);
    swprintf(title,600,W("文件所在范围   ·   %ls%ls","File locations   ·   %ls%ls"),size,s->partial?W("  部分结果","  Partial"):L"");
    label(c,left,y+5,width-105,29,title,F_BODY,t->ink,0);
    button(c,SM_OVERVIEW,left+width-101,y+5,101,27,W("查看全部","View all"),0,enabled);
    label(c,left,y+31,width,23,ex_path(s->scope),F_SMALL,t->muted,DT_PATH_ELLIPSIS);
    for(int j=0;j<n;j++){
        unsigned k=keys[j];const SemVolume *v=&o->groups[k];int id=SM_CARD+(int)k;
        int xx=left+(j%cols)*step,yy=y+59+(j/cols)*55,ww=step-5;
        COLORREF base=id==a->hot?t->selected:t->raised;
        box(c,xx,yy,ww,49,7,base,id==a->focus?t->ink:base);
        size_text(a,v->bytes,size,68);
        int right=ww>260?106:83;
        label(c,xx+10,yy+3,ww-right-15,26,k?sem_group_name(k,chinese(a)):W("范围待查","Unresolved"),F_SMALL,t->ink,0);
        label(c,xx+ww-right-9,yy+3,right,26,size,F_SMALL,t->ink,DT_RIGHT);
        bar(c,xx+10,yy+33,ww-20,5,ratio_of(v->bytes,o->eligible.bytes),k?t->accent:t->muted);
        hit(c,id,xx,yy,ww,49,enabled);
    }
    y+=height;
    int unit=(width+5)/4;
    int ids[]={SM_DIM+SM_TYPES,SM_DIM+SM_USES,SM_APPS,SM_REVIEW};
    swprintf(title,600,W("用途待查 %llu","Pending %llu"),o->unclassified.files);
    const wchar_t *names[]={W("按类型","Types"),W("按用途","Purposes"),W("软件和游戏","Apps & games"),title};
    for(int k=0;k<4;k++)button(c,ids[k],left+unit*k,y-38,unit-5,28,names[k],0,enabled);
    return y+12;
}
int sm_progress_line(Canvas *c,int x,int y,int w)
{
    App *a=c->a;SemPanel *p=a->sem;Theme *t=&a->theme;
    bool active=sm_background(a);
    if(!active&&(!a->browser||!a->browser->cache.insightsPending))return y;
    wchar_t labelText[256];
    gui_copy(labelText,W("正在准备识别，可先浏览清单","Preparing insights. You can browse now."),256);
    bool stop=active&&p->cancelling;
    if(active){
        DsvmTaskProgress scan;SemProgress stage;bool phase;
        sm_status(a,&scan,&stage,&phase);
        if(phase&&stage.total){
            swprintf(labelText,256,W("后台识别用途  ·  %ls   %llu / %llu","Identifying files  ·  %ls   %llu / %llu"),
                 sem_stage_name(stage.stage,chinese(a)),stage.done,stage.total);
            bar(c,x,y+28,w-105,3,ratio_of(stage.done,stage.total),t->accent);
        }
    }
    label(c,x,y,w-102,25,labelText,F_SMALL,t->muted,0);
    button(c,SM_CANCEL,x+w-96,y,96,27,stop?W("停止中","Stopping"):W("停止识别","Stop"),0,!stop);
    return y+37;
}
int sm_directory(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Browser *b=a->browser;Theme *t=&a->theme;
    if(sm_background(a)||b->cache.insightsPending)return sm_progress_line(c,x,y,w);
    if(!sm_same(a)){
        if(b->cache.restored){
            button(c,SM_RECHECK,x,y,w,28,W("历史清单  ·  重新扫描并识别当前文件用途","Saved inventory  ·  Rescan and identify current files"),0,!sm_busy(a)&&!recent_busy(a));y+=34;
        }else if(sm_can_use(a)){
            if(a->sem&&a->sem->background&&a->sem->error){
                label(c,x,y,w,23,a->sem->error==ERROR_CANCELLED?
                    W("已停止识别，仍可浏览文件。","Identification stopped. You can keep browsing."):
                    W("未能完成后台识别，文件清单仍可使用。","Identification did not finish. The inventory is still available."),F_SMALL,t->muted,0);
                y+=25;
            }
            button(c,SM_USE_CACHE,x,y,w,28,W("识别文件类型、用途与软件归属   ·   复用当前清单","Identify types, purposes and software in this inventory"),0,true);y+=34;
        }
        return y;
    }
    const DsvmSemantic *o=&a->sem->display.result;
    if(!o->dkb||o->public_error||o->layout_error||o->so_error||o->lrm_error){
        const wchar_t *note=!o->dkb||o->public_error||o->layout_error?
            W("部分知识库不可用。已保留可核实的判断。","Some knowledge is unavailable. Verified results are retained."):
            o->so_error?W("轻量模型不可用。已保留规则结果。","Light model unavailable. Rule results retained."):
            W("可选深度包不可用。已保留常规判断。","Optional deep pack unavailable. Standard checks retained.");
        label(c,x,y,w,23,note,F_SMALL,t->muted,0);y+=25;
    }
    Projection *v=b->pages;size_t dir=b->views[0].directory;
    const ViewRow *r=v->selection&&v->selection<=v->count?v->rows+v->selection-1:NULL;
    bool file=r&&r->kind==ROW_FILE,active=!sm_busy(a);
    /* Keep the same targets under the pointer between clicks, including
       transitions between a folder and a file and the virtual roots view. */
    if(b->views[0].expanded||!v->count){
        wchar_t bfr[700]={0};
        if(r)sm_hint(a,r,bfr,700);
        else if(dir<b->cache.data.dir_count){
            const SemDir *d=a->sem->display.result.dirs+dir;
            wchar_t val[64];size_text(a,d->known_bytes,val,64);
            swprintf(bfr,700,W("用途已知 %llu / %llu 个文件（含子目录）   ·   %ls","Known uses in tree   %llu / %llu files   ·   %ls"),
                d->known_count,b->cache.branches[dir].files,val);
        }
        label(c,x,y,w,24,*bfr?bfr:W("选择一项查看用途","Select an item to see its purpose"),F_SMALL,t->ink,0);
        y+=26;
    }
    int ids[]={SM_DIR_APPS,SM_DIR_USES,SM_DIR_TYPES,SM_TREE_DEEP,SM_DIR_INFO};
    int slots=(int)(sizeof(ids)/sizeof(ids[0])),unit=(w+4)/slots;
    const wchar_t *names[]={unit<93?W("软件","Apps"):W("软件和游戏","Apps"),W("用途","Purpose"),W("类型","Types"),
        unit<80?W("深查","Review"):file?W("深查文件","Review file"):unit<110?W("深查目录","Review"):W("深查目录","Review folder"),
        unit<80?W("依据","Info"):W("文件依据","Evidence")};
    for(int k=0;k<slots;k++)
        button(c,ids[k],x+unit*k,y,unit-4,27,names[k],0,active&&(ids[k]!=SM_DIR_INFO||file)&&
            (ids[k]!=SM_TREE_DEEP||r||dir<b->cache.data.dir_count));
    return y+34;
}
