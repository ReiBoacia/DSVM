#define COBJMACROS
#include "automation_ui.h"
#include <shlobj.h>
#include <shellapi.h>
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)

static NOTIFYICONDATAW icon(App *a)
{
    NOTIFYICONDATAW d={0};d.cbSize=sizeof(d);d.hWnd=a->hwnd;d.uID=1;
    d.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;d.uCallbackMessage=AM_CALLBACK;
    d.hIcon=LoadIconW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(101));
    gui_copy(d.szTip,gui_product_title(a),ARRAYSIZE(d.szTip));return d;
}
void am_tray(App *a,bool stop)
{
    Automation *u=a->automation;AuModel *m=&u->model;
    bool needed=m->h.options!=0;
    for(unsigned i=0;i<m->h.count;i++)if(m->tasks[i].spec.flags&(AU_EXCEPTION|AU_SUCCESS))needed=true;
    for(unsigned i=0;i<m->h.disks;i++)
        if((m->volumes[i].flags&(AU_MONITOR|AU_ALERT))==(AU_MONITOR|AU_ALERT))needed=true;
    if(u->failed || !u->owner || stop)needed=false;
    NOTIFYICONDATAW d=icon(a);
    if(u->tray && !needed){Shell_NotifyIconW(NIM_DELETE,&d);u->tray=false;}
    if(!u->tray && needed){
        u->tray=Shell_NotifyIconW(NIM_ADD,&d)!=0;
        if(!u->tray){
            a->banner=T_recovered;
            gui_copy(a->notice,W("托盘不可用，窗口将保持可见","Tray unavailable. The window will stay visible."),1024);
            if(u->hidden)am_shell(a,WM_LBUTTONDBLCLK);
        }
    }
}
bool am_hide(App *a,unsigned option)
{
    Automation *u=a->automation;
    if(!u || u->quit || u->failed || !u->tray || u->modal || a->closing ||
       !(u->model.h.options&option))return false;
    u->hidden=true;ShowWindow(a->hwnd,SW_HIDE);return true;
}
unsigned am_notify(App *a,const wchar_t *message,bool warning)
{
    Automation *u=a->automation;
    QUERY_USER_NOTIFICATION_STATE state;
    if(SUCCEEDED(SHQueryUserNotificationState(&state)) && state!=QUNS_ACCEPTS_NOTIFICATIONS)return AU_BLOCKED;
    ULONGLONG now=GetTickCount64();
    if(u->notify && now-u->notify<10000)return AU_BLOCKED;
    if(!u->tray)return AU_UNCONFIRMED;
    NOTIFYICONDATAW d=icon(a);
    d.uFlags=NIF_INFO;d.dwInfoFlags=warning?NIIF_WARNING:NIIF_INFO;
    gui_copy(d.szInfoTitle,gui_product_title(a),ARRAYSIZE(d.szInfoTitle));
    gui_copy(d.szInfo,message,ARRAYSIZE(d.szInfo));
    if(!Shell_NotifyIconW(NIM_MODIFY,&d))return AU_UNCONFIRMED;
    u->notify=now;return AU_SUBMITTED;
}
static void restore(App *a)
{
    a->automation->hidden=false;
    ShowWindow(a->hwnd,IsIconic(a->hwnd)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(a->hwnd);
}
void am_shell(App *a,LPARAM event)
{
    Automation *u=a->automation;
    if(!u || a->closing || u->modal)return;
    if(event==WM_LBUTTONDBLCLK || event==NIN_BALLOONUSERCLICK || event==NIN_SELECT){
        restore(a);return;
    }
    if(event!=WM_RBUTTONUP && event!=WM_CONTEXTMENU)return;
    HMENU menu=CreatePopupMenu();if(!menu)return;
    AppendMenuW(menu,MF_OWNERDRAW,AM_SHOW,W("打开 DSVM","Open DSVM"));
    AppendMenuW(menu,MF_OWNERDRAW,AM_STATUS,W("当前任务","Current activity"));
    AppendMenuW(menu,MF_OWNERDRAW,AM_DISKS,W("容量预警","Capacity alerts"));
    AppendMenuW(menu,MF_OWNERDRAW,AM_OPEN,W("管理任务","Manage tasks"));
    AppendMenuW(menu,MF_OWNERDRAW,AM_PAUSE,u->paused?W("恢复计划","Resume schedules"):W("暂时停用自动任务","Pause schedules"));
    AppendMenuW(menu,MF_SEPARATOR,0,NULL);
    AppendMenuW(menu,MF_OWNERDRAW,AM_QUIT,W("退出 DSVM","Exit DSVM"));
    SetMenuDefaultItem(menu,AM_SHOW,FALSE);
    POINT p;GetCursorPos(&p);SetForegroundWindow(a->hwnd);
    int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,a->hwnd,NULL);
    DestroyMenu(menu);PostMessageW(a->hwnd,WM_NULL,0,0);
    if(!id)return;
    if(id==AM_PAUSE){am_action(a,id);return;}
    restore(a);
    if(id==AM_QUIT){
        if(a->dialog)gui_action(a,DISMISS_DIALOG);
        u->quit=true;SendMessageW(a->hwnd,WM_CLOSE,0,0);return;
    }
    if(id!=AM_SHOW && !a->dialog)am_action(a,id);
}

