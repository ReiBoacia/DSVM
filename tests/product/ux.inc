/* These tests use normal production defaults with fresh per-test storage. */
#include <process.h>
#include <objbase.h>
#include <commctrl.h>
#include "sqlite3.h"
static bool result_paths(Fixture *f)
{
    return owned(f,L"results.db") && owned(f,L"results.db-journal") &&
        owned(f,L"results.db-shm") && owned(f,L"results.db-wal") &&
        owned(f,L"automation.dat") && owned(f,L"history.db") && owned(f,L"history.db-journal") &&
        owned(f,L"history.db-shm") && owned(f,L"history.db-wal") && owned(f,L"index.db");
}
static bool wait_recent(App *a)
{
    ULONGLONG end=GetTickCount64()+15000;
    do{
        MSG m;while(PeekMessageW(&m,NULL,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT)continue;
            TranslateMessage(&m);DispatchMessageW(&m);
        }
        if(!IsWindow(a->hwnd))return true;
        if(!recent_busy(a) && !a->enumeration.thread && !ex_busy(a) && !cu_ui_busy(a) && !a->job.thread &&
           !a->history->thread && !a->closing)return true;
        Sleep(5);
    }while(GetTickCount64()<end);
    return false;
}
static int child_run(const wchar_t *config,const wchar_t *mode)
{
    wchar_t exe[32768];CHECK(GetModuleFileNameW(NULL,exe,32768));
    intptr_t rc=_wspawnl(_P_WAIT,exe,L"gui",mode,config,NULL);
    printf("child %ls exit %lld\n",mode,(long long)rc);return (int)rc;
}
int recovery_child(const wchar_t *config,const wchar_t *mode)
{
    /* Constrain the helper to the fresh fixture. */
    wchar_t *base=NULL,*full=NULL;CHECK(!ds_path(FIXTURE_BASE,&base) && !ds_path(config,&full));
    size_t n=wcslen(base);
    CHECK(!_wcsnicmp(base,full,n) && !wcsncmp(full+n,L"\\run-",5) &&
          !wcscmp(wcschr(full+n+1,L'\\'),L"\\settings.ini"));
    if(!wcscmp(mode,L"recover-crash")){
        /* Simulate a process exit inside an uncommitted write in the private fixture. */
        wchar_t *tail=wcsrchr(full,L'\\');gui_copy(tail+1,L"results.db",12);
        sqlite3 *db=NULL;
        CHECK(GetFileAttributesW(full)!=INVALID_FILE_ATTRIBUTES && !sqlite3_open16(full+4,&db));
        CHECK(!sqlite3_exec(db,"PRAGMA cache_size=1;BEGIN IMMEDIATE;DELETE FROM blocks;DELETE FROM results;",NULL,NULL,NULL));
        ExitProcess(86);
    }
    free(base);free(full);
    CHECK(SUCCEEDED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED)));
    App *a=calloc(1,sizeof(*a));CHECK(a && gui_create(a,GetModuleHandleW(NULL),config));
    CHECK(wait_recent(a) && !a->resultError && a->hasResults && !a->browser->cache.data.count);
    bool clean=!wcscmp(mode,L"recover-clean"),verified=!wcscmp(mode,L"recover-verified");
    if(!clean){
        bool restored=false;for(int k=0;k<26;k++)if(a->results[k].restored && a->results[k].last.counts.files==3)restored=true;
        CHECK(restored);
    }
    gui_action(a,NAV+(clean?4:verified?3:1));if(clean){CHECK(control(a,RC_TOOLS));gui_action(a,RC_TOOLS);}CHECK(wait_recent(a) && !a->scanGate && paint(a));
    if(clean)CHECK(a->cleanup && a->cleanup->restored && a->cleanup->result.count && a->cleanup->visible_count);
    else{
        Inventory *s=&a->browser->cache;
        CHECK(s->restored && s->data.count==3 && s->data.progress.logical==219 && s->data.progress.phase==DSVM_DONE);
        CHECK(s->verified==verified && (!verified || (s->data.group_count==1 && s->data.groups[0].count==2)));
        CHECK(!a->history->lastSaved && !a->prefs.indexed);
        if(verified){gui_action(a,EX_ROW);CHECK(wait_recent(a) && a->browser->pages[2].count==2);}
    }
    SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(wait_recent(a) && !IsWindow(a->hwnd));
    task_release(a);free(a);CoUninitialize();return 0;
}
static int model_cases(App *a,const wchar_t *name)
{
    Browser *b=a->browser;ViewRequest *q=b->views;Inventory *v=&b->cache;DsvmAnalysis *d=&v->data;
    CHECK(q->allocationMap && !q->relative && !q->filter.asc && q->filter.sort==2);
    v->scope=_wcsdup(L"sample");d->progress.phase=DSVM_DONE;
    d->roots=calloc(2,sizeof(*d->roots));d->dirs=calloc(3,sizeof(*d->dirs));CHECK(d->roots && d->dirs);
    d->root_count=2;d->dir_count=3;
    for(int i=0;i<2;i++){
        DsvmVolume *vol=&d->roots[i].volume;
        gui_copy(vol->root,i?L"F:\\":L"C:\\",4);vol->total=i?2000:500;vol->used=i?900:175;
        vol->volume_space_known=true;vol->free=vol->total-vol->used;
        d->dirs[i].directory.parent=SIZE_MAX;
        d->dirs[i].directory.path=_wcsdup(vol->root);d->roots[i].path=_wcsdup(vol->root);
    }
    d->dirs[2].directory.path=_wcsdup(L"C:\\Data");d->dirs[2].directory.parent=0;
    d->dirs[2].directory.tree_bytes=300;d->dirs[2].unique_allocated=100;d->dirs[0].unique_allocated=160;
    CHECK(!ex_index(v));Projection *p=b->pages;
    CHECK(!ex_project(b,v,q,p) && p->count==2);
    if(CASE("drive-ratios")){
        CHECK(p->rows[0].allocated==900 && ex_basis(v,q,p,p->rows)==2000);
        CHECK(p->rows[1].allocated==175 && ex_basis(v,q,p,p->rows+1)==500);
    }else if(CASE("folder-ratio")){
        ex_projection_free(p);q->directory=0;CHECK(!ex_project(b,v,q,p));
        CHECK(p->count==1 && ratio_of(p->rows[0].allocated,ex_basis(v,q,p,p->rows))==.2);
        for(int mode=0;mode<3;mode++){
            q->map=mode==1;q->mixed=mode==2;q->relative=false;
            ex_arrange(p,(RECT){0,0,480,308},false);
            CHECK(ex_basis(v,q,p,&p->tiles->row)==500 && ex_basis(v,q,p,p->rows)==500 && p->areaBytes==100);
            q->relative=true;CHECK(ex_basis(v,q,p,p->rows)==160 && ex_basis(v,q,p,&p->tiles->row)==160);
        }
        q->allocationMap=false;ex_projection_free(p);CHECK(!ex_project(b,v,q,p) && p->rows[0].logical==300);
    }else if(CASE("default-sort")){
        CHECK(p->rows[0].index==1);q->filter.asc=true;ex_projection_free(p);
        CHECK(!ex_project(b,v,q,p) && p->rows[0].index==0);
    }else if(CASE("unknown")){
        d->roots[1].volume.volume_space_known=false;ex_projection_free(p);
        CHECK(!ex_project(b,v,q,p) && p->rows[0].index==0 && !p->rows[1].known && !ex_basis(v,q,p,p->rows+1));
    }else if(CASE("stable-color")){
        COLORREF color=ex_color(&a->theme,v,p->rows);
        CHECK(color!=ex_color(&a->theme,v,p->rows+1));
        q->filter.asc=true;ex_projection_free(p);CHECK(!ex_project(b,v,q,p) && color==ex_color(&a->theme,v,p->rows+1));
    }else if(CASE("capacity")){
        Summary *card=v->cards+2;DsvmVolume *vol=&d->roots[0].volume;uint64_t other;
        card->allocated=99;card->usage=calloc(1,sizeof(DsvmCategory));card->format=calloc(1,sizeof(DsvmCategory));
        CHECK(card->usage && card->format);card->usages=card->formats=1;
        card->usage->charged=card->format->charged=99;card->usage->logical=7000;
        CHECK(card_amounts(vol,card,&other) && other==76 && other+card->allocated+vol->free==vol->total);
        vol->free--;card->phase=DSVM_INCOMPLETE;
        CHECK(card_amounts(vol,card,&other) && other==76);
        vol->free+=2;CHECK(!card_amounts(vol,card,&other));vol->free--;
        card->allocated=176;CHECK(!card_amounts(vol,card,&other) && other==175);
    }else return 1;
    return 0;
}
static bool checked_scope,checked_color,save_scope,save_filter;
static HWND refine_owner;
static BOOL CALLBACK observe_scope(HWND h,LPARAM ptr)
{
    App *a=(App *)ptr;
    if(GetWindow(h,GW_OWNER)!=refine_owner)return TRUE;
    if(save_filter && GetDlgItem(h,137)){
        save_filter=save_client(h,L"filter-dark.bmp")!=0;
        PostMessageW(h,WM_COMMAND,IDCANCEL,0);return FALSE;
    }
    if(!GetDlgItem(h,113))return TRUE;
    HDC dc=GetDC(h);LRESULT brush=SendMessageW(h,WM_CTLCOLOREDIT,(WPARAM)dc,(LPARAM)GetDlgItem(h,111));
    checked_color=brush && GetTextColor(dc)==a->theme.ink && GetBkColor(dc)==a->theme.raised;ReleaseDC(h,dc);
    LRESULT count=SendDlgItemMessageW(h,113,LB_GETCOUNT,0,0);
    SendMessageW(h,WM_COMMAND,114,0);
    checked_scope=count>0 && SendDlgItemMessageW(h,113,LB_GETSELCOUNT,0,0)==count && GetWindowTextLengthW(GetDlgItem(h,111))>=3;
    if(save_scope)save_scope=save_client(h,L"scope-dark.bmp")!=0;
    SendMessageW(h,WM_COMMAND,116,0);
    checked_scope=checked_scope && !GetWindowTextLengthW(GetDlgItem(h,111));
    PostMessageW(h,WM_COMMAND,IDCANCEL,0);return FALSE;
}
static VOID CALLBACK check_scope(HWND h,UINT msg,UINT_PTR timer,DWORD tick)
{
    (void)msg;(void)tick;
    if(!EnumThreadWindows(GetCurrentThreadId(),observe_scope,GetWindowLongPtrW(h,GWLP_USERDATA)))KillTimer(h,timer);
}
static int ui_cases(App *a,const wchar_t *name)
{
    if(CASE("themes")){
        gui_action(a,NAV+7);int ids[]={SOLID_LIGHT,SOLID_DARK,THEME+1,THEME+2};
        for(int i=0;i<4;i++){
            gui_action(a,ids[i]);CHECK(control(a,ids[i]) && a->theme.dark==(i%2!=0) && a->prefs.standard==(i<2));
            CHECK(i>=2 || (!a->theme.mica && a->theme.actual==1));CHECK(settings_load(a));
        }
        gui_action(a,THEME);CHECK(!a->prefs.theme && !a->prefs.standard);return 0;
    }
    if(CASE("scope") || CASE("dark-controls")){
        gui_action(a,NAV+7);gui_action(a,THEME+2);gui_action(a,NAV+1);refine_owner=a->hwnd;
        CHECK(SetTimer(a->hwnd,185,40,check_scope));gui_action(a,EX_SCOPE);
        CHECK(checked_scope && checked_color && !ex_busy(a) && !a->browser->scope);return 0;
    }
    if(CASE("side-buttons")){
        gui_action(a,NAV+1);gui_action(a,NAV+2);
        SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON1),0);CHECK(a->page==1);
        SendMessageW(a->hwnd,WM_XBUTTONUP,MAKEWPARAM(0,XBUTTON2),0);CHECK(a->page==2 && !ex_busy(a));
        SendMessageW(a->hwnd,WM_SYSKEYDOWN,VK_LEFT,1L<<29);CHECK(a->page==1);
        SendMessageW(a->hwnd,WM_SYSKEYDOWN,VK_RIGHT,1L<<29);CHECK(a->page==2);return 0;
    }
    if(CASE("rail")){
        CHECK(paint(a));
        if(a->width>=1030)CHECK(rail_width(a)>170);
        SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,800),gui_scale(a,665),SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
        CHECK(paint(a)&&rail_width(a)==66);rail_to(a,true);a->product->railAt=gui_now()-201;rail_step(a);
        CHECK(rail_width(a)>170 && paint(a));rail_to(a,false);a->product->railAt=gui_now()-201;rail_step(a);
        CHECK(rail_width(a)==66 && !a->scanGate);return 0;
    }
    if(CASE("tooltip")){
        CHECK(!advanced_hint(a,SCAN) && !advanced_hint(a,NAV+1) && advanced_hint(a,IM_MODE+1));
        gui_action(a,NAV+7);gui_action(a,PREF_TAB+2);CHECK(control(a,SAVE_RESULTS));
        a->focus=SAVE_RESULTS;SendMessageW(a->hwnd,WM_KEYDOWN,VK_F1,0);CHECK(paint(a) && *a->product->hint);
        SendMessageW(a->hwnd,WM_MOUSELEAVE,0,0);CHECK(!a->product->hover);return 0;
    }
    if(CASE("version")){
        CHECK(!wcscmp(DSVM_TAG_W,L"v1.1.0") && !(GetWindowLongW(a->hwnd,GWL_STYLE)&WS_VSCROLL));
        CHECK(paint(a));gui_scroll(a,a->scrollMax);CHECK(paint(a) && a->scroll==a->scrollMax);return 0;
    }
    if(CASE("privacy")){
        CHECK(!a->prefs.noResults && !a->prefs.indexed && !a->prefs.autoHistory && control(a,ACK_RESULTS));
        gui_action(a,ACK_RESULTS);gui_action(a,NAV+7);gui_action(a,PREF_TAB+2);gui_action(a,SAVE_RESULTS);
        CHECK(settings_load(a) && a->prefs.noResults && a->prefs.privacySeen && !a->prefs.autoHistory);return 0;
    }
    return -1;
}

