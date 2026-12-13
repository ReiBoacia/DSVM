#include "product.h"
#include "automation_ui.h"
#include "cleanup_ui.h"
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
const wchar_t *am_state(App *a,unsigned n)
{
    static const wchar_t *zh[]={L"等待执行",L"已排队",L"执行中",L"已请求取消",L"已完成",L"部分完成",
        L"已取消",L"失败",L"已错过",L"目标不可用",L"已禁用"};
    static const wchar_t *en[]={L"Waiting",L"Queued",L"Running",L"Cancelling",L"Completed",L"Partial",
        L"Cancelled",L"Failed",L"Missed",L"Unavailable",L"Disabled"};
    return n<=AU_DISABLED?ex_word(a,zh[n],en[n]):L"—";
}
static const wchar_t *delivery(App *a,unsigned n)
{
    switch(n){
    case AU_SUBMITTED:return W("通知已提交","Notification submitted");
    case AU_BLOCKED:return W("通知已抑制","Notification suppressed");
    case AU_UNCONFIRMED:return W("通知提交失败","Notification failed");
    default:return W("无通知","No notification");
    }
}
static AuMonitor *find_disk(AuModel *m,const wchar_t *guid)
{
    for(unsigned i=0;i<m->h.disks;i++)if(!_wcsicmp(m->volumes[i].guid,guid))return m->volumes+i;
    return NULL;
}
const wchar_t *am_health(App *a,const AuMonitor *d)
{
    if(!d || !(d->flags&AU_MONITOR))return W("监控关闭","Monitoring off");
    if(d->state==AU_OK)return W("监控中 · 正常","Monitoring · Normal");
    if(d->state==AU_WARN)return W("监控中 · 容量预警","Monitoring · Warning");
    if(d->state==AU_CRITICAL)return W("监控中 · 严重不足","Monitoring · Critical");
    return W("监控中 · 不可用","Monitoring · Unavailable");
}
static bool matches(const AuTask *t,const wchar_t *guid)
{
    if(!*guid)return true;
    for(unsigned i=0;i<t->spec.count;i++)if(!_wcsicmp(guid,t->targets[i].ref.guid))return true;
    return false;
}
static COLORREF health_color(App *a,const AuMonitor *m)
{
    if(a->theme.contrast || !m || !(m->flags&AU_MONITOR))return a->theme.muted;
    if(m->state==AU_WARN || m->state==AU_CRITICAL)return a->theme.dark?RGB(255,184,104):RGB(158,64,10);
    return m->state==AU_OK?a->theme.accent:a->theme.muted;
}
void am_card(Canvas *c,int k,int x,int y,int w)
{
    App *a=c->a;if(!a->automation)return;
    AuModel *m=&a->automation->model;
    const wchar_t *guid=a->volumes[k].guid;
    AuMonitor *disk=find_disk(m,guid);
    AuTime last=0,next=0;
    for(unsigned i=0;*guid && i<m->h.count;i++)if(matches(m->tasks+i,guid)){
        AuSpec *s=&m->tasks[i].spec;
        if(s->automatic>last)last=s->automatic;
        if((s->flags&AU_ENABLE) && (!next || s->plan.next<next))next=s->plan.next;
    }
    label(c,x,y,w-4,23,am_health(a,disk),F_BODY,health_color(a,disk),0);
    wchar_t stamp[32],line[120];
    au_stamp(last,stamp);swprintf(line,120,L"%ls   %ls",W("上次自动扫描","Last auto"),stamp);
    label(c,x,y+25,w-4,18,line,F_SMALL,a->theme.muted,0);
    au_stamp(next,stamp);swprintf(line,120,L"%ls   %ls",W("下次自动扫描","Next auto"),stamp);
    label(c,x,y+43,w-4,18,line,F_SMALL,a->theme.muted,0);
}
static int task_card(Canvas *c,int x,int y,int w,AuTask *t,int row)
{
    App *a=c->a;Automation *u=a->automation;Theme *theme=&a->theme;AuSpec *s=&t->spec;
    bool enabled=(s->flags&AU_ENABLE)!=0;
    wchar_t line[384],last[32],next[32];
    const wchar_t *kinds[]={W("每日","Daily"),W("每周","Weekly"),W("每月","Monthly"),W("间隔","Interval")};
    box(c,x,y,w,153,10,theme->surface,theme->line);
    swprintf(line,384,L"%ls   ·   #%llu",s->name,s->id);
    label(c,x+16,y+9,w-146,28,line,F_SUBTITLE,theme->ink,0);
    box(c,x+w-124,y+12,108,23,10,theme->selected,theme->selected);
    label(c,x+w-124,y+11,108,24,am_state(a,s->state),F_SMALL,theme->ink,DT_CENTER);
    au_stamp(s->last,last);au_stamp(enabled?s->plan.next:0,next);
    swprintf(line,384,L"%ls   ·   %ls   ·   %u %ls   ·   %ls %ls   ·   %ls %ls",
        kinds[s->plan.cycle],s->flags&AU_LOW?W("低优先级","Low priority"):W("普通优先级","Normal priority"),
        s->count,s->count==1?W("个范围","root"):W("个范围","roots"),W("上次","Last"),last,W("下次","Next"),next);
    label(c,x+16,y+40,w-32,22,line,F_SMALL,theme->muted,0);
    if(u->thread && u->work.task.spec.id==s->id)
        swprintf(line,384,W("已处理 %lld 个文件","%lld files processed"),InterlockedCompareExchange64(&u->work.files,0,0));
    else swprintf(line,384,L"%ls   ·   %ls   ·   %ls %ls",ix_mode(s->flags>>5,*W("中","en")==L'中'),s->flags&AU_SNAPSHOT?W("保存完整快照","Save complete snapshots"):W("不保存快照","Snapshots off"),
        W("最近结果","Last result"),s->result?am_state(a,s->result):L"—");
    label(c,x+16,y+65,w-32,22,line,F_SMALL,theme->muted,0);
    int part=(w-26)/4;
    button(c,t->ticket?AM_CANCEL+row:AM_RUN+row,x+16,y+103,part-6,34,t->ticket?W("取消","Cancel"):W("立即运行","Run now"),1,s->state!=AU_STOPPING);
    button(c,AM_EDIT+row,x+16+part,y+103,part-6,34,W("编辑","Edit"),0,!t->ticket);
    button(c,AM_TOGGLE+row,x+16+part*2,y+103,part-6,34,enabled?W("禁用","Disable"):W("启用","Enable"),0,!t->ticket);
    button(c,AM_REMOVE+row,x+16+part*3,y+103,part-6,34,W("移除","Remove"),0,!t->ticket);
    return y+163;
}
static int volume_card(Canvas *c,int x,int y,int w,const DsvmVolume *v,const AuMonitor *d,int id)
{
    App *a=c->a;Theme *t=&a->theme;wchar_t line[384],freeSpace[64],quota[64];
    const wchar_t *root=v?v->root:d->root;
    box(c,x,y,w,112,10,t->surface,t->line);
    swprintf(line,384,L"%ls    %ls",root,am_health(a,d));
    label(c,x+16,y+9,w-143,28,line,F_SUBTITLE,health_color(a,d),0);
    button(c,id,x+w-115,y+12,100,32,W("配置","Configure"),0,!v || v->guid[0]);
    if(v && !a->volumeError && v->volume_space_known)size_text(a,v->free,freeSpace,64);else gui_copy(freeSpace,L"—",64);
    if(v && !a->volumeError && v->caller_space_known)size_text(a,v->caller_available,quota,64);else gui_copy(quota,L"—",64);
    swprintf(line,384,L"%ls %ls   ·   %ls %ls",W("卷剩余","Volume free"),freeSpace,W("用户可用","Caller available"),quota);
    label(c,x+16,y+43,w-32,24,line,F_BODY,t->ink,0);
    if(d && (d->flags&AU_MONITOR)){
        wchar_t byFree[64]={0},byUse[64]={0};
        if(d->flags&AU_FREE)swprintf(byFree,64,L"≤ %u GiB    ",d->gib);
        if(d->flags&AU_USED)swprintf(byUse,64,L"≥ %u%%    ",d->percent);
        swprintf(line,384,L"%ls%ls·   %u min   ·   %ls",byFree,byUse,d->period,delivery(a,d->notice));
    }else gui_copy(line,W("启用后仅查询卷容量，不扫描目录","Monitoring reads volume capacity only."),384);
    label(c,x+16,y+72,w-(v?142:32),23,line,F_SMALL,t->muted,0);
    if(v)button(c,PR_DRIVE+id-AM_VOLUME,x+w-115,y+68,100,32,W("目录分析","Browse"),0,v->accessible && !ex_busy(a) && !a->job.thread);
    return y+122;
}
static int preferences(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Automation *u=a->automation;Theme *t=&a->theme;
    const wchar_t *labels[]={W("常驻托盘图标","Always show tray icon"),W("最小化至托盘","Minimize to tray"),
        W("关闭窗口后继续运行","Keep running on close"),W("启动时隐藏到托盘","Start in tray"),
        W("当前用户登录后启动","Start at sign-in")};
    unsigned mask[]={AU_TRAY,AU_MINIMIZE,AU_CLOSE,AU_HIDDEN,0};
    for(int i=0;i<5;i++){
        bool on=i==4?u->startup==1:(u->model.h.options&mask[i])!=0;
        box(c,x,y,w,60,9,t->surface,t->line);
        label(c,x+15,y,w-145,60,labels[i],F_BODY,t->ink,0);
        const wchar_t *title=on?W("已启用","On"):W("已关闭","Off");
        if(i==4){
            if(u->custom)title=W("独立配置","Isolated");
            else if(u->startup==2)title=W("修复路径","Reconnect");
            else if(u->startup<0)title=W("不可用","Unavailable");
        }
        button(c,AM_ICON+i,x+w-118,y+13,102,34,title,on?1:0,i<4 || !u->custom);
        y+=68;
    }
    label(c,x,y,w,24,W("托盘、通知、登录启动均不授予扫描权限。","Tray, notifications and sign-in never authorize scans."),F_SMALL,t->muted,0);
    label(c,x,y+26,w,24,W("在任务编辑器中设置优先级和通知。容量通知在各卷单独设置。","Set priority and notifications per task. Capacity alerts are per volume."),F_SMALL,t->muted,0);
    return y+52;
}
int am_draw(Canvas *c,int x,int y,int w)
{
    App *a=c->a;Automation *u=a->automation;AuModel *m=&u->model;Theme *t=&a->theme;
    label(c,x,y,w-100,32,W("自动化与监控","Automation & monitoring"),F_SUBTITLE,t->ink,0);
    button(c,AM_BACK,x+w-90,y,90,32,W("返回","Back"),0,true);y+=42;
    label(c,x,y,w,21,W("定时扫描仅在 DSVM 运行时执行，错过的计划会跳过。","Schedules run only while DSVM is open. Missed times are skipped."),F_SMALL,t->muted,0);y+=33;
    if(!u->owner || u->failed){
        label(c,x,y,w,32,u->failed?W("配置读写失败，自动化已停用","Storage error. Automation disabled."):
            W("此配置已被占用或无法锁定，请使用主实例。","Profile unavailable. Use the primary window."),F_BODY,t->ink,0);return y+44;
    }
    const wchar_t *tabs[]={W("定时任务","Tasks"),W("容量预警","Capacity"),W("执行记录","Activity"),W("后台设置","Background")};
    for(int i=0;i<4;i++)button(c,AM_OPEN+i,x+i*w/4,y,w/4-5,35,tabs[i],u->page==(unsigned)i?2:0,true);
    y+=51;
    if(u->page==3)return preferences(c,x,y,w);
    unsigned total=0;
    if(!u->page){
        button(c,AM_NEW,x,y,114,34,W("新建任务","New task"),1,true);
        button(c,AM_PAUSE,x+122,y,142,34,u->paused?W("恢复计划","Resume"):W("暂时停用计划","Pause schedules"),0,true);
        if(*u->filter)button(c,AM_OPEN,x+w-90,y,90,34,W("全部","Show all"),0,true);
        y+=47;
        const wchar_t *status=u->paused?W("自动计划已暂时停用","Schedules paused"):
            u->thread?W("正在执行后台任务","Background scan active"):
            a->job.thread || ex_busy(a) || cu_ui_busy(a)?W("手动任务运行中，计划等待","Manual operation active. Schedules wait."):
            W("后台空闲","Idle");
        label(c,x,y,w,22,status,F_SMALL,t->muted,0);y+=31;
        for(unsigned i=0;i<m->h.count;i++)if(matches(m->tasks+i,u->filter)){
            unsigned row=total++-u->offset;
            if(row<AM_BATCH){u->rows[row]=i;y=task_card(c,x,y,w,m->tasks+i,(int)row);}
        }
    }else if(u->page==1){
        for(int k=0;k<26;k++)if(a->present[k]){
            DsvmVolume *v=a->volumes+k;
            if(total++-u->offset<AM_BATCH)y=volume_card(c,x,y,w,v,find_disk(m,v->guid),AM_VOLUME+k);
        }
        for(unsigned i=0;i<m->h.disks;i++){
            AuMonitor *d=m->volumes+i;bool found=false;
            for(int k=0;k<26;k++)if(a->present[k] && !_wcsicmp(d->guid,a->volumes[k].guid))found=true;
            if(found)continue;
            unsigned row=total++-u->offset;
            if(row<AM_BATCH){u->rows[row]=i;y=volume_card(c,x,y,w,NULL,d,AM_OFFLINE+(int)row);}
        }
    }else{
        total=m->h.records;
        for(unsigned i=u->offset;i<total && i<u->offset+AM_BATCH;i++){
            AuRecord *r=m->h.log+i;wchar_t line[512],at[32],amount[64],result[128]={0};
            au_stamp(r->at,at);size_text(a,r->logical,amount,64);
            if(r->save_error)swprintf(result,128,W("快照失败 (%u)","Snapshot failed (%u)"),r->save_error);
            else if(r->snapshot)swprintf(result,128,W("快照 #%lld","Snapshot #%lld"),r->snapshot);
            else if(r->code)gui_copy(result,r->code==ERROR_ACCESS_DENIED?W("访问被拒绝","Access denied"):
                r->code==ERROR_MEDIA_CHANGED?W("设备已变化","Drive changed"):W("任务未完成","Task incomplete"),128);
            else gui_copy(result,W("未保存快照","No snapshot"),128);
            box(c,x,y,w,84,9,t->surface,t->line);
            swprintf(line,512,L"#%llu   ·   %ls   ·   %ls   ·   %ls",r->id,at,r->manual?W("手动","Manual"):W("计划","Scheduled"),am_state(a,r->state));
            size_t atEnd=wcslen(line);bool zh=*W("中","en")==L'中';
            if((r->actual || r->reason) && (r->state==AU_DONE || r->state==AU_PARTIAL || r->state==AU_FAILED))
                swprintf(line+atEnd,512-atEnd,L"   ·   %ls   ·   %ls",ix_mode(r->actual,zh),ix_reason(r->reason,zh));
            label(c,x+16,y+10,w-32,26,line,F_BODY,t->ink,0);
            swprintf(line,512,L"%llu %ls   ·   %ls   ·   %ls   ·   %ls",r->files,r->files==1?W("个文件","file"):W("个文件","files"),amount,result,delivery(a,r->notice));
            label(c,x+16,y+42,w-(r->snapshot?154:32),24,line,F_SMALL,t->muted,0);
            if(r->snapshot)button(c,PR_RESULT+(int)(i-u->offset),x+w-124,y+39,110,32,W("查看快照","Snapshot"),0,true);
            y+=94;
        }
    }
    if(!total){
        box(c,x,y,w,88,10,t->surface,t->line);
        label(c,x+12,y,w-24,88,u->page?W("暂无记录","No records yet"):W("尚无任务，请先选择要扫描的范围。","No tasks yet. Choose a scope to get started."),F_BODY,t->muted,DT_CENTER);y+=100;
    }
    if(total>AM_BATCH || u->offset){
        button(c,AM_PREV,x,y,114,32,W("上一页","Previous"),0,u->offset>0);
        button(c,AM_NEXT,x+124,y,114,32,W("下一页","Next"),0,u->offset+AM_BATCH<total);y+=44;
    }
    return y;
}
static void change_task(App *a,int id)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    unsigned row=(unsigned)id%10;
    if(row>=AM_BATCH || u->rows[row]>=m->h.count)return;
    unsigned at=u->rows[row];AuTask *t=m->tasks+at;AuSpec *s=&t->spec;
    if(id>=AM_CANCEL)am_cancel(a,t);
    else if(id>=AM_RUN){
        if(!au_enqueue(m,at,true)){
            a->banner=T_scanError;
            gui_copy(a->notice,W("相同范围已在执行或排队","These targets are already running or queued."),1024);
            return;
        }
    }
    else if(t->ticket)return;
    else if(id>=AM_REMOVE){
        if(gui_message(a,W("仅移除此任务配置？原始文件和历史快照将保留。","Remove this task? Files and snapshots will be kept."),L"DSVM",MB_YESNO|MB_DEFBUTTON2)!=IDYES)return;
        if(!au_remove(m,at))return;
        u->offset=0;
    }else if(id>=AM_TOGGLE){
        s->flags^=AU_ENABLE;s->state=s->flags&AU_ENABLE?AU_WAIT:AU_DISABLED;
        s->plan.next=s->flags&AU_ENABLE?au_next(&s->plan,au_now(),NULL):0;
    }else if(!am_edit(a,t))return;
    am_save(a);
}
void am_action(App *a,int id)
{
    Automation *u=a->automation;
    if(!u || u->modal || a->closing)return;
    AuModel *m=&u->model;
    if(id==AM_BACK)u->open=false;
    else if(id<=AM_SYSTEM || id==AM_STATUS || (id>=AM_CARD && id<AM_CARD+26)){
        a->page=7;a->detail=-1;u->open=true;u->offset=0;u->filter[0]=0;
        u->page=id<=AM_SYSTEM?(unsigned)(id-AM_OPEN):0;
        if(id>=AM_CARD)gui_copy(u->filter,a->volumes[id-AM_CARD].guid,64);
        if(id==AM_STATUS && u->thread)for(unsigned i=0;i<m->h.count;i++)
            if(m->tasks[i].spec.id==u->work.task.spec.id)u->offset=i/AM_BATCH*AM_BATCH;
    }else if(!u->owner || u->failed)return;
    else if(id==AM_PREV && u->offset>=AM_BATCH)u->offset-=AM_BATCH;
    else if(id==AM_NEXT)u->offset+=AM_BATCH;
    else if(id==AM_NEW){
        if(am_edit(a,NULL)){u->filter[0]=0;u->offset=(m->h.count-1)/AM_BATCH*AM_BATCH;am_save(a);}
    }else if(id==AM_PAUSE){
        u->paused=!u->paused;
        if(u->paused){
            bool dirty=false;
            for(unsigned i=0;i<m->h.count;i++)if(!m->tasks[i].manual && m->tasks[i].spec.state==AU_QUEUED){
                am_cancel(a,m->tasks+i);dirty=true;
            }
            if(dirty)am_save(a);
        }
    }else if(id>=AM_ICON && id<=AM_START){
        unsigned masks[]={AU_TRAY,AU_MINIMIZE,AU_CLOSE,AU_HIDDEN};
        m->h.options^=masks[id-AM_ICON];am_save(a);
    }else if(id==AM_LOGIN && !u->custom){
        int action=u->startup==1?-1:1;
        if(u->startup==2){
            int answer=gui_message(a,W("重新关联当前程序？选择“否”将关闭原有登录启动。","Reconnect this copy? Choose No to disable the old startup link."),L"DSVM",MB_YESNOCANCEL|MB_DEFBUTTON3);
            if(answer==IDCANCEL)return;
            action=answer==IDYES?1:-1;
        }
        u->startup=am_startup(action);
        if(u->startup<0)gui_message(a,W("无法安全更新快捷方式，请检查启动目录及程序路径。","Cannot update the link safely. Check the startup folder and executable path."),L"DSVM",MB_ICONWARNING);
    }else if(id>=AM_EDIT && id<AM_CARD)change_task(a,id);
    else if(id>=AM_VOLUME && id<AM_VOLUME+26){
        DsvmVolume v=a->volumes[id-AM_VOLUME];
        if(am_monitor(a,v.guid,v.root)){am_save(a);volume_start(a);}
    }else if(id>=AM_OFFLINE && id<AM_OFFLINE+AM_BATCH && u->rows[id-AM_OFFLINE]<m->h.disks){
        AuMonitor d=m->volumes[u->rows[id-AM_OFFLINE]];
        if(am_monitor(a,d.guid,d.root))am_save(a);
    }
    am_tray(a,false);u->refresh=0;a->focus=a->hot=a->pressed=-1;a->scroll=0;gui_redraw(a);
}