/* 0 absent, 1 matches, 2 moved, -1 unowned or unavailable.
   Only touch links carrying our description, never resolve a missing target. */
static const wchar_t owner[]=L"Disk Space Visualization & Management (DSVM) • 磁盘空间可视化管理工具 • current user • v1";
static const wchar_t old_owner[]=L"DSVM • current user • v1";
static bool link_matches(IShellLinkW *link,const wchar_t *exe)
{
    wchar_t *raw=calloc(32768,sizeof(*raw));
    if(!raw)return false;
    bool match=IShellLinkW_GetPath(link,raw,32768,NULL,SLGP_RAWPATH)==S_OK && !_wcsicmp(raw,exe);
    free(raw);
    if(match)return true;
    if(wcslen(exe)<MAX_PATH)return false;
    PIDLIST_ABSOLUTE pidl=NULL;PWSTR path=NULL;
    bool ok=SUCCEEDED(IShellLinkW_GetIDList(link,&pidl)) && pidl &&
        SUCCEEDED(SHGetNameFromIDList(pidl,SIGDN_FILESYSPATH,&path)) && path && !_wcsicmp(path,exe);
    CoTaskMemFree(path);CoTaskMemFree(pidl);return ok;
}
static bool set_target(IShellLinkW *link,const wchar_t *exe)
{
    if(wcslen(exe)<MAX_PATH)return SUCCEEDED(IShellLinkW_SetPath(link,exe));
    PIDLIST_ABSOLUTE pidl=NULL;
    bool ok=SUCCEEDED(SHParseDisplayName(exe,NULL,&pidl,0,NULL)) && pidl &&
        SUCCEEDED(IShellLinkW_SetIDList(link,pidl));
    CoTaskMemFree(pidl);return ok;
}
static int inspect_link(IShellLinkW *link,IPersistFile *file,const wchar_t *path,const wchar_t *exe)
{
    DWORD attr=GetFileAttributesW(path);
    if(attr==INVALID_FILE_ATTRIBUTES)return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
    if(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))return -1;
    wchar_t desc[128],args[128];
    if(FAILED(IPersistFile_Load(file,path,STGM_READ)) ||
       FAILED(IShellLinkW_GetDescription(link,desc,128)) || (wcscmp(desc,owner)&&wcscmp(desc,old_owner)) ||
       FAILED(IShellLinkW_GetArguments(link,args,128)) || *args)return -1;
    return link_matches(link,exe)?1:2;
}
int am_link(const wchar_t *path,const wchar_t *exe,int action)
{
    wchar_t *shortName=NULL,*tmp=NULL;
    if(wcslen(exe)>=MAX_PATH){
        shortName=calloc(32768,sizeof(*shortName));if(!shortName)return -1;
        DWORD count=GetShortPathNameW(exe,shortName,32768);
        if(count && count<MAX_PATH)exe=shortName;
    }
    IShellLinkW *link=NULL;IPersistFile *file=NULL;
    int state=-1;
    if(FAILED(CoCreateInstance(&CLSID_ShellLink,NULL,CLSCTX_INPROC_SERVER,&IID_IShellLinkW,(void **)&link)))goto done;
    if(FAILED(IShellLinkW_QueryInterface(link,&IID_IPersistFile,(void **)&file)))goto done;
    state=inspect_link(link,file,path,exe);
    if(state<0 || !action)goto done;
    if(action<0){
        if(state)state=DeleteFileW(path)?0:-1;
    }else if(state!=1){
        tmp=calloc(32768,sizeof(*tmp));
        bool replace=state==2;state=-1;
        if(!tmp || swprintf(tmp,32768,L"%ls.%lu.%llu.tmp",path,GetCurrentProcessId(),GetTickCount64())<0 ||
           GetFileAttributesW(tmp)!=INVALID_FILE_ATTRIBUTES ||
           !set_target(link,exe) || FAILED(IShellLinkW_SetDescription(link,owner)) ||
           !link_matches(link,exe))goto done;
        if(SUCCEEDED(IPersistFile_Save(file,tmp,TRUE))){
            if(inspect_link(link,file,tmp,exe)==1 &&
               MoveFileExW(tmp,path,MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0)))state=1;
            else DeleteFileW(tmp);
        }
    }
done:
    if(file)IPersistFile_Release(file);
    if(link)IShellLinkW_Release(link);
    free(tmp);free(shortName);return state;
}
int am_startup(int action)
{
    PWSTR folder=NULL;
    wchar_t *exe=calloc(32768,sizeof(*exe)),*path=calloc(32768,sizeof(*path));
    int state=-1;
    DWORD n=exe?GetModuleFileNameW(NULL,exe,32768):0;
    if(n && n<32768 && path && SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Startup,0,NULL,&folder)) &&
       swprintf(path,32768,L"%ls\\DSVM - Sign in.lnk",folder)>0)state=am_link(path,exe,action);
    CoTaskMemFree(folder);free(exe);free(path);
    return state;
}
