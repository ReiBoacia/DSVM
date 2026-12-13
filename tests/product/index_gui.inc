/* Uses the real automation fixtures, consent dialog, window and message pump. */
#include "index_ui.h"
static bool ix_drain(App *a)
{
    ULONGLONG end=GetTickCount64()+12000;
    do{
        if(!drain(a))return false;
        if(!IsWindow(a->hwnd) || (!im_busy(a) && !ex_busy(a) && !recent_busy(a)))return true;
        Sleep(5);
    }while(GetTickCount64()<end);
    return false;
}
static int ix_background(App *a,const wchar_t *dir,unsigned mode,bool live)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    CHECK(add(m,dir,NULL,AU_ENABLE|AU_LOW|AU_SNAPSHOT|mode,L"项目资料"));
    /* The fixture synthesizes a tick in the current minute. Do not let
       persistence or the first window timer turn it into a missed tick. */
    if(!live){
        SYSTEMTIME utc;GetSystemTime(&utc);
        if(utc.wSecond>=57)Sleep((60u-utc.wSecond)*1000u);
    }
    AuTime now=au_now(),due=now+(live?1:0);SYSTEMTIME time;
    CHECK(au_local(due,NULL,&time));
    AuSchedule *p=&m->tasks[0].spec.plan;
    p->hour=time.wHour;p->minute=time.wMinute;p->next=due;
    if(!live){u->now=now-1;u->refresh=0;}
    CHECK(u->owner && !u->failed);
    CHECK(m->tasks[0].spec.flags==(AU_ENABLE|AU_LOW|AU_SNAPSHOT|mode));
    CHECK(p->hour<24 && p->minute<60 && p->next>0);
    CHECK(am_save(a));
    if(!live){
        CHECK(am_collect(a,false));
        fprintf(stderr,"due=%lld tick=%lld state=%u ticket=%llu records=%u\n",
            (long long)due,(long long)u->now,(unsigned)m->tasks[0].spec.state,
            (unsigned long long)m->tasks[0].ticket,(unsigned)m->h.records);
        CHECK(u->now==due && m->tasks[0].ticket && m->tasks[0].spec.state==AU_QUEUED && !m->h.records);
    }
    ULONGLONG end=GetTickCount64()+(live?76000:9000);
    while(!m->h.records && GetTickCount64()<end){CHECK(ix_drain(a));Sleep(10);}
    AuRecord *r=m->h.log;
    fprintf(stderr,"records=%u state=%u code=%u save_error=%u manual=%u\n",
        (unsigned)m->h.records,(unsigned)r->state,(unsigned)r->code,(unsigned)r->save_error,(unsigned)r->manual);
    CHECK(m->h.records==1 && r->state==AU_DONE && r->snapshot && !r->manual);
    CHECK(u->work.index.mode==(unsigned)(mode==AU_INCREMENTAL?IX_DELTA:IX_AUTO));
    CHECK((r->actual==IX_FULL && r->reason!=IX_OK) || (r->actual==IX_DELTA && r->reason==IX_OK));
    printf("scheduled=%lld actual=%u reason=%u snapshot=%lld files=%llu\n",due,r->actual,r->reason,r->snapshot,r->files);
    return 0;
}
static int ix_gui(App *a,Fixture *f,const wchar_t *name)
{
    CHECK(owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-wal") &&
          owned(f,L"history.db-shm") && owned(f,L"history.db-journal") && owned(f,L"index.db") &&
          owned(f,L"index.db-journal") && owned(f,L"index.db-wal") && owned(f,L"index.db-shm"));
    IndexUI *u=a->indexes;int k=f->root[4]-L'A';CHECK(k>=0 && k<26 && a->present[k]);
    CHECK(!a->prefs.indexed && a->prefs.scanMode==IX_FULL && a->prefs.verifyDays==7);
    if(CASE("defaults")){
        gui_action(a,IM_OPEN);CHECK(ix_drain(a) && !u->list.count && GetFileAttributesW(u->db)==INVALID_FILE_ATTRIBUTES);return 0;
    }
    if(CASE("modes")){
        for(int page=0;page<2;page++){
            gui_action(a,NAV+page);
            for(int i=0;i<3;i++){
                gui_action(a,IM_MODE+i);CHECK(a->prefs.scanMode==(unsigned)i && paint(a));
            }
        }
        CHECK(!a->prefs.indexed);return 0;
    }
    gui_action(a,NAV+7);gui_action(a,THEME+1);gui_action(a,LANG+1);
    gui_action(a,IM_OPEN);CHECK(ix_drain(a) && act(a,IM_TOGGLE) && a->prefs.indexed);
    gui_action(a,IM_DAYS+2);gui_action(a,IM_MODE+IX_AUTO);
    if(CASE("enable")){
        gui_action(a,IM_TOGGLE);
        CHECK(!a->prefs.indexed && !u->list.count && GetFileAttributesW(u->db)==INVALID_FILE_ATTRIBUTES);return 0;
    }
    if(CASE("persistence")){
        a->prefs.indexed=false;CHECK(settings_load(a) && a->prefs.indexed && a->prefs.verifyDays==30 && a->prefs.scanMode==IX_AUTO);
        return 0;
    }
    if(CASE("language") || CASE("themes")){
        for(int i=0;i<3;i++){
            gui_action(a,NAV+7);gui_action(a,(CASE("themes")?THEME:LANG)+i);gui_action(a,IM_OPEN);
            CHECK(ix_drain(a) && paint(a) && u->open);
            if(CASE("themes") && i)CHECK(a->theme.dark==(i==2));
            if(CASE("language") && i)CHECK(!wcscmp(tr(a,T_settings),i==1?L"设置":L"Settings"));
        }
        return 0;
    }
    wchar_t *dir=fixture_dir(f,f->root,L"项目资料");
    wchar_t *docs=dir?fixture_dir(f,dir,L"设计文档"):NULL,*images=dir?fixture_dir(f,dir,L"图片"):NULL;
    CHECK(docs && images && fixture_file(f,docs,L"记录.txt",234) && fixture_file(f,images,L"背景.png",148)
        && fixture_file(f,dir,L"清单.csv",85));
    if(CASE("schedule") || CASE("auto"))return ix_background(a,dir,CASE("schedule")?AU_INCREMENTAL:AU_AUTOMATIC,false);
    gui_action(a,NAV);CHECK(ix_drain(a));
    CHECK(gui_prompt(a,k,dir+4));gui_action(a,CONFIRM);CHECK(ix_drain(a));
    Summary *s=&a->results[k];
    CHECK(s->phase==DSVM_DONE && s->index.requested==IX_AUTO && s->index.actual==IX_FULL && s->index.examined>=3);
    CHECK(s->index.state==IX_VALID || s->index.state==IX_STALE);
    if(CASE("overview")){CHECK(a->detail==k && paint(a));return 0;}
    if(CASE("capture")){
        SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1150),gui_scale(a,810),SWP_NOZORDER|SWP_NOACTIVATE);
        CHECK(!render(a,L"overview.bmp"));
    }
    gui_action(a,NAV+1);CHECK(ix_drain(a));
    gui_action(a,IM_MODE+IX_DELTA);CHECK(ex_scan(a) && ix_drain(a));
    IxReport *obs=&a->browser->cache.data.index;
    CHECK(obs->requested==IX_DELTA && (obs->state==IX_VALID || obs->state==IX_STALE));
    CHECK(a->browser->cache.data.count==3 && a->browser->pages[0].ready && paint(a));
    if(CASE("directory"))return 0;
    if(CASE("capture")){
        CHECK(!render(a,L"directory.bmp"));
        gui_action(a,NAV+7);gui_action(a,THEME+2);gui_action(a,LANG+2);
    }
    gui_action(a,IM_OPEN);CHECK(ix_drain(a) && u->list.count==1 && u->list.bytes && paint(a));
    if(CASE("capture")){
        CHECK(!render(a,L"indexes.bmp"));
        CHECK(!ix_background(a,dir,AU_INCREMENTAL,true));
        CHECK(CopyFileW(a->automation->path,L"observed.dat",TRUE));
        CHECK(CopyFileW(a->history->database,L"observed.db",TRUE));
        gui_action(a,NAV+7);gui_action(a,AM_OPEN);gui_action(a,AM_LOG);CHECK(ix_drain(a));
        CHECK(!render(a,L"scheduled.bmp"));ShowWindow(a->hwnd,SW_HIDE);return 0;
    }
    if(CASE("remove")){
        CHECK(act(a,IM_REMOVE) && ix_drain(a) && !u->list.count && !u->result);
        CHECK(GetFileAttributesW(dir)!=INVALID_FILE_ATTRIBUTES);return 0;
    }
    if(CASE("rebuild")){
        CHECK(act(a,IM_REBUILD) && ix_drain(a) && u->list.count==1 && !u->result && u->last.actual==IX_FULL);
        return 0;
    }
    if(CASE("conflict")){
        CHECK(am_lock(a,false));CHECK(!im_start(a,IM_REBUILD,0) && GetLastError()==ERROR_BUSY);am_unlock(a);return 0;
    }
    int64_t old=u->list.rows[0].id;
    CHECK(im_start(a,IM_REBUILD,0));
    if(CASE("close")){
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT);gui_action(a,CONFIRM);
        CHECK(ix_drain(a) && !IsWindow(a->hwnd));return 0;
    }
    CHECK(CASE("cancel"));gui_action(a,IM_CANCEL);CHECK(ix_drain(a));
    CHECK(u->last.reason==IX_CANCEL && u->list.count==1 && u->list.rows[0].id==old);return 0;
}
int index_gui_case(App *a,Fixture *f,const wchar_t *name)
{
    int rc=ix_gui(a,f,name);
    if(IsWindow(a->hwnd) && a->automation){
        a->automation->quit=true;am_stop(a);im_cancel(a);hu_cancel(a);CHECK(ix_drain(a));
    }
    return rc;
}
