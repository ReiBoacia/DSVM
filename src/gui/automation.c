#include "index_ui.h"
#include "automation_ui.h"
#include "cleanup_ui.h"
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)

bool am_lock(App *a,bool manual)
{
    if(!a->scanGate && !recent_busy(a)){
        HANDLE h=CreateMutexW(NULL,FALSE,L"Local\\DSVM.Candidate11.B2.Scan");
        if(h && GetLastError()!=ERROR_ALREADY_EXISTS){
            a->scanGate=h;
            if(a->automation && a->automation->slowTimer && SetTimer(a->hwnd,1,100,NULL))
                a->automation->slowTimer=false;
            return true;
        }
        if(h)CloseHandle(h);
    }
    if(manual){
        a->banner=T_scanError;
        gui_copy(a->notice,recent_busy(a)?recent_state(a):W("已有扫描正在运行，请稍后重试","A scan is active. Retry when it finishes."),1024);
        gui_redraw(a);
    }
    SetLastError(ERROR_BUSY);return false;
}
void am_unlock(App *a)
{
    if(a->scanGate){CloseHandle(a->scanGate);a->scanGate=NULL;}
}
static void disabled(App *a)
{
    Automation *u=a->automation;
    u->failed=true;u->paused=true;
    a->banner=T_saveError;
    gui_copy(a->notice,W("自动化配置读写失败，本次运行已停用自动化","Automation disabled for this session. Check configuration and storage."),1024);
    if(u->hidden)am_shell(a,WM_LBUTTONDBLCLK);
    gui_redraw(a);
}
bool am_save(App *a)
{
    Automation *u=a->automation;
    if(!u->owner || u->failed)return false;
    if(au_save(u->path,&u->model))return true;
    disabled(a);return false;
}
static bool schedule(App *a,AuTime now,bool reset)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    bool dirty=false;
    for(unsigned i=0;i<m->h.count;i++){
        AuTask *t=m->tasks+i;AuSpec *s=&t->spec;
        if(!t->ticket && (s->state==AU_RUNNING || s->state==AU_STOPPING || s->state==AU_QUEUED)){
            AuRecord rec={0};rec.state=AU_CANCELLED;rec.at=now;rec.code=ERROR_OPERATION_ABORTED;
            au_record(m,t,rec);dirty=true;
        }
        if(!(s->flags&AU_ENABLE))continue;
        AuTime prior=s->plan.next;
        int due=au_due(&s->plan,now,NULL,reset || u->paused,reset);
        if(due==AU_QUEUED && !au_enqueue(m,i,false))due=AU_MISSED;
        if(due==AU_MISSED || (reset && t->ticket && !t->manual && s->state==AU_QUEUED)){
            if(reset && s->state==AU_QUEUED && !t->manual)t->ticket=0;
            AuRecord r={0};r.at=now;r.state=AU_MISSED;au_record(m,t,r);
            dirty=true;
        }
        if(s->plan.next!=prior)dirty=true;
    }
    return dirty;
}
bool am_init(App *a)
{
    Automation *u=a->automation=calloc(1,sizeof(*u));
    if(!u)return false;
    u->custom=a->customSettings;
    u->created=RegisterWindowMessageW(L"TaskbarCreated");
    const wchar_t *end=wcsrchr(a->settingsPath,L'\\');
    if(!end || swprintf(u->path,32768,L"%.*ls\\automation.dat",(int)(end-a->settingsPath),a->settingsPath)<0 ||
       swprintf(u->rules,32768,L"%ls\\config\\classification.rules",a->baseDir)<0){disabled(a);return true;}
    u->owner=au_owner(u->path);
    if(!au_load(u->path,&u->model)){disabled(a);return true;}
    if(!u->owner)return true;
    if(a->banner==T_recovered && (u->model.h.count || u->model.h.disks || u->model.h.options)){
        disabled(a);return true;
    }
    u->now=au_now();u->tick=GetTickCount64();
    if(schedule(a,u->now,true))am_save(a);
    if(!u->custom)u->startup=am_startup(0);
    if(u->startup==2){
        a->banner=T_recovered;
        gui_copy(a->notice,W("登录启动路径已变更，请在自动化设置中重新关联","Startup target changed. Reconnect it in Automation."),1024);
    }
    am_tray(a,false);return true;
}
static void begin(App *a,AuTask *t)
{
    Automation *u=a->automation;
    if(!am_lock(a,false))return;
    AuWork *w=&u->work;*w=(AuWork){0};
    t->spec.state=AU_RUNNING;t->spec.last=u->now;
    if(!t->manual)t->spec.automatic=u->now;
    w->task=*t;w->history=a->history->database;w->rules=u->rules;
    w->result.manual=t->manual;w->result.at=u->now;
    if(!am_save(a)){am_unlock(a);return;}
    w->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    w->index=im_request(a,w->cancel);
    if(w->cancel)u->thread=CreateThread(NULL,0,au_worker,w,0,NULL);
    if(!u->thread){
        w->result.state=AU_FAILED;w->result.code=GetLastError();
        if(w->cancel)CloseHandle(w->cancel);
        am_unlock(a);au_record(&u->model,t,w->result);am_save(a);
    }
}
static void finish(App *a)
{
    Automation *u=a->automation;AuWork *w=&u->work;
    DWORD code;
    if(!GetExitCodeThread(u->thread,&code)||code){w->result.state=AU_FAILED;w->result.code=ERROR_OPERATION_ABORTED;}
    CloseHandle(u->thread);CloseHandle(w->cancel);u->thread=NULL;w->cancel=NULL;
    am_unlock(a);
    for(unsigned i=0;i<u->model.h.count;i++){
        AuTask *t=u->model.tasks+i;AuSpec *s=&t->spec;
        if(s->id!=w->task.spec.id)continue;
        AuRecord r=w->result;
        if(r.state==AU_MISSING){s->flags&=~AU_ENABLE;s->plan.next=0;}
        bool good=r.state==AU_DONE && !r.save_error;
        wchar_t message[256];
        swprintf(message,256,L"%ls  ·  %ls%ls",s->name,am_state(a,r.state),
            r.save_error?W("  ·  快照保存失败","  ·  Snapshot failed"):L"");
        if(!a->closing && r.state!=AU_CANCELLED && (s->flags&(good?AU_SUCCESS:AU_EXCEPTION)))
            r.notice=am_notify(a,message,!good);
        if(r.save_error || r.state==AU_MISSING || r.state==AU_FAILED){
            a->banner=T_scanError;gui_copy(a->notice,message,1024);
        }
        au_record(&u->model,t,r);am_save(a);
        if(r.snapshot)hu_request(a,HW_LOAD);
        break;
    }
}
void am_cancel(App *a,AuTask *t)
{
    if(!t || !t->ticket)return;
    Automation *u=a->automation;
    if(t->spec.state==AU_QUEUED){
        AuRecord r={0};r.at=au_now();r.state=AU_CANCELLED;r.manual=t->manual;
        au_record(&u->model,t,r);
    }else if(u->thread){
        SetEvent(u->work.cancel);t->spec.state=AU_STOPPING;
    }
}
void am_stop(App *a)
{
    Automation *u=a->automation;if(!u)return;
    bool dirty=false;
    for(unsigned i=0;i<u->model.h.count;i++)if(u->model.tasks[i].ticket){
        am_cancel(a,u->model.tasks+i);dirty=true;
    }
    if(dirty)am_save(a);
}
void am_release(App *a)
{
    Automation *u=a->automation;if(!u)return;
    am_stop(a);
    if(u->thread){WaitForSingleObject(u->thread,INFINITE);finish(a);}
    am_tray(a,true);
    if(u->owner)CloseHandle(u->owner);
    au_free(&u->model);free(u);a->automation=NULL;
}
static bool capacity(App *a,bool collected,AuTime now)
{
    Automation *u=a->automation;bool dirty=false,query=false;
    for(unsigned i=0;i<u->model.h.disks;i++){
        AuMonitor *d=u->model.volumes+i;
        if(!(d->flags&AU_MONITOR))continue;
        bool due=now<d->sampled || now-d->sampled>=d->period || u->reset;
        if(!collected){if(due)query=true;continue;}
        DsvmVolume *v=NULL;
        if(!a->volumeError)for(int j=0;j<26;j++)
            if(a->present[j] && !_wcsicmp(a->volumes[j].guid,d->guid))v=a->volumes+j;
        bool known=v && v->volume_space_known && v->total;
        if(!due && known==(d->state!=AU_UNKNOWN) && (!v || !_wcsicmp(v->root,d->root)))continue;
        if(au_sample(d,v,now)){
            wchar_t msg[256],space[64];size_text(a,d->free,space,64);
            swprintf(msg,256,W("%ls  ·  %ls  ·  剩余 %ls  ·  已用 %.1f%%","%ls  ·  %ls  ·  %ls free  ·  %.1f%% used"),
                     d->root,am_health(a,d),space,100.0*(double)d->used/(double)d->total);
            d->notice=am_notify(a,msg,true);
        }
        dirty=true;
    }
    if(query && !a->enumeration.thread)volume_start(a);
    return dirty;
}
bool am_collect(App *a,bool volumes)
{
    Automation *u=a->automation;
    if(!u)return false;
    bool changed=false;
    if(u->thread && WaitForSingleObject(u->thread,0)==WAIT_OBJECT_0){finish(a);changed=true;}
    if(a->closing || !u->owner || u->failed || u->modal)return changed;
    ULONGLONG tick=GetTickCount64();
    if(u->thread && u->open && !u->hidden && tick-u->redraw>=500){changed=true;u->redraw=tick;}
    if(!volumes && !u->reset && tick-u->refresh<1000)return changed;
    u->refresh=tick;
    AuTime now=au_now();
    bool reset=u->reset || now<u->now || now>u->now+1 || tick-u->tick>65000;
    bool dirty=false;
    if(now!=u->now || reset)dirty=schedule(a,now,reset);
    u->now=now;u->tick=tick;
    dirty=capacity(a,volumes,now)||dirty;u->reset=false;
    if(dirty){am_save(a);return true;}
    if(!u->thread && !a->dialog && !a->job.thread && !ex_busy(a) && !cu_ui_busy(a) && !a->history->thread){
        AuTask *next=au_first(&u->model,u->paused);
        if(next){begin(a,next);changed=true;}
    }
    return changed;
}
