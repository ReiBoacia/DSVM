#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "fixture.h"
#include "automation_ui.h"
#include <shellapi.h>
#include <string.h>
#define CASE(key) (!wcscmp(name,L##key))

static bool paint(App *a)
{
    HDC dc=GetDC(a->hwnd);if(!dc)return false;
    gui_paint(a,dc);ReleaseDC(a->hwnd,dc);return true;
}
static bool drain(App *a)
{
    ULONGLONG until=GetTickCount64()+10000;
    do{
        MSG msg;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE))if(msg.message!=WM_QUIT){
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(!IsWindow(a->hwnd))return true;
        if(!a->automation->thread && !a->history->thread && !a->job.thread && !a->enumeration.thread && !a->closing)return true;
        Sleep(5);
    }while(GetTickCount64()<until);
    return false;
}
static bool add(AuModel *m,const wchar_t *path,const wchar_t *second,unsigned flags,const wchar_t *title)
{
    AuTask t={0};t.spec.count=second?2:1;t.spec.flags=flags;
    t.spec.plan=(AuSchedule){AU_DAY,9,30,1,1,60,0,0,0};
    t.spec.plan.next=au_next(&t.spec.plan,au_now(),NULL);
    lstrcpynW(t.spec.name,title,80);
    t.targets=calloc(t.spec.count,sizeof(AuTarget));
    if(t.targets && au_target(path,t.targets) && (!second || au_target(second,t.targets+1)) && au_put(m,&t))return true;
    au_drop(&t);return false;
}
static int invoking;
static const wchar_t *scope;
static BOOL CALLBACK fill(HWND h,LPARAM param)
{
    if(!IsWindowVisible(h) || GetWindow(h,GW_OWNER)!=(HWND)param)return TRUE;
    if(GetDlgItem(h,IDYES)){PostMessageW(h,WM_COMMAND,IDYES,0);invoking=0;return FALSE;}
    if(!GetDlgItem(h,20))return TRUE;
    if(GetDlgItem(h,30)){
        SetDlgItemTextW(h,11,invoking==AM_NEW?L"计划 1":L"Edited");
        SetDlgItemTextW(h,12,scope+4);
        CheckDlgButton(h,20,BST_CHECKED);
        SendDlgItemMessageW(h,13,CB_SETCURSEL,AU_WEEK,0);
    }else{
        CheckDlgButton(h,20,BST_CHECKED);SetDlgItemInt(h,11,25,FALSE);
    }
    invoking=0;PostMessageW(h,WM_COMMAND,IDOK,0);return FALSE;
}
static VOID CALLBACK answer(HWND h,UINT msg,UINT_PTR timer,DWORD tick)
{
    (void)msg;(void)timer;(void)tick;
    if(invoking)EnumThreadWindows(GetCurrentThreadId(),fill,(LPARAM)h);
}
static bool act(App *a,int id)
{
    invoking=id;
    if(!SetTimer(a->hwnd,181,50,answer))return false;
    gui_action(a,id);KillTimer(a->hwnd,181);return !invoking && paint(a);
}
/* All extra paths are under the fresh, dedicated fixture. */
static bool owned(Fixture *f,const wchar_t *leaf)
{
    if(f->count>=128)return false;
    wchar_t *path=ds_join(f->root,leaf);if(!path)return false;
    f->owned[f->count++]=(OwnedPath){path,false};return true;
}
static int capture(App *,Fixture *,const wchar_t *);
static int run(App *a,Fixture *f,const wchar_t *name)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    CHECK(u->owner && !u->failed && u->custom);
    CHECK(owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-wal") &&
          owned(f,L"history.db-shm") && owned(f,L"history.db-journal"));
    CHECK(!m->h.options && !m->h.count && !m->h.disks && !u->tray && !u->thread);
    int k=f->root[4]-L'A';CHECK(k>=0 && k<26 && a->present[k]);
    wchar_t *dir=fixture_dir(f,f->root,L"项目 资料");
    wchar_t *file=dir?fixture_file(f,dir,L"数据.bin",42):NULL;CHECK(file);
    scope=dir;
    if(CASE("capture"))return capture(a,f,dir);
    if(CASE("defaults")){
        AuMonitor d=au_defaults();CHECK(!(d.flags&(AU_ALERT|AU_MONITOR)));
        CHECK(GetFileAttributesW(u->path)==INVALID_FILE_ATTRIBUTES);
        CHECK(!am_hide(a,AU_HIDDEN));return 0;
    }
    if(CASE("legacy")){
        a->prefs.theme=2;a->prefs.language=2;
        CHECK(settings_save(a) && settings_load(a) && a->prefs.theme==2 && a->prefs.language==2);
        AuModel old={0};CHECK(au_load(u->path,&old) && !old.h.count && !old.h.options);
        CHECK(!a->prefs.autoHistory && !a->prefs.historyConsent);return 0;
    }
    if(CASE("owner")){
        CHECK(!au_owner(u->path));
        App *b=calloc(1,sizeof(*b));CHECK(b && gui_create(b,GetModuleHandleW(NULL),a->settingsPath));
        CHECK(!b->automation->owner && !b->automation->tray && !am_save(b));
        CHECK(am_lock(a,true) && !am_lock(b,false));am_unlock(a);
        CHECK(am_lock(b,false));am_unlock(b);CHECK(drain(b));
        SendMessageW(b->hwnd,WM_CLOSE,0,0);task_release(b);free(b);return 0;
    }
    if(CASE("startup")){
        CHECK(owned(f,L"受控 登录.lnk"));
        wchar_t *link=f->owned[f->count-1].path+4;
        wchar_t exe[32768];CHECK(GetModuleFileNameW(NULL,exe,32768));
        CHECK(am_link(link,exe,0)==0 && am_link(link,exe,1)==1 && am_link(link,exe,0)==1);
        CHECK(am_link(link,file+4,0)==2 && am_link(link,exe,-1)==0);
        CHECK(am_link(link,file+4,1)==1 && am_link(link,file+4,0)==1 && am_link(link,file+4,-1)==0);
        CHECK(am_link(file+4,exe,-1)==-1 && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES);
        return 0;
    }
    gui_action(a,NAV+7);gui_action(a,AM_OPEN);CHECK(u->open && a->page==7 && paint(a) && drain(a));
    if(CASE("edit")){
        CHECK(act(a,AM_NEW) && m->h.count==1 && m->tasks[0].spec.plan.cycle==AU_WEEK);
        CHECK(m->tasks[0].spec.flags==(AU_LOW|AU_ENABLE));uint64_t id=m->tasks[0].spec.id;
        CHECK(act(a,AM_EDIT) && !wcscmp(m->tasks[0].spec.name,L"Edited") && m->tasks[0].spec.id==id);
        gui_action(a,AM_TOGGLE);CHECK(m->tasks[0].spec.state==AU_DISABLED);
        gui_action(a,AM_TOGGLE);CHECK(m->tasks[0].spec.plan.next>au_now());
        CHECK(act(a,AM_REMOVE) && !m->h.count && GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES);return 0;
    }
    if(CASE("monitor")){
        gui_action(a,AM_DISKS);CHECK(act(a,AM_VOLUME+k) && drain(a) && m->h.disks==1);
        AuMonitor *d=m->volumes;CHECK((d->flags&AU_MONITOR) && d->gib==25 && d->sampled);
        DsvmVolume v=a->volumes[k];v.volume_space_known=true;v.free=AU_GIB;v.total=100*AU_GIB;v.used=99*AU_GIB;
        CHECK(!au_sample(d,&v,au_now()) && d->state==AU_CRITICAL && paint(a));
        CHECK(am_save(a));AuModel copy={0};CHECK(au_load(u->path,&copy) && copy.volumes[0].state==AU_CRITICAL);
        au_free(&copy);return 0;
    }
    if(CASE("tray")){
        gui_action(a,AM_CLOSE);CHECK(u->tray);
        ShowWindow(a->hwnd,SW_SHOWNOACTIVATE);SendMessageW(a->hwnd,WM_CLOSE,0,0);
        CHECK(u->hidden && !IsWindowVisible(a->hwnd));
        SendMessageW(a->hwnd,AM_CALLBACK,1,WM_LBUTTONDBLCLK);
        CHECK(!u->hidden && IsWindowVisible(a->hwnd));
        NOTIFYICONDATAW d={0};d.cbSize=sizeof(d);d.hWnd=a->hwnd;d.uID=1;
        CHECK(Shell_NotifyIconW(NIM_DELETE,&d));SendMessageW(a->hwnd,u->created,0,0);
        CHECK(u->tray && Shell_NotifyIconW(NIM_MODIFY,&d));
        gui_action(a,AM_CLOSE);CHECK(!u->tray);return 0;
    }
    if(CASE("language") || CASE("layout")){
        for(int i=1;i<=2;i++){
            gui_action(a,NAV+7);gui_action(a,LANG+i);gui_action(a,THEME+i);
            CHECK(a->theme.dark==(i==2) && !wcscmp(am_state(a,AU_DONE),i==1?L"已完成":L"Completed"));
            if(CASE("layout")){
                RECT rect={0,0,960,960};SendMessageW(a->hwnd,0x02e0,MAKEWPARAM(168,168),(LPARAM)&rect);
                CHECK(a->dpi==168);
            }
            for(int j=AM_OPEN;j<=AM_SYSTEM;j++){gui_action(a,j);CHECK(paint(a) && u->open);}
        }
        return 0;
    }
    bool save=CASE("snapshot") || CASE("snapshot-error") || CASE("partial");
    wchar_t *more=NULL;
    if(CASE("multiple")){
        more=fixture_dir(f,f->root,L"More");CHECK(more && fixture_file(f,more,L"b.dat",9));
    }
    CHECK(add(m,dir,more,AU_ENABLE|AU_LOW|(save?AU_SNAPSHOT:0),L"Sample"));
    AuTask *t=m->tasks;
    CHECK(am_save(a) && paint(a));
    if(CASE("pre-cancel")){
        AuWork worker={0};worker.task=*t;worker.cancel=CreateEventW(NULL,TRUE,TRUE,NULL);CHECK(worker.cancel);
        CHECK(!au_worker(&worker) && worker.result.state==AU_CANCELLED && !worker.result.files);
        CloseHandle(worker.cancel);return 0;
    }
    if(CASE("persistence")){
        AuMonitor d=au_defaults();d.flags|=AU_MONITOR|AU_ALERT;
        DsvmVolume v=a->volumes[k];lstrcpynW(d.guid,v.guid,64);
        v.volume_space_known=true;v.total=100*AU_GIB;v.used=99*AU_GIB;v.free=AU_GIB;
        CHECK(au_sample(&d,&v,100));
        m->volumes=calloc(1,sizeof(d));CHECK(m->volumes);m->h.disks=1;*m->volumes=d;
        CHECK(am_save(a));AuModel b={0};CHECK(au_load(u->path,&b) && !au_sample(b.volumes,&v,180));
        au_free(&b);return 0;
    }
    if(CASE("recover")){
        t->spec.state=AU_RUNNING;t->spec.plan.next=au_now()+400;CHECK(am_save(a));
        am_release(a);CHECK(am_init(a));u=a->automation;
        CHECK(u->owner && !u->failed && !u->thread && u->model.h.log[0].state==AU_CANCELLED);
        CHECK(!u->model.tasks->ticket && u->model.tasks->spec.plan.next>au_now());return 0;
    }
    if(CASE("invalid-config")){
        t->spec.plan.hour=45;CHECK(!au_save(u->path,m));
        AuModel b={0};CHECK(au_load(u->path,&b) && b.tasks[0].spec.plan.hour==9);au_free(&b);return 0;
    }
    if(CASE("notify-off")){
        CHECK(!u->tray && am_notify(a,L"DSVM",true)!=AU_SUBMITTED);return 0;
    }
    if(CASE("long-link")){
        CHECK(owned(f,L"登录 测试.lnk"));
        wchar_t *link=f->owned[f->count-1].path+4;
        wchar_t *base=dir;
        for(int i=0;i<12;i++){
            base=fixture_dir(f,base,L"有空格的目录 0123456789 abcdef");CHECK(base);
        }
        wchar_t *stub=fixture_file(f,base,L"测试 程序.exe",0);CHECK(stub && wcslen(stub)>MAX_PATH);
        int state=am_link(link,stub+4,1);
        if(state==1){CHECK(am_link(link,stub+4,0)==1 && am_link(link,stub+4,-1)==0);}
        else CHECK(state==-1 && GetFileAttributesW(link)==INVALID_FILE_ATTRIBUTES);
        fprintf(stderr,"long shell path status=%d\n",state);return 0;
    }
    if(CASE("export")){
        CHECK(CopyFileW(u->path,L"fixture.dat",TRUE));return 0;
    }
    if(CASE("settings")){
        AuModel copy={0};CHECK(au_load(u->path,&copy) && copy.h.count==1 && copy.h.version==1 &&
            copy.tasks[0].spec.id==t->spec.id && !wcscmp(copy.tasks[0].targets[0].path,dir));
        au_free(&copy);return 0;
    }
    if(CASE("corruption")){
        HANDLE h=CreateFileW(u->path,FILE_APPEND_DATA,0,NULL,OPEN_EXISTING,0,NULL);
        DWORD n;CHECK(h!=INVALID_HANDLE_VALUE && WriteFile(h,"!",1,&n,NULL));CloseHandle(h);
        AuModel bad={0};CHECK(!au_load(u->path,&bad) && !bad.h.count && !bad.h.options);return 0;
    }
    if(CASE("locked")){
        HANDLE h=CreateFileW(u->path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        CHECK(h!=INVALID_HANDLE_VALUE && !am_save(a) && u->failed);CloseHandle(h);
        CHECK(!am_collect(a,false) && !u->thread);AuModel old={0};CHECK(au_load(u->path,&old) && old.h.count==1);
        au_free(&old);return 0;
    }
    if(CASE("precedence")){
        CHECK(add(m,dir,NULL,AU_ENABLE,L"Another"));
        CHECK(au_enqueue(m,0,false) && !au_enqueue(m,1,false) && au_enqueue(m,1,true));
        CHECK(!m->tasks[0].ticket && m->tasks[0].spec.result==AU_MISSED);
        CHECK(au_first(m,false)==m->tasks+1 && !au_enqueue(m,1,true));am_stop(a);return 0;
    }
    if(CASE("queued-cancel") || CASE("pause")){
        CHECK(au_enqueue(m,0,false));
        gui_action(a,CASE("pause")?AM_PAUSE:AM_CANCEL);
        CHECK(!t->ticket && !u->thread && m->h.log[0].state==AU_CANCELLED);
        if(CASE("pause"))CHECK(u->paused);
        return 0;
    }
    if(CASE("resume") || CASE("schedule")){
        u->now=au_now()-1;t->spec.plan.next=u->now+1;u->refresh=0;
        if(CASE("resume"))SendMessageW(a->hwnd,WM_POWERBROADCAST,PBT_APMRESUMEAUTOMATIC,0);
        CHECK(am_collect(a,false));
        if(CASE("resume")){CHECK(t->spec.result==AU_MISSED && !t->ticket && !u->thread);return 0;}
        CHECK(t->ticket && !t->manual && t->spec.plan.next>u->now);
    }else CHECK(au_enqueue(m,0,true));
    if(CASE("conflicts")){
        CHECK(job_start(a,k,dir+4));u->refresh=0;am_collect(a,false);
        CHECK(!u->thread && t->spec.state==AU_QUEUED);
        CHECK(WaitForSingleObject(a->job.thread,5000)==WAIT_OBJECT_0);
        CHECK(job_collect(a));
        /* Volume refresh also drives am_collect. Observe the handoff before
           pumping messages can run the entire queued job to completion. */
        CHECK(!a->scanGate && !u->thread && t->ticket && t->spec.state==AU_QUEUED);
    }
    HANDLE lock=NULL;
    if(CASE("target"))t->targets[0].ref.identity.FileId.Identifier[0]^=1;
    if(CASE("identity"))t->targets[0].ref.guid[11]=t->targets[0].ref.guid[11]==L'0'?L'1':L'0';
    if(CASE("remap"))t->targets[0].path[4]=L'?';
    if(CASE("partial")){
        wchar_t *child=fixture_dir(f,dir,L"locked");CHECK(child);
        lock=CreateFileW(child,FILE_LIST_DIRECTORY,0,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        CHECK(lock!=INVALID_HANDLE_VALUE);
    }
    if(CASE("scan-error"))lstrcpynW(u->rules,file,32768);
    if(CASE("snapshot-error"))lstrcpynW(a->history->database,dir,32768);
    u->refresh=0;am_collect(a,false);CHECK(u->thread && a->scanGate);
    if(CASE("close")){
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT);gui_action(a,CONFIRM);
        CHECK(drain(a) && !IsWindow(a->hwnd) && !a->scanGate);return 0;
    }
    if(CASE("running-cancel")){
        gui_action(a,AM_CANCEL);CHECK(t->spec.state==AU_STOPPING && WaitForSingleObject(u->work.cancel,0)==WAIT_OBJECT_0);
    }
    CHECK(drain(a));if(lock)CloseHandle(lock);
    CHECK(!a->scanGate && !t->ticket && m->h.records==1);
    AuRecord *rec=m->h.log;
    fprintf(stderr,"state=%u code=%u save=%u files=%llu\n",rec->state,rec->code,rec->save_error,rec->files);
    if(CASE("target") || CASE("identity")){CHECK(rec->state==AU_MISSING && !(t->spec.flags&AU_ENABLE));}
    else if(CASE("partial")){CHECK(rec->state==AU_PARTIAL && !rec->snapshot);}
    else if(CASE("scan-error")){CHECK(rec->state==AU_FAILED);}
    else if(CASE("running-cancel")){CHECK(rec->state==AU_CANCELLED || rec->state==AU_DONE);}
    else{
        CHECK(rec->state==AU_DONE && rec->files==(more?2u:1u) && rec->logical==(more?51u:42u));
        if(CASE("snapshot")){
            CHECK(rec->snapshot==1 && !rec->save_error);
            History *h=NULL;HistError err={0};
            CHECK(!hist_open(a->history->database,false,NULL,&h,&err) && !hist_integrity(h,&err));
            HistGrid g={0};HistQuery q={0};q.limit=10;
            CHECK(!hist_query(h,H_LIST,&q,&g,&err) && g.rows==1);hist_grid_free(&g);hist_close(h);
        }else if(CASE("snapshot-error")){CHECK(rec->save_error && !rec->snapshot);}
        else CHECK(!rec->snapshot && GetFileAttributesW(a->history->database)==INVALID_FILE_ATTRIBUTES);
        if(CASE("schedule"))CHECK(!rec->manual && t->spec.automatic && !t->ticket);
    }
    return 0;
}
int automation_case(App *a,Fixture *f,const wchar_t *name)
{
    int rc=run(a,f,name);
    if(IsWindow(a->hwnd) && a->automation){
        a->automation->quit=true;am_stop(a);hu_cancel(a);CHECK(drain(a));
    }
    return rc;
}
/* Explicit visual run only, outside CTest. Read this window's live client pixels. */

