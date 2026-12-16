#include "fixture.h"
#include "gui.h"
#include <objbase.h>
#include <dlgs.h>
#include <commdlg.h>
#include <commctrl.h>
#include <aclapi.h>
#include <string.h>

static bool settle(App *a,bool scan)
{
    ULONGLONG limit=GetTickCount64()+12000;
    while ((scan?a->job.thread:a->enumeration.thread) && GetTickCount64()<limit) {
        MSG msg;
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            if (msg.message!=WM_QUIT) {TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        Sleep(2);
    }
    return !(scan?a->job.thread:a->enumeration.thread);
}
static bool layout(App *a)
{
    HDC dc=GetDC(a->hwnd);if (!dc) return false;
    gui_paint(a,dc);ReleaseDC(a->hwnd,dc);return true;
}
static bool click(App *a,int id)
{
    if (!layout(a)) return false;
    for (size_t i=0;i<a->hitCount;i++) if (a->hits[i].id==id && a->hits[i].enabled) {
        RECT r=a->hits[i].rect;
        if(r.bottom>gui_scale(a,a->height-23)||r.top<0){
            if(a->hub.drawer)a->hub.drawerScroll=a->hub.drawerMax;
            else gui_scroll(a,a->scroll+MulDiv(r.top,96,(int)a->dpi)-80);
            if(!layout(a)||i>=a->hitCount||a->hits[i].id!=id)return false;
            r=a->hits[i].rect;
        }
        LPARAM pos=MAKELPARAM((r.left+r.right)/2,(r.top+r.bottom)/2);
        SendMessageW(a->hwnd,WM_LBUTTONDOWN,MK_LBUTTON,pos);SendMessageW(a->hwnd,WM_LBUTTONUP,0,pos);return true;
    }
    return false;
}
static int desktop(App *a)
{
    CHECK(!a->job.thread && a->detail==-1 && a->page==0);
    int count=0;
    for (int i=0;i<26;i++) if (a->present[i]) {
        count++;CHECK((a->volumes[i].type!=DRIVE_REMOTE||!a->volumes[i].accessible) && !a->results[i].scope);
    }
    CHECK(count>0 && click(a,RC_QUICK) && click(a,RC_ADVANCED) && a->page==7);
    CHECK(click(a,THEME+2) && a->theme.dark);
    CHECK(click(a,LANG+1) && !wcscmp(tr(a,T_settings),L"设置"));
    CHECK(click(a,LANG+2) && !wcscmp(tr(a,T_settings),L"Settings"));
    CHECK(click(a,THEME+1) && !a->theme.dark);
    CHECK(click(a,THEME) && a->prefs.theme==0);
    SendMessageW(a->hwnd,WM_SETTINGCHANGE,0,(LPARAM)L"ImmersiveColorSet");
    SendMessageW(a->hwnd,WM_DWMCOLORIZATIONCOLORCHANGED,0,0);
    CHECK(SUCCEEDED(a->theme.corner) && SUCCEEDED(a->theme.title));
    printf("volumes=%d DWM backdrop=%08lx query=%08lx type=%d extend=%08lx dark=%08lx round=%08lx dpi=%u\n",
        count,(unsigned long)a->theme.backdrop,(unsigned long)a->theme.queried,a->theme.actual,
        (unsigned long)a->theme.frame,(unsigned long)a->theme.title,(unsigned long)a->theme.corner,a->dpi);
    CHECK(SUCCEEDED(a->theme.backdrop) && SUCCEEDED(a->theme.queried) && a->theme.actual==(a->theme.mica?4:1));
    CHECK(!theme_material(a,false) && a->theme.actual==1);
    theme_apply(a);
    CHECK(click(a,UNITS) && !a->prefs.binary);
    CHECK(click(a,PREF_TAB+2) && click(a,WELCOME) && !a->prefs.welcome);
    CHECK(click(a,PREF_TAB));
    CHECK(click(a,REMEMBER+1) && a->prefs.remember);
    for (int i=1;i<=6;i++) {if(i>=5)CHECK(click(a,NAV));CHECK(click(a,NAV+i));CHECK(a->page==i && !a->job.thread);}
    CHECK(click(a,NAV) && layout(a));SendMessageW(a->hwnd,WM_KEYDOWN,VK_TAB,0);
    CHECK(a->focus!=-1);
    CHECK(settings_load(a) && a->prefs.language==2 && !a->prefs.binary && !a->prefs.welcome);
    return 0;
}
/* The hidden test simulates up to 192 DPI even on small hosted desktops.
   Let it request the full 780 x 640 DIP rectangle beyond the monitor edge.
   Keep the real window procedure, logical-width assertions and hit tests. */
static LRESULT CALLBACK dpi_test_bounds(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,
                                       UINT_PTR id,DWORD_PTR data)
{
    (void)id;(void)data;
    LRESULT result=DefSubclassProc(hwnd,msg,wp,lp);
    if(msg==WM_GETMINMAXINFO){
        MINMAXINFO *limits=(MINMAXINFO *)lp;
        if(limits->ptMaxTrackSize.x<1560)limits->ptMaxTrackSize.x=1560;
        if(limits->ptMaxTrackSize.y<1280)limits->ptMaxTrackSize.y=1280;
    }
    return result;
}
static int dpi_layout(App *a)
{
    UINT dpis[]={96,120,144,168,192};RECT start;
    CHECK(GetWindowRect(a->hwnd,&start));
    CHECK(SetWindowSubclass(a->hwnd,dpi_test_bounds,1,0));
    printf("display=%dx%d\n",GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN));
    for (unsigned i=0;i<5;i++) {
        RECT at={start.left,start.top,start.left+MulDiv(780,dpis[i],96),start.top+MulDiv(640,dpis[i],96)};
        SendMessageW(a->hwnd,0x02e0,MAKEWPARAM(dpis[i],dpis[i]),(LPARAM)&at);
        CHECK(a->dpi==dpis[i] && layout(a));
        printf("test dpi=%u width=%d scrollMax=%d\n",a->dpi,a->width,a->scrollMax);
        CHECK(a->width>600 && a->scrollMax>=0);
        CHECK(click(a,RC_QUICK) && click(a,RC_ADVANCED) && a->page==7 && click(a,LANG+2) && click(a,NAV));
        for (size_t j=0;j<a->hitCount;j++) CHECK(a->hits[j].rect.right>a->hits[j].rect.left);
    }
    CHECK(RemoveWindowSubclass(a->hwnd,dpi_test_bounds,1));
    ShowWindow(a->hwnd,SW_MAXIMIZE);CHECK(IsZoomed(a->hwnd));
    ShowWindow(a->hwnd,SW_RESTORE);CHECK(!IsZoomed(a->hwnd));
    return 0;
}
static BOOL CALLBACK color_dialog(HWND hwnd,LPARAM ptr)
{
    App *a=(App *)ptr;wchar_t cls[64];GetClassNameW(hwnd,cls,64);
    if (GetWindow(hwnd,GW_OWNER)!=a->hwnd || wcscmp(cls,L"#32770")) return TRUE;
    if (!GetDlgItem(hwnd,706)) {PostMessageW(hwnd,WM_COMMAND,IDCANCEL,0);return FALSE;}
    SetDlgItemInt(hwnd,706,27,FALSE);SetDlgItemInt(hwnd,707,122,FALSE);SetDlgItemInt(hwnd,708,212,FALSE);
    PostMessageW(hwnd,WM_COMMAND,IDOK,0);return FALSE;
}
static VOID CALLBACK choose(HWND hwnd,UINT msg,UINT_PTR id,DWORD tick)
{
    (void)msg;(void)tick;App *a=(App *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
    if (!EnumThreadWindows(GetCurrentThreadId(),color_dialog,(LPARAM)a)) KillTimer(hwnd,id);
}
static int accent_test(App *a)
{
    CHECK(click(a,RC_QUICK) && click(a,RC_ADVANCED) && a->page==7);CHECK(SetTimer(a->hwnd,9,80,choose));
    CHECK(click(a,ACCENT+1));KillTimer(a->hwnd,9);
    CHECK(a->prefs.custom && a->prefs.accent==RGB(27,122,212) && a->theme.accent==a->prefs.accent);
    CHECK(click(a,ACCENT) && !a->prefs.custom);
    return 0;
}
static int scan_case(App *a,Fixture *f,const wchar_t *mode)
{
    int k=f->root[4]-L'A';
    wchar_t *scope=fixture_dir(f,f->root,L"検証_中文");
    CHECK(scope && k>=0 && k<26 && a->present[k]);
    wchar_t *first=fixture_file(f,scope,L"模型.GGUF",13);
    CHECK(first && fixture_file(f,scope,L"image.png",7));
    bool partial=!wcscmp(mode,L"partial"),failure=!wcscmp(mode,L"failure"),
        cancel=!wcscmp(mode,L"cancel"),closing=!wcscmp(mode,L"close");
    if (cancel || closing) for (int i=0;i<94;i++) {
        wchar_t leaf[32];swprintf(leaf,32,L"leaf-%d",i);CHECK(fixture_file(f,scope,leaf,8));
    }
    HANDLE busy=INVALID_HANDLE_VALUE;
    if (partial) {
        wchar_t *child=fixture_dir(f,scope,L"locked-child");CHECK(child);
        busy=CreateFileW(child,FILE_LIST_DIRECTORY,0,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
        CHECK(busy!=INVALID_HANDLE_VALUE);
    }
    wchar_t *missing=failure?ds_join(scope,L"does-not-exist"):NULL;
    const wchar_t *target=(failure?missing:scope)+4;
    CHECK(gui_prompt(a,k,target) && !a->job.thread && a->dialog==D_SCAN);
    gui_action(a,DISMISS_DIALOG);CHECK(!a->job.thread && !a->dialog);
    CHECK(gui_prompt(a,k,target));gui_action(a,CONFIRM);
    CHECK(a->job.thread && a->page==0 && a->detail==k && !gui_prompt(a,k,target));
    if (closing) {
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT && IsWindow(a->hwnd));
        gui_action(a,CONFIRM);CHECK(a->closing);
    } else if (cancel) {
        gui_action(a,NAV+7);CHECK(a->page==7);job_cancel(a);gui_action(a,NAV);
    }
    CHECK(settle(a,true));
    if (busy!=INVALID_HANDLE_VALUE) CloseHandle(busy);
    Summary *s=&a->results[k];CHECK(s->scope && !_wcsicmp(s->scope,target));
    if (closing) {CHECK(!IsWindow(a->hwnd) && s->phase==DSVM_STOPPED);}
    else if (cancel) CHECK(s->phase==DSVM_STOPPED);
    else if (failure) CHECK(s->phase==DSVM_ERROR && s->last.code);
    else if (partial) CHECK(s->phase==DSVM_INCOMPLETE && s->last.counts.errors && s->last.code==ERROR_SHARING_VIOLATION);
    else {
        CHECK(s->phase==DSVM_DONE && s->last.counts.files==2 && s->last.counts.directories==1 && s->last.counts.logical==20);
        CHECK(s->last.counts.allocation_known==2 && s->unknown==0 && s->usages && s->formats);
        uint64_t u=0,fmt=0;for (size_t i=0;i<s->usages;i++) u+=s->usage[i].logical;
        for (size_t i=0;i<s->formats;i++) fmt+=s->format[i].logical;
        CHECK(u==20 && fmt==20 && click(a,FORMAT_VIEW) && a->view==1 && click(a,BACK));
    }
    free(missing);return 0;
}
static DWORD WINAPI exited_worker(void *unused) {(void)unused;return ERROR_READ_FAULT;}
static int worker_exit(App *a,int k)
{
    ScanJob *j=&a->job;j->slot=k;memcpy(j->guid,a->volumes[k].guid,sizeof(j->guid));
    j->result.scope=_wcsdup(a->volumes[k].root);j->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
    j->thread=CreateThread(NULL,0,exited_worker,NULL,0,NULL);
    CHECK(j->cancel && j->thread && settle(a,true) && a->results[k].phase==DSVM_ERROR && a->results[k].last.code==ERROR_READ_FAULT);
    return 0;
}
static int single_volume(App *a,int slot)
{
    CHECK(a->present[slot]);
    for (int i=0;i<26;i++) if (i!=slot) a->present[i]=false;
    CHECK(layout(a));int scans=0;
    for (size_t i=0;i<a->hitCount;i++) if (a->hits[i].id>=SCAN && a->hits[i].id<SCAN+26) scans++;
    CHECK(scans==1 && gui_prompt(a,slot,a->volumes[slot].root) && !a->job.thread && a->dialog==D_SCAN);
    wchar_t path[16];CHECK(GetWindowTextW(a->scopeEdit,path,16) && !wcscmp(path,a->volumes[slot].root));
    gui_action(a,DISMISS_DIALOG);CHECK(!a->job.thread && !a->scopeEdit);
    return 0;
}
static int accessibility(App *a)
{
    CHECK(!theme_palette(a,true,true) && a->theme.contrast && a->theme.actual==1);
    CHECK(a->theme.ink==GetSysColor(COLOR_WINDOWTEXT) && a->theme.surface==GetSysColor(COLOR_WINDOW));
    CHECK(layout(a));DWORD before=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for (int i=0;i<16;i++) {CHECK(layout(a));SendMessageW(a->hwnd,WM_KEYDOWN,VK_TAB,0);}
    GdiFlush();DWORD after=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    CHECK(a->focus!=-1 && before && before==after);
    theme_apply(a);return 0;
}
static int permission_case(App *a,Fixture *f,int k)
{
    wchar_t *dir=fixture_dir(f,f->root,L"scope"),*denied=dir?fixture_dir(f,dir,L"private"):NULL;
    CHECK(denied && fixture_file(f,denied,L"hidden",1) && fixture_file(f,dir,L"visible",5));
    HANDLE h=CreateFileW(denied,READ_CONTROL|WRITE_DAC,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);CHECK(h!=INVALID_HANDLE_VALUE);
    PACL old=NULL;PSECURITY_DESCRIPTOR sd=NULL;ACL empty;
    DWORD e=GetSecurityInfo(h,SE_FILE_OBJECT,DACL_SECURITY_INFORMATION,NULL,NULL,&old,NULL,&sd);
    SECURITY_DESCRIPTOR_CONTROL control=0;DWORD revision=0;
    if (!e && (!GetSecurityDescriptorControl(sd,&control,&revision) || !InitializeAcl(&empty,sizeof(empty),ACL_REVISION))) e=GetLastError();
    if (!e) e=SetSecurityInfo(h,SE_FILE_OBJECT,DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,NULL,NULL,&empty,NULL);
    bool done=false;
    if (!e) {
        if (gui_prompt(a,k,dir+4)) {gui_action(a,CONFIRM);done=settle(a,true);}
        DWORD protection=(control&SE_DACL_PROTECTED)?PROTECTED_DACL_SECURITY_INFORMATION:UNPROTECTED_DACL_SECURITY_INFORMATION;
        e=SetSecurityInfo(h,SE_FILE_OBJECT,DACL_SECURITY_INFORMATION|protection,NULL,NULL,old,NULL);
    }
    if (sd) LocalFree(sd);
    CloseHandle(h);
    Summary *s=&a->results[k];
    CHECK(!e && done && s->phase==DSVM_INCOMPLETE && s->last.code==ERROR_ACCESS_DENIED &&
        s->last.counts.skipped_dirs==1 && s->last.counts.logical==5);
    return 0;
}
int visual_case(App *,Fixture *,const wchar_t *);
int recovery_child(const wchar_t *,const wchar_t *);
int final_case(App *,Fixture *,const wchar_t *);
int refine_case(App *,Fixture *,const wchar_t *);
int quality_case(App *,Fixture *,const wchar_t *);
int product_case(App *,Fixture *,const wchar_t *);
int index_gui_case(App *,Fixture *,const wchar_t *);
int automation_case(App *,Fixture *,const wchar_t *);
int explorer_case(App *,Fixture *,const wchar_t *);
int explorer_clipboard(void);
int cleanup_gui_case(App *,Fixture *,const wchar_t *);
int history_gui_case(App *,Fixture *,const wchar_t *);
int explorer_cross(const wchar_t *,const wchar_t *);
int wmain(int argc,wchar_t **argv)
{
    if(argc==3 && !wcsncmp(argv[1],L"recover-",8))return recovery_child(argv[2],argv[1]);
    if(argc==2 && !wcscmp(argv[1],L"p2-clipboard"))return explorer_clipboard();
    if(argc==4 && !wcscmp(argv[1],L"p2-cross")) return explorer_cross(argv[2],argv[3]);
    if (argc!=2 || FAILED(CoInitializeEx(NULL,COINIT_APARTMENTTHREADED))) return 1;
    Fixture f={0};CHECK(fixture_begin(&f));
    wchar_t *config=fixture_file(&f,f.root,L"settings.ini",1);CHECK(config);
    bool fresh=!wcscmp(argv[1],L"product-first");
    if(fresh)CHECK(DeleteFileW(config)); /* the one-byte test fixture created above */
    App *a=calloc(1,sizeof(*a));CHECK(a && gui_create(a,GetModuleHandleW(NULL),config));
    CHECK((fresh || a->banner==T_recovered) && a->prefs.binary && settle(a,false));
    a->banner=-1;
    /* Legacy fixture manifests own only the older sidecars. Results tests
       use the shipping defaults and explicitly own their local database. */
    if(wcsncmp(argv[1],L"refine-",7))a->prefs.noResults=true;
    int status;
    if (!wcsncmp(argv[1],L"refine-",7)) status=refine_case(a,&f,argv[1]+7);
    else if (!wcsncmp(argv[1],L"final-",6)) status=final_case(a,&f,argv[1]+6);
    else if (!wcsncmp(argv[1],L"visual-",7)) status=visual_case(a,&f,argv[1]+7);
    else if (!wcsncmp(argv[1],L"quality-",8)) status=quality_case(a,&f,argv[1]+8);
    else if (!wcsncmp(argv[1],L"product-",8)) status=product_case(a,&f,argv[1]+8);
    else if (!wcscmp(argv[1],L"desktop")) status=desktop(a);
    else if (!wcscmp(argv[1],L"dpi")) status=dpi_layout(a);
    else if (!wcscmp(argv[1],L"accent")) status=accent_test(a);
    else if (!wcscmp(argv[1],L"single")) status=single_volume(a,f.root[4]-L'A');
    else if (!wcscmp(argv[1],L"accessibility")) status=accessibility(a);
    else if (!wcscmp(argv[1],L"denied")) status=permission_case(a,&f,f.root[4]-L'A');
    else if (!wcscmp(argv[1],L"worker-exit")) status=worker_exit(a,f.root[4]-L'A');
    else if (!wcsncmp(argv[1],L"index-",6)) status=index_gui_case(a,&f,argv[1]+6);
    else if (!wcsncmp(argv[1],L"auto-",5)) status=automation_case(a,&f,argv[1]+5);
    else if (!wcsncmp(argv[1],L"p2-",3)) status=explorer_case(a,&f,argv[1]);
    else if (!wcsncmp(argv[1],L"cleanup-",8)) status=cleanup_gui_case(a,&f,argv[1]);
    else if (!wcsncmp(argv[1],L"hist-",5)) status=history_gui_case(a,&f,argv[1]);
    else status=scan_case(a,&f,argv[1]);
    if (IsWindow(a->hwnd)) {job_cancel(a);settle(a,true);SendMessageW(a->hwnd,WM_CLOSE,0,0);}
    task_release(a);free(a->pending);free(a);CoUninitialize();
    return fixture_end(&f)?status:1;
}
