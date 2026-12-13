#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif
#include "fixture.h"
#include "history_ui.h"
#include "../src/history/private.h"
#include <string.h>
static bool settle_history(App *a)
{
    ULONGLONG until=GetTickCount64()+12000;
    while(GetTickCount64()<until){
        MSG msg;while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE))if(msg.message!=WM_QUIT){TranslateMessage(&msg);DispatchMessageW(&msg);}
        if(!a->history->thread && !ex_busy(a) && !a->job.thread &&
           (!a->closing || !IsWindow(a->hwnd)))return true;
        Sleep(1);
    }return false;
}
static int replies[4],answers,index_answer;
static BOOL CALLBACK question(HWND h,LPARAM context)
{
    HWND owner=(HWND)context;wchar_t cls[32];GetClassNameW(h,cls,32);
    if(GetWindow(h,GW_OWNER)==owner && !wcscmp(cls,L"#32770") && GetDlgItem(h,IDYES) && index_answer<answers){
        if(PostMessageW(h,WM_COMMAND,replies[index_answer],0))index_answer++;
        return FALSE;}
    return TRUE;
}
static VOID CALLBACK answered(HWND h,UINT m,UINT_PTR id,DWORD tm)
{
    (void)m;(void)id;(void)tm;EnumThreadWindows(GetCurrentThreadId(),question,(LPARAM)h);
}
static bool act_prompt(App *a,int id,int first,int second)
{
    answers=second?2:1;index_answer=0;replies[0]=first;replies[1]=second;
    if(!SetTimer(a->hwnd,87,35,answered))return false;
    gui_action(a,id);KillTimer(a->hwnd,87);return index_answer==answers && settle_history(a);
}
static bool paint(App *a)
{
    HDC dc=GetDC(a->hwnd);if(!dc)return false;gui_paint(a,dc);ReleaseDC(a->hwnd,dc);return true;
}
static int exercise(App *a,Fixture *f,const wchar_t *mode)
{
    HUI *s=a->history;Browser *b=a->browser;wchar_t *scope=fixture_dir(f,f->root,L"observed");
    wchar_t *original=scope?fixture_file(f,scope,L"未删除.txt",12):NULL;CHECK(original && !a->prefs.autoHistory);
    gui_action(a,NAV+6);CHECK(settle_history(a)&&s->grid.rows==0 && !s->error.code);
    if(!wcscmp(mode,L"hist-error")){
        HANDLE bad=CreateFileW(s->database,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);CHECK(bad!=INVALID_HANDLE_VALUE);
        DWORD n;CHECK(WriteFile(bad,"corrupt",7,&n,NULL));CloseHandle(bad);hu_request(a,HW_LOAD);
        CHECK(settle_history(a) && s->error.code && GetFileAttributesW(original)!=INVALID_FILE_ATTRIBUTES);return 0;
    }
    gui_action(a,NAV+1);b->scope=_wcsdup(ex_path(scope));CHECK(ex_scan(a)&&settle_history(a) && !s->cutoff && !s->hidden);
    CHECK(act_prompt(a,HV_SAVE,IDNO,0)&&!s->cutoff&&!a->prefs.historyConsent);
    if(!wcscmp(mode,L"hist-consent-lock")){
        HANDLE held=CreateFileW(a->settingsPath,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        CHECK(held!=INVALID_HANDLE_VALUE);
        bool settled=act_prompt(a,HV_SAVE,IDYES,0);
        CHECK(CloseHandle(held));
        fprintf(stderr,"locked settings settled=%d replies=%d cutoff=%lld consent=%d error=%d banner=%d\n",
                settled,index_answer,(long long)s->cutoff,a->prefs.historyConsent,s->error.code,a->banner);
        CHECK(settled && !a->prefs.historyConsent && !s->thread && !s->cutoff && !s->lastSaved);
        CHECK(a->banner==T_saveError && *a->notice);
    }
    bool saved=act_prompt(a,HV_SAVE,IDYES,0);
    if(!saved || s->cutoff!=1 || s->error.code)
        fprintf(stderr,"save settled=%d answers=%d/%d cutoff=%lld error=%lu history_worker=%d scan_worker=%d hwnd=%d\n",
                saved,index_answer,answers,(long long)s->cutoff,(unsigned long)s->error.code,s->thread!=NULL,
                a->job.thread!=NULL,IsWindow(a->hwnd));
    CHECK(saved && s->cutoff==1 && !s->error.code);
    if(!wcscmp(mode,L"hist-consent-lock")){
        CHECK(a->banner!=T_saveError && a->prefs.historyConsent && s->lastSaved==1);
        return 0;
    }
    if(!wcscmp(mode,L"hist-writer-close")){
        /* Hold a second connection's write transaction across the early
           notification and close request. No sleeps decide the interleaving. */
        History *writer=NULL;HistError err={0};
        CHECK(!hist_open(s->database,true,NULL,&writer,&err));
        int lock=h_exec(writer,"BEGIN IMMEDIATE");
        if(lock){hist_close(writer);return 1;}
        gui_action(a,HV_SAVE);
        HANDLE pending=s->thread, cancel=s->cancel;
        SendMessageW(a->hwnd,WM_APP+43,0,0);
        bool held=pending && cancel && s->thread==pending && s->cancel==cancel &&
                  WaitForSingleObject(pending,0)==WAIT_TIMEOUT;
        SendMessageW(a->hwnd,WM_CLOSE,0,0);
        bool prompted=a->dialog==D_EXIT;
        if(prompted)gui_action(a,CONFIRM);
        bool closing=a->closing && IsWindow(a->hwnd) && s->thread==pending && s->cancel==cancel &&
                     cancel && WaitForSingleObject(cancel,0)==WAIT_OBJECT_0;
        /* Release the writer lock, but keep the connection (and its WAL
           sidecars) alive until the worker has exited and the HWND is gone. */
        int release=h_exec(writer,"ROLLBACK");
        bool settled=settle_history(a);
        hist_close(writer);
        CHECK(held && prompted && closing && !release && settled);
        fprintf(stderr,"post-close thread=%d cancel=%d window=%d enumeration=%d cutoff=%lld error=%d\n",
                s->thread!=NULL,s->cancel!=NULL,IsWindow(a->hwnd),a->enumeration.thread!=NULL,
                (long long)s->cutoff,s->error.code);
        CHECK(!s->thread && !s->cancel && !IsWindow(a->hwnd) && s->cutoff==1 && s->error.code==SQLITE_INTERRUPT);
        History *reader=NULL;
        CHECK(!hist_open(s->database,false,NULL,&reader,&err));
        Stmt *stmt=NULL;
        bool one=!h_prepare(reader,"SELECT count(*) FROM snapshots",&stmt) && sqlite3_step(stmt)==SQLITE_ROW &&
                 sqlite3_column_int(stmt,0)==1;
        sqlite3_finalize(stmt);
        int integrity=hist_integrity(reader,&err);
        hist_close(reader);
        fprintf(stderr,"writer blocked; early notification retained; closing=%d cancelled=%d rows_one=%d integrity=%d\n",
                closing,s->error.code,one,integrity);
        CHECK(one && !integrity);
        return 0;
    }
    if(!wcscmp(mode,L"hist-handoff")){
        gui_action(a,HV_SAVE);
        HANDLE worker=s->thread, cancel=s->cancel;
        CHECK(worker && cancel);
        s->modal=true;
        DWORD waited=WaitForSingleObject(worker,12000);
        SendMessageW(a->hwnd,WM_APP+43,0,0);
        bool retained=s->thread==worker && s->cancel==cancel && s->cutoff==1;
        s->modal=false;
        CHECK(waited==WAIT_OBJECT_0 && retained && hu_collect(a) && s->cutoff==2 && !s->error.code);
        CHECK(settle_history(a) && !s->thread && !s->cancel && s->cutoff==2);
        SendMessageW(a->hwnd,WM_APP+43,0,0);
        CHECK(!s->thread && !s->cancel && s->cutoff==2 && !s->error.code);
        return 0;
    }
    if(!wcscmp(mode,L"hist-query-close")){
        gui_action(a,NAV+6);CHECK(settle_history(a));
        hu_request(a,HW_LOAD);CHECK(s->thread);
        gui_action(a,NAV+7);hu_cancel(a);
        SendMessageW(a->hwnd,WM_CLOSE,0,0);
        if(a->dialog==D_EXIT)gui_action(a,CONFIRM);
        CHECK(settle_history(a)&&a->closing);
        return 0;
    }
    if(!wcscmp(mode,L"hist-close")){
        gui_action(a,HV_SAVE);CHECK(s->thread);
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT);gui_action(a,CONFIRM);CHECK(settle_history(a)&&a->closing);return 0;
    }
    gui_action(a,NAV+7);CHECK(settle_history(a));
    CHECK(act_prompt(a,HV_AUTO,IDYES,0)&&a->prefs.autoHistory && settings_load(a) && a->prefs.autoHistory);
    CHECK(fixture_file(f,scope,L"new data",36));gui_action(a,NAV+1);CHECK(ex_scan(a)&&settle_history(a)&&s->cutoff==2);
    gui_action(a,NAV+6);gui_action(a,NAV+7);gui_action(a,LANG+1);gui_action(a,THEME+2);gui_action(a,NAV+6);
    CHECK(settle_history(a) && s->grid.rows==2 && paint(a));
    if(!wcscmp(mode,L"hist-delete")){
        gui_action(a,HV_ROWS);CHECK(s->count==1);CHECK(act_prompt(a,HV_DELETE,IDYES,IDNO)&&s->grid.rows==2);
        CHECK(act_prompt(a,HV_DELETE,IDYES,IDYES)&&s->grid.rows==1 && GetFileAttributesW(original)!=INVALID_FILE_ATTRIBUTES);
        CHECK(act_prompt(a,HV_CLEAR,IDYES,IDNO)&&s->grid.rows==1);
        CHECK(act_prompt(a,HV_CLEAR,IDYES,IDYES)&&!s->grid.rows&&!s->error.code && GetFileAttributesW(original)!=INVALID_FILE_ATTRIBUTES);return 0;
    }
    gui_action(a,HV_ROWS);gui_action(a,HV_ROWS+1);gui_action(a,HV_CMP);
    CHECK(settle_history(a)&&a->page==5 && s->view==H_SUMMARY && s->grid.rows==1 && !_wcsicmp(s->grid.cells[1],L"1"));
    gui_action(a,HV_RANK);CHECK(settle_history(a)&&s->grid.rows==1);gui_action(a,HV_ROWS);gui_action(a,HV_DRILL);
    CHECK(settle_history(a)&&s->view==H_EVENTS && s->grid.rows==1 && !wcscmp(s->grid.cells[0],L"added"));
    gui_action(a,HV_GRAPH);CHECK(settle_history(a)&&s->grid.rows==2&&paint(a));
    UINT dpi[]={96,120,144,168,192};for(int i=0;i<5;i++){a->dpi=dpi[i];CHECK(paint(a));}
    /* A real exclusive directory handle makes the second traversal incomplete. */
    wchar_t *blocked=fixture_dir(f,scope,L"protected");CHECK(blocked && fixture_file(f,blocked,L"record",8));
    gui_action(a,NAV+1);CHECK(ex_scan(a) && settle_history(a) && s->cutoff==3);
    HANDLE lock=CreateFileW(blocked,FILE_LIST_DIRECTORY,0,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
    CHECK(lock!=INVALID_HANDLE_VALUE);
    bool scanned=ex_scan(a) && settle_history(a);CloseHandle(lock);
    CHECK(scanned && s->cutoff==3 && !hist_complete(&b->cache.data));
    CHECK(act_prompt(a,HV_SAVE,IDYES,0) && s->cutoff==4);
    s->a=3;s->b=4;s->view=H_SUMMARY;gui_action(a,NAV+5);
    CHECK(settle_history(a) && s->grid.rows==1 && !wcscmp(s->grid.cells[0],L"0") && !s->grid.cells[2]);
    gui_action(a,NAV+1);CHECK(settle_history(a));free(b->scope);b->scope=_wcsdup(ex_path(blocked));
    CHECK(b->scope && ex_scan(a) && settle_history(a) && s->cutoff==5);
    s->a=3;s->b=5;gui_action(a,NAV+5);CHECK(settle_history(a) && s->error.code && paint(a));
    gui_action(a,HV_GRAPH);CHECK(settle_history(a) && !s->error.code && paint(a));
    s->a=5;hu_request(a,HW_LOAD);CHECK(settle_history(a) && s->grid.rows==1 && paint(a));
    gui_action(a,NAV+7);CHECK(settle_history(a));gui_action(a,HV_INTEGRITY);CHECK(settle_history(a)&&s->lastOp==HW_CHECK&&!s->error.code);
    return 0;
}
int history_gui_case(App *a,Fixture *f,const wchar_t *mode)
{
#if defined(_MSC_VER) && defined(_DEBUG)
    CHECK(_CrtCheckMemory());
#endif
    int result=exercise(a,f,mode);
    hu_cancel(a);
    CHECK(settle_history(a));
#if defined(_MSC_VER) && defined(_DEBUG)
    CHECK(_CrtCheckMemory());
    fprintf(stderr,"MSVC Debug CRT heap check before/after history case passed\n");
#endif
    /* These paths are reserved solely within fixture_begin's new private root. */
    const wchar_t *suffix[]={L"",L"-wal",L"-shm",L"-journal"};
    for(int i=0;i<4;i++){wchar_t path[32768];if(swprintf(path,32768,L"%ls%ls",a->history->database,suffix[i])<0)return 1;
        if(wcsncmp(path,f->root,wcslen(f->root))||path[wcslen(f->root)]!=L'\\')return 1;
        DWORD attr=GetFileAttributesW(path);if(attr!=INVALID_FILE_ATTRIBUTES && (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)||!DeleteFileW(path)))return 1;}
    return result;
}