static int save_client(HWND h,const wchar_t *name)
{
    if(!IsWindowVisible(h))ShowWindow(h,SW_SHOWNOACTIVATE);
    RedrawWindow(h,NULL,NULL,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    DwmFlush();
    RECT r;GetClientRect(h,&r);
    int width=r.right,height=r.bottom;
    bool composited=GetEnvironmentVariableW(L"DSVM_PICTURES",NULL,0) &&
        (!wcsncmp(name,L"rail-",5) || !wcsncmp(name,L"cleanup-",8));
    POINT origin={0};
    if(composited){
        DwmFlush();Sleep(45);DwmFlush();ClientToScreen(h,&origin);
        RECT live={origin.x,origin.y,origin.x+width,origin.y+height},overlap;
        for(HWND top=GetWindow(h,GW_HWNDPREV);top;top=GetWindow(top,GW_HWNDPREV)){
            RECT bounds;DWORD cloaked=0;
            if(!IsWindowVisible(top) || IsIconic(top) || !GetWindowRect(top,&bounds))continue;
            DwmGetWindowAttribute(top,14,&cloaked,sizeof(cloaked));
            if(!cloaked && IntersectRect(&overlap,&live,&bounds))return 1;
        }
        for(int j=5;j<height;j+=64)for(int i=5;i<width;i+=64)
            if(GetAncestor(WindowFromPoint((POINT){origin.x+i,origin.y+j}),GA_ROOT)!=h)return 1;
    }
    HWND ownerDC=composited?NULL:h;
    HDC display=GetDC(ownerDC),dc=CreateCompatibleDC(display);
    BITMAPINFO bi={0};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=width;bi.bmiHeader.biHeight=-height;bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
    void *pixels=NULL;HBITMAP bmp=CreateDIBSection(display,&bi,DIB_RGB_COLORS,&pixels,NULL,0);
    HGDIOBJ old=SelectObject(dc,bmp);if(!BitBlt(dc,0,0,width,height,display,origin.x,origin.y,SRCCOPY))return 1;GdiFlush();
    BITMAPFILEHEADER fh={0};fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(BITMAPINFOHEADER);
    fh.bfSize=fh.bfOffBits+width*height*4;
    FILE *f=_wfopen(name,L"wb");if(!f)return 1;
    fwrite(&fh,sizeof(fh),1,f);fwrite(&bi.bmiHeader,sizeof(BITMAPINFOHEADER),1,f);
    fwrite(pixels,4,width*height,f);fclose(f);
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);ReleaseDC(ownerDC,display);return 0;
}

