#include "semantic_ui.h"
#include "product.h"
#define W(zh,en) ex_word(a,L##zh,L##en)
const wchar_t *pr_subtitle(App *a)
{
    const wchar_t *labels[]={
        W("系统容量为最近一次查询值。分类来自扫描缓存，历史记录单独保存。","System capacity at last refresh. Categories use cached scans. History is stored separately."),
        W("浏览缓存目录。选择目录树或空间分布图，右键可定位。","Browse cached folders in the tree or Treemap. Right-click to locate items."),
        W("按大小或用途查找文件。右键可转到所属目录。","Filter files by size or purpose. Right-click to browse a parent folder."),
        W("仅在确认后读取文件。相同内容须经过完整哈希与逐字节复核。","Content reads require confirmation. Matches use full hashes and byte verification."),
        W("只读检测缓存并估算所选项目，清理由 Windows 或应用管理。","Review cache estimates here. Manage files in Windows or the app."),
        W("比较已保存的快照。历史路径可能已更改。","Compare saved snapshots. Historical paths may have changed."),
        W("本地历史快照。选择两条记录可直接比较。","Saved locally. Select two snapshots to compare."),
        W("个性化界面，管理本地数据和可选任务。","Personalize DSVM and manage local data and optional tasks.")};
    return labels[a->page];
}
void pr_icon(Canvas *c,int x,int y,int size)
{
    App *a=c->a;int n=gui_scale(a,size);
    HICON h=(HICON)LoadImageW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101),IMAGE_ICON,n,n,LR_SHARED);
    if(h)DrawIconEx(c->dc,gui_scale(a,x),gui_scale(a,y+c->yoff),h,n,n,0,NULL,DI_NORMAL);
}
static bool active(App *a,int k)
{
    switch(k){
    case PJ_SEM:return sm_busy(a);
    case PJ_VOLUME:return a->job.thread!=NULL;
    case PJ_BROWSER:return ex_busy(a);
    case PJ_CLEAN:return cu_ui_busy(a);
    case PJ_INDEX:return im_busy(a);
    case PJ_HISTORY:return a->history->thread!=NULL;
    case PJ_AUTO:return a->automation->thread!=NULL;
    default:return a->report!=NULL;
    }
}
void pr_stop(App *a,int k)
{
    if(k<0 || k>=PJ_COUNT || !active(a,k))return;
    switch(k){
    case PJ_SEM:sm_cancel(a);break;
    case PJ_VOLUME:job_cancel(a);break;
    case PJ_BROWSER:ex_cancel(a);break;
    case PJ_CLEAN:cu_ui_cancel(a);break;
    case PJ_INDEX:im_cancel(a);break;
    case PJ_HISTORY:hu_cancel(a);break;
    case PJ_AUTO:{
        Automation *u=a->automation;
        for(unsigned i=0;i<u->model.h.count;i++)if(u->model.tasks[i].spec.id==u->work.task.spec.id){
            am_cancel(a,u->model.tasks+i);break;
        }break;}
    case PJ_REPORT:rp_cancel(a);break;
    }
}
void pr_summary(Canvas *c,int w)
{
    App *a=c->a;int n=0;wchar_t line[64];
    for(int i=0;i<PJ_COUNT;i++){
        if(!active(a,i)){a->product->start[i]=0;continue;}
        if(!a->product->start[i])a->product->start[i]=GetTickCount64();
        n++;
    }
    if(w<80){button(c,PR_TASKS,10,a->height-118,w-20,31,n?L"●":L"≡",n?1:0,true);return;}
    if(n)swprintf(line,64,W("任务   ·   %d","Tasks   ·   %d"),n);
    else gui_copy(line,W("任务状态","Task status"),64);
    button(c,PR_TASKS,10,a->height-118,w-20,31,line,n?1:a->product->panel==PR_TASKS?2:0,true);
}
static int task(Canvas *c,int x,int y,int w,int k)
{
    App *a=c->a;Theme *t=&a->theme;Browser *b=a->browser;HUI *h=a->history;IndexUI *u=a->indexes;
    DsvmTaskProgress p={0};const wchar_t *title=L"",*scope=L"—",*stage=tr(a,T_running);
    wchar_t desc[240],s[480],size[64];bool counters=false,partial=false;
    ULONGLONG began=a->product->start[k];bool cn=*W("中","en")==L'中';
    switch(k){
    case PJ_VOLUME:
        began=a->job.start;scope=a->job.result.scope;title=W("卷分析","Volume scan");
        stage=ix_mode(a->job.index.enabled?a->job.index.mode:IX_FULL,cn);
        p=a->display.counts;counters=true;break;
    case PJ_BROWSER:
        scope=b->scope;title=!b->scan?W("筛选与排序","Filter and sort"):b->origin==3?W("重复文件检测","Duplicate check"):W("扫描与索引","Scan and index");
        if(b->scan){
            AcquireSRWLockShared(&b->lock);p=b->status.counts;ReleaseSRWLockShared(&b->lock);
            stage=ix_mode(b->origin!=3 && b->index.enabled?b->index.mode:IX_FULL,cn);counters=true;
        }break;
    case PJ_CLEAN:
        title=W("缓存分析","Cache analysis");scope=a->cleanup->scope==CU_ALL?W("所有来源","All sources"):a->cleanup->scope==CU_SYSTEM?W("系统缓存","System caches"):W("应用缓存","App caches");
        p.files=InterlockedCompareExchange64(&a->cleanup->observed,0,0);partial=true;break;
    case PJ_INDEX:
        title=u->operation==IM_REBUILD?W("重新建立扫描记录","Rebuild index"):u->operation==IM_REMOVE?W("移除索引","Remove index"):W("加载索引","Read index");
        scope=u->operation==IM_REFRESH?u->db:u->list.rows[u->item].path;
        AcquireSRWLockShared(&u->lock);p=u->progress;ReleaseSRWLockShared(&u->lock);counters=u->operation==IM_REBUILD;break;
    case PJ_HISTORY:
        title=h->work.op==HW_SAVE?W("保存快照","Save snapshot"):h->work.page==5 && h->work.op==HW_LOAD?W("历史比较","Compare history"):W("历史数据库","History database");
        swprintf(desc,240,L"#%lld  /  #%lld",h->work.a,h->work.b);
        scope=h->work.op==HW_SAVE?h->work.inventory->scope:h->work.page==5?desc:h->database;break;
    case PJ_AUTO:{
        AuWork *v=&a->automation->work;
        swprintf(desc,240,L"%ls  ·  %ls #%llu  ·  %u %ls",v->task.spec.name,v->task.manual?W("手动","Manual"):W("定时","Scheduled"),v->task.spec.id,v->task.spec.count,W("个范围","roots"));
        title=desc;scope=v->task.targets[0].path;stage=ix_mode(v->task.spec.flags>>5,cn);
        p.phase=(DsvmPhase)InterlockedCompareExchange(&v->phase,0,0);
        p.files=InterlockedCompareExchange64(&v->files,0,0);p.logical=InterlockedCompareExchange64(&v->bytes,0,0);
        p.reused=InterlockedCompareExchange64(&v->reused,0,0);p.errors=InterlockedCompareExchange64(&v->errors,0,0);
        p.skipped_files=InterlockedCompareExchange64(&v->skips,0,0);counters=true;break;}
    case PJ_SEM:{
        SemProgress sem={0};bool done=false;sm_status(a,&p,&sem,&done);
        title=W("文件语义分析","File insights");scope=a->sem->scope;began=a->sem->start;
        stage=a->sem->searching?W("正在筛选","Filtering"):done?sem_stage_name(sem.stage,cn):W("清点文件","Inventory");
        counters=true;break;}
    case PJ_REPORT:
        title=W("导出报告","Export report");scope=a->report->output;began=a->report->start;
        stage=a->report->json?L"JSON":L"CSV";p.files=InterlockedCompareExchange64(&a->report->rows,0,0);
        p.logical=InterlockedCompareExchange64(&a->report->bytes,0,0);partial=true;break;
    }
    box(c,x,y,w,152,9,t->surface,t->line);
    label(c,x+14,y+8,w-134,30,title,F_SUBTITLE,t->ink,0);
    button(c,PR_CANCEL+k,x+w-105,y+10,92,31,tr(a,T_cancel),0,!(k==PJ_INDEX && u->operation==IM_REFRESH));
    label(c,x+14,y+42,w-28,23,scope,F_SMALL,t->muted,DT_PATH_ELLIPSIS);
    swprintf(s,480,L"%ls  ·  %ls  ·  %llu s",stage,counters?phase_text(a,p.phase):tr(a,T_running),(GetTickCount64()-began)/1000);
    label(c,x+14,y+66,w-28,24,s,F_BODY,t->ink,0);
    size_text(a,p.logical,size,64);
    if(counters)swprintf(s,480,W("已处理 %llu  ·  逻辑 %ls  ·  复用 %llu","Processed %llu  ·  Logical %ls  ·  Reused %llu"),p.files,size,p.reused);
    else if(partial)swprintf(s,480,W("已处理 %llu  ·  写入 %ls  ·  复用 —","Processed %llu  ·  Written %ls  ·  Reused —"),p.files,k==PJ_REPORT?size:L"—");
    else gui_copy(s,W("已处理 —  ·  字节 —  ·  复用 —","Processed —  ·  Bytes —  ·  Reused —"),480);
    label(c,x+14,y+91,w-28,24,s,F_SMALL,t->muted,0);
    if(counters)swprintf(s,480,L"%ls %llu  ·  %ls %llu",tr(a,T_errors),p.errors,tr(a,T_skips),p.skipped_dirs+p.skipped_files);
    else gui_copy(s,W("错误 —  ·  跳过 —","Errors —  ·  Skipped —"),480);
    label(c,x+14,y+116,w-28,24,s,F_SMALL,t->muted,0);return y+164;
}
static int note(Canvas *c,int x,int y,int w,const wchar_t *heading,const wchar_t *body)
{
    App *a=c->a;Theme *t=&a->theme;RECT rc={0,0,gui_scale(a,w-32),0};
    SelectObject(c->dc,a->fonts[F_BODY]);UINT fmt=DT_WORDBREAK|DT_NOPREFIX;
    DrawTextW(c->dc,body,-1,&rc,fmt|DT_CALCRECT);
    int height=MulDiv(rc.bottom,96,a->dpi)+5;
    box(c,x,y,w,height+52,9,t->surface,t->line);
    label(c,x+16,y+7,w-32,27,heading,F_SUBTITLE,t->ink,0);
    rc=(RECT){gui_scale(a,x+16),gui_scale(a,y+c->yoff+36),gui_scale(a,x+w-16),gui_scale(a,y+c->yoff+36+height)};
    SelectObject(c->dc,a->fonts[F_BODY]);SetTextColor(c->dc,t->muted);DrawTextW(c->dc,body,-1,&rc,fmt);
    return y+height+62;
}
int pr_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;int panel=a->product->panel;
    if(panel==SM_OPEN)return sm_draw(c,x,y,w);
    const wchar_t *title=panel==PR_GUIDE?W("开始使用 DSVM","Get started"):panel==PR_TASKS?W("任务状态","Task status"):W("关于 DSVM","About DSVM");
    label(c,x,y,w-113,40,title,F_TITLE,a->theme.ink,0);
    button(c,PR_CLOSE,x+w-101,y+4,101,32,panel==PR_GUIDE?W("跳过","Skip"):W("返回","Back"),0,true);y+=55;
    if(panel==PR_TASKS){
        bool any=false;
        for(int i=0;i<PJ_COUNT;i++)if(active(a,i)){y=task(c,x,y,w,i);any=true;}
        if(!any)y=note(c,x,y,w,W("当前空闲","Idle"),W("可以关闭此面板继续使用。运行期间可在任意页面查看任务。","Close this panel to continue. Check active work here from any page."));
        label(c,x,y,w,24,W("— 表示该阶段没有可靠计数。扫描期间显示请求模式，完成后以结果为准。","— means unavailable. Requested scan mode is shown until the result is ready."),F_SMALL,a->theme.muted,0);y+=36;
        button(c,AM_LOG,x,y,w,34,W("查看自动化执行记录","View automation activity"),0,true);return y+46;
    }
    if(panel==PR_ABOUT){
        pr_icon(c,x,y,64);label(c,x+78,y,w-82,32,L"DSVM  " DSVM_VERSION_W L"  ·  x64",F_SUBTITLE,a->theme.ink,0);
        label(c,x+78,y+30,w-82,28,L"磁盘空间可视化管理工具（DSVM）",F_BODY,a->theme.muted,0);
        label(c,x,y+64,w,28,L"Disk Space Visualization & Management (DSVM)",F_BODY,a->theme.muted,0);y+=102;
        y=note(c,x,y,w,W("本机分析","On-device analysis"),
          W("面向 Windows 11 的本地磁盘分析、快照比较与容量监控工具。永久免费，完全离线。","Explore disk usage, compare snapshots and monitor capacity on Windows 11. Always free and offline."));
        y=note(c,x,y,w,L"Copyright © 2026 Rei  ·  PolyForm Noncommercial 1.0.0",W("源代码公开，禁止未经授权的商业使用。完整条款见 LICENSE。","Source available. No unauthorized commercial use. See LICENSE for terms."));
        y=note(c,x,y,w,W("第三方组件","Third-party software"),W("SQLite 与可选深度推理组件的许可见 THIRD_PARTY_NOTICES.md。","For SQLite and optional inference licenses, see THIRD_PARTY_NOTICES.md."));
        y=note(c,x,y,w,W("本地数据","Local storage"),W("设置及可选的数据库、任务和索引保存在本地用户数据目录。路径和元数据未加密。","Settings, optional databases, tasks and indexes use local user storage. Paths and metadata are unencrypted."));
        label(c,x,y,w,25,ex_path(a->settingsPath),F_SMALL,a->theme.muted,DT_PATH_ELLIPSIS);return y+38;
    }
    button(c,SM_OPEN,x,y,w,40,W("文件语义分析    ·    查看格式、归属与用途","File insights    ·    Explore formats, membership and purpose"),1,true);y+=50;
    y=note(c,x,y,w,W("选择一个卷或文件夹","Choose a volume or folder"),
      W("点击“分析此卷”直接开始。分析特定文件夹或多个磁盘，请在目录分析中选择位置。","Analyze a drive directly in Overview. Choose folders or multiple drives in Directory analysis."));
    y=note(c,x,y,w,W("查找占用空间的文件","Find what takes space"),
      W("在大文件页按大小筛选。重复检测需单独授权读取内容。DSVM 完全离线，不修改被分析文件。","Filter large files by size. Duplicate checks need separate permission to read contents. DSVM works offline and leaves analyzed files unchanged."));
    y=note(c,x,y,w,W("快速扫描与监控","Quick scans and monitoring"),
      W("可启用本地索引，当前版本始终完整扫描。自动化与监控可配置定时扫描和容量预警。默认均关闭。","Optional indexing uses a full scan in this version. Automation & monitoring offers schedules and capacity alerts. All are off by default."));
    y=note(c,x,y,w,W("自动保存与隐私","Automatic saving and privacy"),
      W("默认在本机保存文件名、路径和分析统计，不保存文件内容。可在隐私设置中关闭或清除。","File names, paths and statistics are saved locally by default. No file contents are stored. Turn this off or clear results in Privacy."));
    button(c,NAV,x,y,w<218?w:218,36,W("前往存储概览","Go to overview"),1,true);return y+48;
}
