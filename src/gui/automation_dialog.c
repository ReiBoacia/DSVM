#define COBJMACROS
#include "automation_ui.h"
#include <shobjidl.h>
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
typedef struct {App *a;AuTask *original;AuMonitor *disk;wchar_t *lines;} Edit;
static void field(HWND h,int id,const wchar_t *title)
{
    SetDlgItemTextW(h,id,title);
}
static void checks(HWND h,unsigned flags,unsigned count)
{
    for(unsigned i=0;i<count;i++)CheckDlgButton(h,20+i,(flags&(1u<<i))?BST_CHECKED:BST_UNCHECKED);
}
static unsigned options(HWND h,unsigned count)
{
    unsigned flags=0;
    for(unsigned i=0;i<count;i++)if(IsDlgButtonChecked(h,20+i)==BST_CHECKED)flags|=1u<<i;
    return flags;
}
static bool number(HWND h,int id,unsigned min,unsigned max,uint32_t *value)
{
    BOOL ok=FALSE;
    unsigned n=GetDlgItemInt(h,id,&ok,FALSE);
    if(!ok || n<min || n>max){SetFocus(GetDlgItem(h,id));return false;}
    *value=n;return true;
}
static void cycle(HWND h)
{
    int kind=(int)SendDlgItemMessageW(h,13,CB_GETCURSEL,0,0);
    for(int i=14;i<=18;i++)EnableWindow(GetDlgItem(h,i),i<=15?kind!=AU_INTERVAL:
        i==16?kind==AU_WEEK:i==17?kind==AU_MONTH:kind==AU_INTERVAL);
}
static void browse(HWND h)
{
    IFileOpenDialog *dlg=NULL;IShellItem *item=NULL;
    if(FAILED(CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void **)&dlg)))return;
    DWORD flags=0;
    if(SUCCEEDED(IFileOpenDialog_GetOptions(dlg,&flags)) &&
       SUCCEEDED(IFileOpenDialog_SetOptions(dlg,flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT|FOS_PATHMUSTEXIST)) &&
       SUCCEEDED(IFileOpenDialog_Show(dlg,h)) && SUCCEEDED(IFileOpenDialog_GetResult(dlg,&item))){
        PWSTR path=NULL;
        if(SUCCEEDED(IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path))){
            int n=GetWindowTextLengthW(GetDlgItem(h,12));
            SendDlgItemMessageW(h,12,EM_SETSEL,n,n);
            if(n)SendDlgItemMessageW(h,12,EM_REPLACESEL,TRUE,(LPARAM)L"\r\n");
            SendDlgItemMessageW(h,12,EM_REPLACESEL,TRUE,(LPARAM)path);
            CoTaskMemFree(path);
        }
        IShellItem_Release(item);
    }
    IFileOpenDialog_Release(dlg);
}
static bool init_task(HWND h,Edit *ctx)
{
    App *a=ctx->a;AuTask *t=ctx->original;
    AuSpec blank={0};blank.flags=AU_LOW;blank.plan=(AuSchedule){AU_DAY,9,0,1,1,60,0,0,0};
    AuSpec *s=t?&t->spec:&blank;
    SetWindowTextW(h,W("DSVM   /   定时扫描","DSVM   /   Scheduled scan"));
    field(h,101,W("任务名称","Task name"));field(h,102,W("本地卷或目录，每行一个绝对路径","Local volumes or folders, one absolute path per line"));
    field(h,30,W("添加目录","Browse…"));field(h,103,W("周期","Repeat"));field(h,104,W("当地时间","Local time"));
    field(h,105,W("星期","Weekday"));field(h,106,W("日期 (1–31)","Day (1–31)"));field(h,107,W("间隔（分钟）","Interval (min)"));
    field(h,20,W("启用定时扫描","Enable schedule"));field(h,21,W("低优先级（取消勾选为普通）","Low priority (off = normal)"));
    field(h,22,W("自动保存完整快照","Save complete snapshots"));
    field(h,23,W("完成时通知","Notify on completion"));field(h,24,W("部分完成或异常时通知","Notify on partial result or error"));
    field(h,108,W("仅在 DSVM 运行时生效，错过即跳过。扫描只读元数据。启用快照会在本机保存路径、大小、时间、分类和文件身份，不保存内容。",
        "Runs only while DSVM is open. Missed times are skipped. Snapshots store paths, sizes, timestamps, categories and file IDs locally. File contents are never saved."));
    SendDlgItemMessageW(h,11,EM_SETLIMITTEXT,79,0);field(h,11,s->name);
    SendDlgItemMessageW(h,12,EM_SETLIMITTEXT,0,0);
    size_t n=1;
    for(unsigned i=0;i<s->count;i++)n+=t->targets[i].ref.length+2;
    ctx->lines=calloc(n,sizeof(wchar_t));if(!ctx->lines)return false;
    size_t pos=0;
    for(unsigned i=0;i<s->count;i++){
        const wchar_t *path=t->targets[i].path;
        int wrote=swprintf(ctx->lines+pos,n-pos,L"%ls%ls",i?L"\r\n":L"",path+4);
        if(wrote<0)return false;
        pos+=(size_t)wrote;
    }
    field(h,12,ctx->lines);
    const wchar_t *types[]={W("每日","Daily"),W("每周","Weekly"),W("每月","Monthly"),W("自定义间隔","Interval")};
    const wchar_t *days[]={W("星期日","Sunday"),W("星期一","Monday"),W("星期二","Tuesday"),W("星期三","Wednesday"),
        W("星期四","Thursday"),W("星期五","Friday"),W("星期六","Saturday")};
    for(int i=0;i<4;i++)SendDlgItemMessageW(h,13,CB_ADDSTRING,0,(LPARAM)types[i]);
    for(int i=0;i<7;i++)SendDlgItemMessageW(h,16,CB_ADDSTRING,0,(LPARAM)days[i]);
    SendDlgItemMessageW(h,13,CB_SETCURSEL,s->plan.cycle,0);SendDlgItemMessageW(h,16,CB_SETCURSEL,s->plan.weekday,0);
    SetDlgItemInt(h,14,s->plan.hour,FALSE);SetDlgItemInt(h,15,s->plan.minute,FALSE);
    SetDlgItemInt(h,17,s->plan.day,FALSE);SetDlgItemInt(h,18,s->plan.interval,FALSE);
    field(h,109,W("扫描模式","Scan mode"));
    const wchar_t *modes[]={W("完整扫描","Full scan"),W("优先增量","Prefer incremental"),W("自动选择","Automatic")};
    for(int i=0;i<3;i++)SendDlgItemMessageW(h,31,CB_ADDSTRING,0,(LPARAM)modes[i]);
    SendDlgItemMessageW(h,31,CB_SETCURSEL,(s->flags>>5)&3,0);
    checks(h,s->flags,5);cycle(h);return true;
}
static bool capture(AuTask *t,wchar_t *text,AuTask *old)
{
    while(*text){
        wchar_t *line=text;text+=wcscspn(text,L"\r\n");
        if(*text)*text++=0;
        while(*text==L'\r' || *text==L'\n')text++;
        if(!*line)continue;
        AuTarget target={0};
        if(!au_target(line,&target) || !target.path)return false;
        /* A name-only edit cannot grant permission to a replacement at the old path. */
        if(old)for(unsigned i=0;i<old->spec.count;i++){
            AuTarget *prev=old->targets+i;
            if(!_wcsicmp(target.path,prev->path) && (_wcsicmp(target.ref.guid,prev->ref.guid) ||
               memcmp(&target.ref.identity,&prev->ref.identity,sizeof(FILE_ID_INFO)))){free(target.path);return false;}
        }
        AuTask one={0};one.spec.count=1;one.targets=&target;
        if(au_overlap(t,&one)){free(target.path);return false;}
        AuTarget *p=realloc(t->targets,(t->spec.count+1ull)*sizeof(*p));
        if(!p){free(target.path);return false;}
        t->targets=p;t->targets[t->spec.count++]=target;
    }
    return t->spec.count!=0;
}
static bool accept_task(HWND h,Edit *ctx)
{
    AuTask t={0};AuSpec *s=&t.spec;AuSchedule *p=&s->plan;
    if(ctx->original){*s=ctx->original->spec;s->count=0;}
    AuSchedule prev=*p;
    if(!GetDlgItemTextW(h,11,s->name,80) || !s->name[wcsspn(s->name,L" \t")])return false;
    p->cycle=(unsigned)SendDlgItemMessageW(h,13,CB_GETCURSEL,0,0);
    p->weekday=(unsigned)SendDlgItemMessageW(h,16,CB_GETCURSEL,0,0);
    if(!number(h,14,0,23,&p->hour) || !number(h,15,0,59,&p->minute) ||
       !number(h,17,1,31,&p->day) || !number(h,18,1,UINT32_MAX,&p->interval))return false;
    int n=GetWindowTextLengthW(GetDlgItem(h,12));
    if(n<=0 || n==INT_MAX)return false;
    wchar_t *lines=calloc((size_t)n+1,sizeof(*lines));if(!lines)return false;
    bool ok=GetDlgItemTextW(h,12,lines,n+1)==(unsigned)n && capture(&t,lines,ctx->original);
    free(lines);
    if(!ok){au_drop(&t);return false;}
    s->flags=options(h,5)|((unsigned)SendDlgItemMessageW(h,31,CB_GETCURSEL,0,0)<<5);
    if(ctx->original){
        bool different=s->count!=ctx->original->spec.count;
        for(unsigned i=0;!different && i<s->count;i++){
            AuTarget *old=ctx->original->targets+i;
            different=_wcsicmp(old->ref.guid,t.targets[i].ref.guid) ||
                memcmp(&old->ref.identity,&t.targets[i].ref.identity,sizeof(FILE_ID_INFO));
        }
        if(different){s->last=s->automatic=0;s->result=AU_WAIT;}
    }s->state=(s->flags&AU_ENABLE)?AU_WAIT:AU_DISABLED;
    if(p->cycle!=prev.cycle || p->interval!=prev.interval)p->next=0;
    p->next=(s->flags&AU_ENABLE)?au_next(p,au_now(),NULL):0;
    if(!au_put(&ctx->a->automation->model,&t)){au_drop(&t);return false;}
    return true;
}
static void init_monitor(HWND h,Edit *ctx)
{
    App *a=ctx->a;AuMonitor *d=ctx->disk;
    wchar_t title[128];swprintf(title,128,L"DSVM   /   %ls   %ls",d->root,W("容量预警","Capacity alerts"));
    SetWindowTextW(h,title);
    field(h,20,W("启用此卷的容量监控","Monitor this volume"));
    field(h,21,W("卷剩余空间不超过 (GiB)","Volume free space at or below (GiB)"));
    field(h,22,W("使用率达到 (%)","Used space at or above (%)"));
    field(h,103,W("检查间隔（分钟）","Check interval (minutes)"));
    field(h,104,W("重复提醒间隔（分钟）","Repeat after (minutes)"));
    field(h,23,W("发送 Windows 托盘通知","Send Windows tray notifications"));
    field(h,105,W("满足任一已选条件即可预警。使用系统卷容量，用户配额单独显示。","Either enabled threshold triggers a warning. Caller quota is shown separately."));
    checks(h,d->flags,4);SetDlgItemInt(h,11,d->gib,FALSE);SetDlgItemInt(h,12,d->percent,FALSE);
    SetDlgItemInt(h,13,d->period,FALSE);SetDlgItemInt(h,14,d->cooldown,FALSE);
}
static INT_PTR CALLBACK dialog(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    Edit *ctx=(Edit *)GetWindowLongPtrW(h,DWLP_USER);
    if(msg==WM_INITDIALOG){ctx=(Edit *)lp;SetWindowLongPtrW(h,DWLP_USER,lp);}
    if(!ctx)return FALSE;
    App *a=ctx->a;
    if(msg==WM_INITDIALOG){
        gui_dialog(a,h);field(h,IDOK,W("保存","Save"));field(h,IDCANCEL,W("取消","Cancel"));
        if(ctx->disk)init_monitor(h,ctx);
        else if(!init_task(h,ctx))EndDialog(h,IDCANCEL);
        return TRUE;
    }
    if(msg!=WM_COMMAND)return FALSE;
    if(LOWORD(wp)==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    if(LOWORD(wp)==13 && HIWORD(wp)==CBN_SELCHANGE){cycle(h);return TRUE;}
    if(LOWORD(wp)==30){browse(h);return TRUE;}
    if(LOWORD(wp)!=IDOK)return FALSE;
    AuMonitor *d=ctx->disk;
    bool ok;
    if(d){
        d->flags=options(h,4);
        ok=(d->flags&(AU_FREE|AU_USED)) && number(h,11,1,UINT32_MAX,&d->gib) &&
           number(h,12,1,100,&d->percent) && number(h,13,1,UINT32_MAX,&d->period) &&
           number(h,14,1,UINT32_MAX,&d->cooldown);
    }else ok=accept_task(h,ctx);
    if(ok)EndDialog(h,IDOK);
    else MessageBoxW(h,d?W("请选择阈值并填写有效的正整数。","Choose a threshold and enter valid positive integers."):
         W("请检查名称、时间和路径。范围必须可访问、身份未改变且互不重叠。","Check the name and time. Use accessible, unchanged local folders without overlaps."),L"DSVM",MB_ICONWARNING);
    return TRUE;
}
static bool edit(Edit *ctx)
{
    App *a=ctx->a;a->automation->modal=true;
    INT_PTR result=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(ctx->disk?5301:5300),a->hwnd,dialog,(LPARAM)ctx);
    a->automation->modal=false;free(ctx->lines);
    if(result==-1)gui_message(a,W("无法打开编辑器","Cannot open editor"),L"DSVM",MB_ICONERROR);
    return result==IDOK;
}
bool am_edit(App *a,AuTask *task)
{
    Edit ctx={a,task,NULL,NULL};return edit(&ctx);
}
bool am_monitor(App *a,const wchar_t *guid,const wchar_t *root)
{
    AuModel *m=&a->automation->model;
    if(!guid || !*guid || !root || wcslen(guid)>=64 || wcslen(root)>=4)return false;
    unsigned i=0;while(i<m->h.disks && _wcsicmp(guid,m->volumes[i].guid))i++;
    AuMonitor d=i<m->h.disks?m->volumes[i]:au_defaults();
    gui_copy(d.guid,guid,64);gui_copy(d.root,root,4);
    Edit ctx={a,NULL,&d,NULL};if(!edit(&ctx))return false;
    if(i==m->h.disks){
        AuMonitor *p=realloc(m->volumes,(i+1ull)*sizeof(*p));
        if(!p)return false;
        m->volumes=p;m->h.disks++;
    }
    d.sampled=0;d.latched=AU_OK;d.state=AU_UNKNOWN;
    m->volumes[i]=d;return true;
}