static int render(App *a,const wchar_t *name)
{
    theme_material(a,false);
    return save_client(a->hwnd,name);
}
static int capture(App *a,Fixture *f,const wchar_t *dir)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    wchar_t *second=fixture_dir(f,f->root,L"工程归档");
    CHECK(second && fixture_file(f,second,L"记录.txt",120));
    CHECK(add(m,dir,NULL,AU_ENABLE|AU_LOW|AU_SNAPSHOT,L"项目资料"));
    CHECK(add(m,second,NULL,AU_ENABLE|AU_LOW,L"每周归档"));
    m->tasks[1].spec.plan.cycle=AU_WEEK;
    m->tasks[1].spec.plan.next=au_next(&m->tasks[1].spec.plan,au_now(),NULL);
    AuTime deadline=au_now()+1;SYSTEMTIME local;
    CHECK(au_local(deadline,NULL,&local));
    m->tasks->spec.plan.hour=local.wHour;m->tasks->spec.plan.minute=local.wMinute;
    m->tasks->spec.plan.next=deadline;
    int k=f->root[4]-L'A';DsvmVolume *v=a->volumes+k;
    AuMonitor *disk=calloc(1,sizeof(*disk));CHECK(disk);
    m->volumes=disk;m->h.disks=1;*disk=au_defaults();
    lstrcpynW(disk->guid,v->guid,64);disk->flags|=AU_MONITOR;
    CHECK(!au_sample(disk,v,au_now()) && am_save(a));
    gui_action(a,NAV+7);gui_action(a,THEME+1);gui_action(a,LANG+1);gui_action(a,AM_OPEN);
    CHECK(drain(a));CHECK(au_enqueue(m,1,true));
    ULONGLONG limit=GetTickCount64()+76000;
    while(m->h.records<2 && GetTickCount64()<limit){CHECK(drain(a));Sleep(10);}
    CHECK(drain(a) && m->h.records==2 && m->h.log[0].snapshot && !m->h.log[0].manual);
    printf("real scheduled minute=%lld snapshot=%lld records=%u\n",deadline,m->h.log[0].snapshot,m->h.records);
    CHECK(CopyFileW(u->path,L"observed.dat",TRUE));
    SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1110),gui_scale(a,780),SWP_NOZORDER|SWP_NOACTIVATE);
    CHECK(!render(a,L"tasks.bmp"));
    gui_action(a,AM_DISKS);CHECK(!render(a,L"capacity.bmp"));
    gui_action(a,NAV+7);gui_action(a,THEME+2);gui_action(a,LANG+2);
    gui_action(a,AM_LOG);CHECK(!render(a,L"activity.bmp"));
    gui_action(a,AM_SYSTEM);CHECK(!render(a,L"background.bmp"));
    ShowWindow(a->hwnd,SW_HIDE);return 0;
}

#include "index_gui.inc"

#include "refinement.inc"

#include "quality.inc"
#include "visual.inc"

#include "ux.inc"
#include "final.inc"