static int recovery_cases(App *a,Fixture *f,const wchar_t *name)
{
    CHECK(result_paths(f));
    wchar_t *dir=fixture_dir(f,f->root,L"恢复"),*sub=dir?fixture_dir(f,dir,L"inner"):NULL;
    CHECK(sub && fixture_file(f,dir,L"one.png",100) && fixture_file(f,sub,L"two.png",100) &&
          fixture_file(f,dir,L"notes.txt",19));
    int k=f->root[4]-L'A';
    Browser *b=a->browser;
    if(CASE("capture")){
        CHECK(SetWindowPos(a->hwnd,NULL,0,0,gui_scale(a,1160),gui_scale(a,810),SWP_NOZORDER|SWP_NOACTIVATE));
        gui_action(a,ACK_RESULTS);gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,SOLID_DARK);
        gui_action(a,NAV+1);CHECK(wait_recent(a) && !render(a,L"choose.bmp"));
        refine_owner=a->hwnd;save_scope=true;
        CHECK(SetTimer(a->hwnd,185,320,check_scope));gui_action(a,EX_SCOPE);
        CHECK(!save_scope && checked_scope);
        CHECK(sample_file(f,dir,L"城市夜景.png",12) && sample_file(f,dir,L"演示视频.mp4",22));
        b->scope=_wcsdup(dir+4);CHECK(ex_scan(a) && wait_recent(a) && a->resultBytes);
        save_filter=true;CHECK(SetTimer(a->hwnd,185,310,check_scope));gui_action(a,EX_FILTER);CHECK(!save_filter);
        gui_action(a,NAV+7);gui_action(a,PREF_TAB+2);CHECK(wait_recent(a) && !render(a,L"privacy.bmp"));
        a->focus=SAVE_RESULTS;SendMessageW(a->hwnd,WM_KEYDOWN,VK_F1,0);CHECK(!render(a,L"hint.bmp"));
        SendMessageW(a->hwnd,WM_MOUSELEAVE,0,0);gui_action(a,NAV);CHECK(wait_recent(a));
        ex_release(a);CHECK(ex_init(a));b=a->browser;recent_init(a);CHECK(wait_recent(a) && a->results[k].restored);
        gui_action(a,NAV+1);CHECK(wait_recent(a) && b->cache.restored && !render(a,L"restored.bmp"));
        rail_to(a,true);Sleep(260);rail_step(a);CHECK(!render(a,L"rail.bmp"));ShowWindow(a->hwnd,SW_HIDE);
        return 0;
    }
    if(CASE("clean") || CASE("restore-clean")){
        gui_action(a,NAV+4);CHECK(control(a,RC_TOOLS));gui_action(a,RC_TOOLS);CHECK(control(a,CU_UNIFIED) && a->cleanup->scope==CU_ALL);
        gui_action(a,CU_START);CHECK(wait_recent(a) && paint(a) && !a->resultError && a->cleanup->visible_count);
        CHECK(control(a,CU_STORAGE) && a->cleanup->result.count>=6 && a->hasResults);
        if(CASE("restore-clean"))CHECK(settings_save(a) && !child_run(a->settingsPath,L"recover-clean"));
        return 0;
    }
    bool verified=CASE("group") || CASE("verify-restart");
    if(CASE("direct") || CASE("overview") || CASE("conflict")){
        CHECK(control(a,SCAN+k));
        if(CASE("conflict")){
            CHECK(am_lock(a,false));gui_action(a,SCAN+k);
            CHECK(!a->job.thread && !a->dialog && a->banner==T_scanError);am_unlock(a);return 0;
        }
        /* Same dispatch path, restricted to the dedicated fixture rather than
           traversing an arbitrary user's entire volume in CTest. */
        CHECK(gui_direct(a,k,dir+4) && !a->dialog && !a->page && a->detail==-1 && control(a,CANCEL_SCAN));
        CHECK(wait_recent(a) && !a->page && a->detail==-1 && control(a,RC_MORE));gui_action(a,RC_MORE);
        CHECK(control(a,CARD_USAGE+k));
        CHECK(a->results[k].phase==DSVM_DONE && a->results[k].last.counts.logical==219 && !a->resultError);return 0;
    }
    gui_action(a,NAV+(verified?3:1));b->scope=_wcsdup(dir+4);CHECK(b->scope);
    if(CASE("save-failure")){
        wchar_t *dest=ds_join(f->root,L"results.db");CHECK(dest && CreateDirectoryW(dest,NULL));
        CHECK(ex_scan(a) && wait_recent(a) && a->resultError && a->banner==T_saveError && b->cache.data.count==3);
        CHECK(RemoveDirectoryW(dest));free(dest);
        return 0;
    }
    if(CASE("disabled"))a->prefs.noResults=true;
    CHECK(ex_scan(a));
    if(CASE("close-save")){
        CHECK(WaitForSingleObject(b->thread,5000)==WAIT_OBJECT_0 && ex_collect(a) && recent_busy(a));
        SendMessageW(a->hwnd,WM_CLOSE,0,0);
        if(a->dialog==D_EXIT)gui_action(a,CONFIRM);
        CHECK(wait_recent(a) && !IsWindow(a->hwnd) && !a->resultError && !child_run(a->settingsPath,L"recover-info"));return 0;
    }
    CHECK(wait_recent(a) && b->cache.data.count==3 && !a->resultError);
    if(CASE("disabled")){CHECK(!a->hasResults && !a->resultBytes);return 0;}
    CHECK(a->hasResults && a->resultBytes && settings_save(a));
    if(CASE("large")){
        gui_action(a,NAV+2);CHECK(wait_recent(a));gui_action(a,EX_LIMIT);CHECK(wait_recent(a) && b->pages[1].matchedBytes==219);
        gui_action(a,EX_KIND+2);CHECK(wait_recent(a) && b->pages[1].count==2 && b->pages[1].matchedBytes==200);
        gui_action(a,EX_LIMIT+1);CHECK(wait_recent(a) && !b->pages[1].count);return 0;
    }
    if(CASE("group")){
        Projection *p=b->pages+2;CHECK(p->matchedBytes==200 && p->redundantBytes==100 && p->count==1);
        gui_action(a,EX_KIND+1);CHECK(wait_recent(a) && !p->count);gui_action(a,EX_KIND+2);CHECK(wait_recent(a) && p->count==1);
        gui_action(a,EX_ROW);CHECK(wait_recent(a) && p->count==2);
        gui_action(a,EX_BACK);CHECK(wait_recent(a) && p->count==1);return 0;
    }
    if(CASE("stale") || CASE("back")){
        size_t child=0;while(child<b->pages[0].count && b->pages[0].rows[child].kind!=ROW_DIR)child++;
        CHECK(child<b->pages[0].count);gui_action(a,EX_ROW+(int)child);CHECK(wait_recent(a));
        gui_action(a,NAV+7);CHECK(wait_recent(a));
        if(CASE("stale"))ex_mark_stale(a);
        CHECK(trail_go(a,false) && wait_recent(a) && !a->scanGate);
        if(CASE("stale"))CHECK(a->page==7 && a->banner==T_deviceChanged);
        else CHECK(a->page==1 && b->pages[0].directFiles==1 && trail_go(a,true) && a->page==7);
        return 0;
    }
    if(CASE("isolated") || CASE("clear")){
        CHECK(GetFileAttributesW(a->history->database)==INVALID_FILE_ATTRIBUTES &&
              GetFileAttributesW(a->indexes->db)==INVALID_FILE_ATTRIBUTES && !a->history->lastSaved);
        if(CASE("clear")){
            hu_request(a,HW_SAVE);CHECK(wait_recent(a) && a->history->lastSaved>0);
            WIN32_FILE_ATTRIBUTE_DATA before,after;
            CHECK(GetFileAttributesExW(a->history->database,GetFileExInfoStandard,&before));
            recent_clear(a);CHECK(wait_recent(a) && !a->resultError && !a->hasResults);
            CHECK(GetFileAttributesExW(a->history->database,GetFileExInfoStandard,&after) &&
                  before.nFileSizeLow==after.nFileSizeLow && CompareFileTime(&before.ftLastWriteTime,&after.ftLastWriteTime)==0);
        }
        return 0;
    }
    if(CASE("identity")){
        /* Same drive letter and GUID, different directory object. */
        wchar_t *dest=ds_join(f->root,L"changed");CHECK(dest);
        CHECK(MoveFileW(dir,dest));bool fresh=CreateDirectoryW(dir,NULL)!=0;
        if(fresh){
            gui_action(a,NAV);CHECK(wait_recent(a));ex_release(a);CHECK(ex_init(a));recent_init(a);
            CHECK(wait_recent(a));RemoveDirectoryW(dir);
        }
        CHECK(MoveFileW(dest,dir));free(dest);
        CHECK(fresh && a->resultOffline && !a->browser->cache.data.count);return 0;
    }
    if(CASE("partial")){
        HANDLE lock=CreateFileW(sub,FILE_LIST_DIRECTORY,0,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        CHECK(lock!=INVALID_HANDLE_VALUE && ex_scan(a) && wait_recent(a));CloseHandle(lock);
        CHECK(b->cache.data.progress.phase==DSVM_INCOMPLETE && b->cache.data.count==2);
    }else if(CASE("cancel")){
        AcquireSRWLockExclusive(&b->lock);bool ok=ex_scan(a);ex_cancel(a);ReleaseSRWLockExclusive(&b->lock);
        CHECK(ok && wait_recent(a) && b->cache.data.progress.phase==DSVM_STOPPED);
    }else if(CASE("corrupt")){
        wchar_t *path=ds_join(f->root,L"results.db");sqlite3 *db=NULL;
        CHECK(path && !sqlite3_open16(path+4,&db) && !sqlite3_exec(db,"UPDATE blocks SET sum=0",NULL,NULL,NULL));
        sqlite3_close(db);free(path);recent_init(a);
        CHECK(wait_recent(a) && a->resultError && a->banner==T_saveError);return 0;
    }else if(CASE("crash")){
        CHECK(child_run(a->settingsPath,L"recover-crash")==86);
    }else if(CASE("replace")){
        uint64_t bytes=a->resultBytes;CHECK(ex_scan(a) && wait_recent(a) && !a->resultError);
        CHECK(a->resultBytes<=bytes+4096);
    }else if(CASE("restart")){
        CHECK(fixture_file(f,dir,L"after.txt",8)); /* Any automatic rescan would return four. */
    }else if(!CASE("verify-restart"))return 1;
    CHECK(!child_run(a->settingsPath,verified?L"recover-verified":L"recover-info"));return 0;
}
int refine_case(App *a,Fixture *f,const wchar_t *name)
{
    if(CASE("drive-ratios") || CASE("folder-ratio") || CASE("default-sort") || CASE("unknown") || CASE("stable-color") || CASE("capacity"))
        return model_cases(a,name);
    int status=ui_cases(a,name);if(status<0)status=recovery_cases(a,f,name);
    if(IsWindow(a->hwnd))CHECK(wait_recent(a));
    return status;
}
