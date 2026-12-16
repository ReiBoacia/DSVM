#define COBJMACROS
#include "explorer.h"
#include <shlobj.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <errno.h>
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
typedef struct {App *app;int type;const ViewRow *row;size_t dir;wchar_t **scope;} Dialog;
static void message(HWND h,const wchar_t *s) {MessageBoxW(h,s,L"DSVM",MB_OK|MB_ICONINFORMATION);}
static void shell_error(HWND h,DWORD code)
{
    wchar_t text[512]={0};if(!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,NULL,code,0,text,512,NULL))
        swprintf(text,512,L"Windows 0x%08lx",code);
    message(h,text);
}
static void add_folders(HWND h)
{
    IFileOpenDialog *dlg=NULL;IShellItemArray *items=NULL;
    HRESULT hr=CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void **)&dlg);
    DWORD flags=0;
    if(SUCCEEDED(hr)) hr=IFileOpenDialog_GetOptions(dlg,&flags);
    if(SUCCEEDED(hr)) hr=IFileOpenDialog_SetOptions(dlg,flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_ALLOWMULTISELECT|FOS_DONTADDTORECENT|FOS_PATHMUSTEXIST);
    if(SUCCEEDED(hr)) hr=IFileOpenDialog_Show(dlg,h);
    if(SUCCEEDED(hr)) hr=IFileOpenDialog_GetResults(dlg,&items);
    DWORD count=0;if(SUCCEEDED(hr)) hr=IShellItemArray_GetCount(items,&count);
    HWND edit=GetDlgItem(h,111);
    for(DWORD i=0;SUCCEEDED(hr)&&i<count;i++) {
        IShellItem *item=NULL;PWSTR path=NULL;
        hr=IShellItemArray_GetItemAt(items,i,&item);
        if(SUCCEEDED(hr)) hr=IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path);
        if(SUCCEEDED(hr)) {SendMessageW(edit,EM_SETSEL,(WPARAM)-1,(LPARAM)-1);
            if(GetWindowTextLengthW(edit)) SendMessageW(edit,EM_REPLACESEL,TRUE,(LPARAM)L"\r\n");
            SendMessageW(edit,EM_REPLACESEL,TRUE,(LPARAM)path);}
        CoTaskMemFree(path);if(item) IShellItem_Release(item);
    }
    if(items) IShellItemArray_Release(items);
    if(dlg) IFileOpenDialog_Release(dlg);
    if(FAILED(hr)&&hr!=HRESULT_FROM_WIN32(ERROR_CANCELLED)) shell_error(h,(DWORD)hr);
}
/* The editable list remains the single source of truth. Folder picker and
   drive cards edit that same list, preserving arbitrary local subfolders. */
static bool is_drive(const wchar_t *p,size_t n)
{
    return n==3 && p[1]==L':' && p[2]==L'\\';
}
static void sync_drives(HWND h,App *a,bool replace)
{
    HWND edit=GetDlgItem(h,111),list=GetDlgItem(h,113);
    int n=GetWindowTextLengthW(edit),count=(int)SendMessageW(list,LB_GETCOUNT,0,0);
    wchar_t *text=calloc((size_t)n+1,sizeof(wchar_t)),*dest=calloc((size_t)n+160,sizeof(wchar_t));
    if(!text || !dest){free(text);free(dest);return;}
    GetWindowTextW(edit,text,n+1);size_t used=0;
    if(!replace)SendMessageW(list,LB_SETSEL,FALSE,-1);
    for(const wchar_t *p=text;*p;){
        size_t len=wcscspn(p,L"\r\n");bool keep=true;
        const wchar_t *start=ex_path(p);size_t prefix=(size_t)(start-p);
        if(len>=prefix && is_drive(start,len-prefix)){
            for(int i=0;i<count;i++){
                int k=(int)SendMessageW(list,LB_GETITEMDATA,i,0);
                if(k>=0 && k<26 && !_wcsnicmp(start,a->volumes[k].root,3)){
                    if(!replace)SendMessageW(list,LB_SETSEL,TRUE,i);
                    else keep=false;
                }
            }
        }
        if(keep && len){if(used){dest[used++]=L'\r';dest[used++]=L'\n';}memcpy(dest+used,p,len*2);used+=len;}
        p+=len;p+=wcsspn(p,L"\r\n");
    }
    if(replace){
        for(int i=0;i<count;i++)if(SendMessageW(list,LB_GETSEL,i,0)>0){
            int k=(int)SendMessageW(list,LB_GETITEMDATA,i,0);if(k<0 || k>=26)continue;
            if(used){dest[used++]=L'\r';dest[used++]=L'\n';}
            memcpy(dest+used,a->volumes[k].root,6);used+=3;
        }
        SetWindowTextW(edit,dest);
    }
    free(text);free(dest);
}
static void draw_drive(App *a,const DRAWITEMSTRUCT *d)
{
    if(d->itemID==(UINT)-1 || d->itemData>=26)return;
    int k=(int)d->itemData;const DsvmVolume *v=a->volumes+k;
    const DiskSet *set=a->hardware+k;DiskInfo *disk=set->count?set->items:NULL;
    HDC dc=d->hDC;int state=SaveDC(dc);
    SelectObject(dc,GetStockObject(DC_BRUSH));SelectObject(dc,GetStockObject(DC_PEN));SetBkMode(dc,TRANSPARENT);
    RECT r=d->rcItem;bool selected=(d->itemState&ODS_SELECTED)!=0;
    Theme *t=&a->theme;
    SetDCBrushColor(dc,t->surface);FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    int x=MulDiv(r.left,96,a->dpi)+3,y=MulDiv(r.top,96,a->dpi)+3,w=MulDiv(r.right-r.left,96,a->dpi)-6;
    Canvas canvas={a,dc,0,false};Canvas *c=&canvas;
    box(c,x,y,w,76,8,selected?t->selected:t->raised,selected?t->accent:t->line);
    label(c,x+10,y+6,30,28,selected?L"\xe73e":L"\xe739",F_ICON,selected?t->accent:t->muted,DT_CENTER);
    wchar_t title[360],device[300],used[64],available[64];
    swprintf(title,360,L"%lc:   %ls",v->root[0],*v->label?v->label:tr(a,T_volume));
    label(c,x+48,y+5,w/2-50,26,title,F_BODY,t->ink,0);
    if(disk)swprintf(device,300,L"%ls   ·   %ls",disk->medium==DISK_SOLID?L"SSD":disk->medium==DISK_ROTATING?L"HDD":
        disk->medium==DISK_VIRTUAL?W("虚拟磁盘","Virtual drive"):W("介质未知","Unknown media"),*disk->model?disk->model:tr(a,T_unknown));
    else gui_copy(device,W("设备信息不可用","Device information unavailable"),300);
    label(c,x+48,y+30,w-66,22,device,F_SMALL,t->muted,0);
    if(v->volume_space_known){
        size_text(a,v->used,used,64);size_text(a,v->free,available,64);
        swprintf(title,360,W("已用 %ls   ·   剩余 %ls","%ls used   ·   %ls free"),used,available);
        bar(c,x+48,y+59,w-67,6,ratio_of(v->used,v->total),t->accent);
    }else gui_copy(title,W("容量未知","Capacity unavailable"),360);
    label(c,x+w/2,y+5,w/2-18,26,title,F_SMALL,t->muted,DT_RIGHT);
    if(d->itemState&ODS_FOCUS)DrawFocusRect(dc,&r);
    RestoreDC(dc,state);
}
static bool set_scope(HWND h,App *a,wchar_t **dest)
{
    HWND edit=GetDlgItem(h,111);int n=GetWindowTextLengthW(edit);
    wchar_t *s=calloc((size_t)n+1,sizeof(*s));if(!s) {shell_error(h,ERROR_OUTOFMEMORY);return false;}
    GetWindowTextW(edit,s,n+1);
    if(!s[wcsspn(s,L"\r\n")])goto invalid;
    wchar_t *end=s+wcslen(s);while(end>s&&(end[-1]==L'\r'||end[-1]==L'\n')) *--end=0;
    for(wchar_t *p=s;*p;) {
        while(*p==L'\n'||*p==L'\r') p++;
        if(!*p) break;
        const wchar_t *start=ex_path(p);
        if (!((start[0]>=L'A'&&start[0]<=L'Z')||(start[0]>=L'a'&&start[0]<=L'z')) || start[1]!=L':'||start[2]!=L'\\') goto invalid;
        wchar_t drive[]={start[0],L':',L'\\',0};UINT kind=GetDriveTypeW(drive);
        if(kind!=DRIVE_FIXED && kind!=DRIVE_REMOVABLE && kind!=DRIVE_RAMDISK && kind!=DRIVE_CDROM) goto invalid;
        while(*p && *p!=L'\r' && *p!=L'\n')p++;
    }
    free(*dest);*dest=s;return true;
invalid:
    free(s);message(h,W("请输入本地绝对目录路径，每行一项。","Enter one absolute local folder path per line."));return false;
}
static void filters(HWND h,App *a)
{
    Browser *b=a->browser;int page=a->page;ViewFilter *f=&b->views[page-1].filter;
    const wchar_t *labels[]={W("最小大小及单位","Minimum + unit"),W("扩展名","Extension"),W("文件格式","File format"),
        W("搜索","Search"),W("目录或卷","Folder or volume"),W("修改日期 ≥","Modified on/after"),W("最多结果 (0=全部)","Limit (0 = all)"),W("排序","Sort by")};
    const wchar_t *values[]={f->size,f->extension,L"",f->search,f->within,f->since,f->limit};
    int limits[]={63,79,0,255,32767,15,31};
    for(int i=0;i<8;i++) {
        bool on=i!=6 || page==2;
        SetDlgItemTextW(h,120+i,labels[i]);EnableWindow(GetDlgItem(h,130+i),on);
        if(i<7 && i!=2) {SendDlgItemMessageW(h,130+i,EM_SETLIMITTEXT,limits[i],0);SetDlgItemTextW(h,130+i,values[i]);}
    }
    HWND fmt=GetDlgItem(h,132);SendMessageW(fmt,CB_ADDSTRING,0,(LPARAM)W("全部","All"));int sel=0;
    const DsvmAnalysis *d=&b->cache.data;
    for(size_t i=0;i<d->format_count;i++) {
        int ix=(int)SendMessageW(fmt,CB_ADDSTRING,0,(LPARAM)category(a,d->format[i].name));
        SendMessageW(fmt,CB_SETITEMDATA,ix,(LPARAM)i);if(!_wcsicmp(d->format[i].name,f->format)) sel=ix;
    }
    SendMessageW(fmt,CB_SETCURSEL,sel,0);
    const wchar_t *keys[]={W("名称","Name"),tr(a,T_logical),tr(a,T_allocated),W("最后修改时间","Last modified"),W("对象数量","Object count")};
    HWND sort=GetDlgItem(h,137);sel=0;
    for(int i=0;i<5;i++) if(page==3?(i==1||i==4):i!=4) {
        int ix=(int)SendMessageW(sort,CB_ADDSTRING,0,(LPARAM)keys[i]);SendMessageW(sort,CB_SETITEMDATA,ix,i);if(i==f->sort)sel=ix;
    }
    SendMessageW(sort,CB_SETCURSEL,sel,0);
    SetDlgItemTextW(h,144,W("升序","Ascending"));SetDlgItemTextW(h,145,W("按已知分配空间筛选","Filter by known allocation"));
    CheckDlgButton(h,144,f->asc?BST_CHECKED:BST_UNCHECKED);CheckDlgButton(h,145,f->allocated?BST_CHECKED:BST_UNCHECKED);
    SetDlgItemTextW(h,138,f->maximumText);SetDlgItemTextW(h,139,f->until);
    SetDlgItemTextW(h,128,W("最大大小及单位","Maximum + unit"));
    SetDlgItemTextW(h,129,W("修改日期 ≤","Modified through"));
    SetDlgItemTextW(h,140,W("文件用途","File purpose"));SetDlgItemTextW(h,146,W("清除筛选","Reset filters"));
    SendDlgItemMessageW(h,138,EM_SETLIMITTEXT,63,0);SendDlgItemMessageW(h,139,EM_SETLIMITTEXT,15,0);
    HWND usage=GetDlgItem(h,141);SendMessageW(usage,CB_ADDSTRING,0,(LPARAM)W("全部","All"));sel=0;
    for(size_t i=0;i<d->usage_count;i++){
        int ix=(int)SendMessageW(usage,CB_ADDSTRING,0,(LPARAM)category(a,d->usage[i].name));
        SendMessageW(usage,CB_SETITEMDATA,ix,(LPARAM)i);if(!_wcsicmp(d->usage[i].name,f->usage))sel=ix;
    }
    SendMessageW(usage,CB_SETCURSEL,sel,0);
    SetDlgItemTextW(h,123,W("名称或路径","Name or path"));
}
static bool read_filter(HWND h,App *a,ViewFilter *draft)
{
    ViewFilter *f=&a->browser->views[a->page-1].filter;*draft=*f;
    GetDlgItemTextW(h,130,draft->size,64);GetDlgItemTextW(h,131,draft->extension,80);GetDlgItemTextW(h,133,draft->search,256);
    GetDlgItemTextW(h,134,draft->within,32768);GetDlgItemTextW(h,135,draft->since,16);GetDlgItemTextW(h,136,draft->limit,32);
    int ix=(int)SendDlgItemMessageW(h,132,CB_GETCURSEL,0,0);draft->format[0]=0;
    if(ix>0) {size_t i=(size_t)SendDlgItemMessageW(h,132,CB_GETITEMDATA,ix,0);if(i>=a->browser->cache.data.format_count)return false;
        const wchar_t *name=a->browser->cache.data.format[i].name;
        if(wcslen(name)>=180) return false;
        memcpy(draft->format,name,(wcslen(name)+1)*sizeof(*name));}
    ix=(int)SendDlgItemMessageW(h,137,CB_GETCURSEL,0,0);draft->sort=(int)SendDlgItemMessageW(h,137,CB_GETITEMDATA,ix,0);
    draft->asc=IsDlgButtonChecked(h,144)==BST_CHECKED;draft->allocated=IsDlgButtonChecked(h,145)==BST_CHECKED;
    GetDlgItemTextW(h,138,draft->maximumText,64);GetDlgItemTextW(h,139,draft->until,16);
    ix=(int)SendDlgItemMessageW(h,141,CB_GETCURSEL,0,0);draft->usage[0]=0;
    if(ix>0){
        size_t i=(size_t)SendDlgItemMessageW(h,141,CB_GETITEMDATA,ix,0);
        if(i>=a->browser->cache.data.usage_count || wcslen(a->browser->cache.data.usage[i].name)>=180)return false;
        const wchar_t *key=a->browser->cache.data.usage[i].name;
        memcpy(draft->usage,key,(wcslen(key)+1)*sizeof(wchar_t));
    }
    {
        wchar_t *end=NULL;errno=0;draft->minimum=draft->maximum=0;
        if(!*draft->limit)lstrcpyW(draft->limit,L"0");
        draft->top=(size_t)wcstoull(draft->limit,&end,10);
        if(!*draft->limit || wcsspn(draft->limit,L"0123456789")!=wcslen(draft->limit) || errno || *end ||
            (*draft->size && !dsvm_parse_bytes(draft->size,&draft->minimum)) ||
            (*draft->maximumText && (!dsvm_parse_bytes(draft->maximumText,&draft->maximum) || draft->maximum<draft->minimum)) ||
            !ex_date_filter(draft->since,&draft->after) || !ex_date_filter(draft->until,&draft->before) ||
            (draft->before && draft->before<draft->after)) {
            message(h,W("请检查容量、数量和日期。示例：100MiB、20、2026-01-31。","Check size, limit and date. Examples: 100MiB, 20, 2026-01-31."));return false;
        }
    }
    if(draft->before){
        FILETIME t={(DWORD)draft->before,(DWORD)(draft->before>>32)},local;
        if(!FileTimeToLocalFileTime(&t,&local))return false;
        uint64_t day=ex_time(local);if(day>UINT64_MAX-864000000000ull)return false;
        day+=864000000000ull;local=(FILETIME){(DWORD)day,(DWORD)(day>>32)};
        if(!LocalFileTimeToFileTime(&local,&t))return false;
        draft->before=ex_time(t);
    }
    *f=*draft;
    if(a->page==1 && (f->sort==1 || f->sort==2)){
        ViewRequest *q=&a->browser->views[0];q->allocationMap=f->sort==2;if(!q->allocationMap)q->relative=false;
    }
    return true;
}
static bool apply_filter(HWND h,App *a)
{
    ViewFilter *draft=malloc(sizeof(*draft));
    if(!draft){shell_error(h,ERROR_OUTOFMEMORY);return false;}
    bool saved=read_filter(h,a,draft);free(draft);return saved;
}
static void hex(const BYTE *bytes,size_t n,wchar_t *out)
{
    const wchar_t *digits=L"0123456789abcdef";
    for(size_t i=0;i<n;i++) {out[2*i]=digits[bytes[i]>>4];out[2*i+1]=digits[bytes[i]&15];}out[2*n]=0;
}
static void detail_text(HWND h,App *a,const ViewRow *r)
{
    DsvmAnalysis *d=&a->browser->cache.data;wchar_t tail[2500]={0},date[48],alloc[64],id[65];
    ex_date(r->modified,date,48);
    if(r->known) swprintf(alloc,64,L"%llu B",(unsigned long long)r->allocated);else swprintf(alloc,64,L"%ls",tr(a,T_unknown));
    if(r->kind==ROW_FILE) {
        const DsvmEntry *e=d->entries+r->index;const DsvmFile *f=&e->file;
        if(f->identity_known) hex(f->file_id,16,id);else memcpy(id,L"unknown",sizeof(L"unknown"));
        swprintf(tail,2500,L"%ls: %llu B\r\n%ls: %ls\r\n%ls: %ls\r\n%ls: %ls / %ls\r\n%ls: %ls\r\nID: %ls\r\n%ls: %lu",
            tr(a,T_logical),(unsigned long long)r->logical,tr(a,T_allocated),alloc,W("最后修改","Modified"),date,tr(a,T_category),
            e->usage<d->usage_count?category(a,d->usage[e->usage].name):L"unknown",e->format<d->format_count?category(a,d->format[e->format].name):L"unknown",
            tr(a,T_volume),f->volume_guid?f->volume_guid:L"unknown",id,W("硬链接数","Hard links"),f->links);
    } else if(r->kind==ROW_GROUP) {
        const DsvmGroup *g=d->groups+r->index;hex(g->sha256,32,id);
        swprintf(tail,2500,L"%ls #%zu\r\nSHA-256: %ls\r\n%ls: %zu / %llu\r\n%ls: %llu B\r\n%ls: %llu B\r\n%ls: %llu B\r\n%ls: %llu\r\n\r\n%ls",
            W("逐字节验证组","Byte-verified group"),r->index+1,id,W("独立对象 / 路径","Objects / paths"),g->count,(unsigned long long)g->paths,
            tr(a,T_logical),(unsigned long long)r->logical,W("逻辑冗余","Redundant logical"),(unsigned long long)g->redundant_logical,
            W("估计可释放","Estimated reclaim"),(unsigned long long)g->reclaim_known,W("不确定对象","Uncertain objects"),(unsigned long long)g->uncertain_objects,
            W("估算假设保留核心引擎列出的首个对象。范围外硬链接及未知分配不计入可释放量。共享存储块可能影响实际值。仅验证默认数据流。",
              "Estimate assumes the first core object is retained. Outside links and unknown allocation are excluded. Shared blocks may change actual savings. Only the default stream was verified."));
    }else if(r->index<d->dir_count){
        DsvmAnalysisDir *dir=d->dirs+r->index;
        wchar_t unique[64];
        if(r->known)swprintf(unique,64,L"%llu B",(unsigned long long)dir->unique_allocated);
        else swprintf(unique,64,L"%ls",tr(a,T_unknown));
        swprintf(tail,2500,L"%ls  %llu B\r\n%ls  %llu B\r\n%ls  %ls\r\n%ls  %llu\r\n%ls  %llu B / %ls\r\n%ls  %ls",
            tr(a,T_logical),(unsigned long long)r->logical,W("直接文件","Direct files"),(unsigned long long)dir->directory.direct_bytes,
            W("已知分配","Known allocation"),alloc,tr(a,T_unknownFiles),(unsigned long long)dir->unknown_allocation,
            W("去重逻辑 / 已知分配","Unique logical / known allocation"),(unsigned long long)dir->unique_logical,unique,
            W("最后修改","Modified"),date);
    }
    const wchar_t *path=r->kind==ROW_GROUP?L"":ex_path(r->path);size_t n=wcslen(path)+wcslen(tail)+5;
    wchar_t *s=calloc(n,sizeof(*s));if(s) {swprintf(s,n,L"%ls\r\n%ls",path,tail);SetDlgItemTextW(h,111,s);free(s);}
    SetDlgItemTextW(h,151,W("打开目录","Open folder"));SetDlgItemTextW(h,152,W("定位","Select in Explorer"));SetDlgItemTextW(h,153,W("复制完整路径","Copy full path"));
    for(int i=151;i<=153;i++) EnableWindow(GetDlgItem(h,i),r->kind!=ROW_GROUP);
}
bool ex_copy(HWND h,const wchar_t *path)
{
    size_t n=(wcslen(path)+1)*sizeof(wchar_t);HGLOBAL block=GlobalAlloc(GMEM_MOVEABLE,n);
    if(!block)return false;
    void *p=GlobalLock(block);if(!p){GlobalFree(block);return false;}
    memcpy(p,path,n);GlobalUnlock(block);
    bool ok=false;if(OpenClipboard(h)) {ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,block);CloseClipboard();}
    if(!ok)GlobalFree(block);
    return ok;
}
void ex_locate(HWND h,const ViewRow *r,int cmd)
{
    const wchar_t *display=ex_path(r->path);
    if(cmd==153) {if(!ex_copy(h,display)) shell_error(h,GetLastError());return;}
    wchar_t *path=_wcsdup(display);if(!path){shell_error(h,ERROR_OUTOFMEMORY);return;}
    HRESULT hr=S_OK;
    if(cmd==152) {
        PIDLIST_ABSOLUTE pidl=NULL;hr=SHParseDisplayName(path,NULL,&pidl,0,NULL);
        if(SUCCEEDED(hr)) hr=SHOpenFolderAndSelectItems(pidl,0,NULL,0);
        CoTaskMemFree(pidl);
    } else {
        if(r->kind==ROW_FILE) {wchar_t *cut=wcsrchr(path,L'\\');if(cut) cut[cut==path+2?1:0]=0;}
        DWORD attr=GetFileAttributesW(path);
        if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY)) hr=HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        else {SHELLEXECUTEINFOW se={0};se.cbSize=sizeof(se);se.fMask=SEE_MASK_FLAG_NO_UI;se.hwnd=h;se.lpVerb=L"explore";se.lpFile=path;se.nShow=SW_SHOWNORMAL;
            if(!ShellExecuteExW(&se))hr=HRESULT_FROM_WIN32(GetLastError());}
    }
    free(path);if(FAILED(hr))shell_error(h,(DWORD)hr);
}
static void children(App *a,HWND tree,const Inventory *s,size_t first,HTREEITEM parent)
{
    size_t added=0;
    for(size_t i=first;i!=SIZE_MAX;i=s->branches[i].sibling) {
        TVINSERTSTRUCTW ins={0};ins.hParent=parent;ins.hInsertAfter=TVI_LAST;
        ins.item.mask=TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN;ins.item.pszText=(PWSTR)ex_leaf(s->data.dirs[i].directory.path);
        ins.item.lParam=(LPARAM)i;ins.item.cChildren=s->branches[i].child!=SIZE_MAX;
        if(added++==128) {
            ins.item.pszText=(PWSTR)W("更多目录…","More folders…");ins.item.cChildren=1;ins.item.lParam=~(LPARAM)i;
            SendMessageW(tree,TVM_INSERTITEMW,0,(LPARAM)&ins);break;
        }
        SendMessageW(tree,TVM_INSERTITEMW,0,(LPARAM)&ins);
    }
}
static INT_PTR CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    if(msg==WM_MEASUREITEM && wp==113){((MEASUREITEMSTRUCT *)lp)->itemHeight=82;return TRUE;}
    Dialog *dlg=(Dialog *)GetWindowLongPtrW(h,DWLP_USER);
    if(msg==WM_INITDIALOG) {dlg=(Dialog *)lp;SetWindowLongPtrW(h,DWLP_USER,(LONG_PTR)dlg);}
    if(!dlg)return FALSE;
    App *a=dlg->app;Browser *b=a->browser;int type=dlg->type;
    if(msg==WM_DRAWITEM && wp==113 && type==5100){draw_drive(a,(DRAWITEMSTRUCT *)lp);return TRUE;}
    if(msg==WM_CTLCOLORDLG || msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLOREDIT || msg==WM_CTLCOLORLISTBOX) {
        HDC dc=(HDC)wp;COLORREF bg=(msg==WM_CTLCOLOREDIT||msg==WM_CTLCOLORLISTBOX)?a->theme.raised:a->theme.surface;
        SetTextColor(dc,a->theme.ink);SetBkColor(dc,bg);SetDCBrushColor(dc,bg);return (INT_PTR)GetStockObject(DC_BRUSH);
    }
    if(msg==WM_INITDIALOG) {
        gui_dialog(a,h);
        SetDlgItemTextW(h,IDCANCEL,tr(a,T_cancel));
        if(type==5100) {
            SetWindowTextW(h,W("选择要分析的位置","Choose locations"));
            SetDlgItemTextW(h,110,W("选择一个或多个磁盘","Select one or more drives"));
            SetDlgItemTextW(h,114,W("所有本地磁盘","All local drives"));
            SetDlgItemTextW(h,115,!dlg->scope&&a->page==3?W("以下位置将验证文件内容","Locations for content verification"):W("将分析以下位置，每行一项","Locations to analyze, one per line"));
            SetDlgItemTextW(h,116,W("清空","Clear"));SetDlgItemTextW(h,IDOK,W("使用所选位置","Use selection"));
            SendDlgItemMessageW(h,113,LB_SETITEMHEIGHT,0,gui_scale(a,82));
            for(int k=0;k<26;k++)if(a->present[k] && a->volumes[k].accessible && a->volumes[k].type!=DRIVE_REMOTE)
                SendDlgItemMessageW(h,113,LB_ADDSTRING,0,k);
            SendDlgItemMessageW(h,111,EM_SETLIMITTEXT,4*1024*1024,0);
            const wchar_t *initial=dlg->scope?*dlg->scope:b->scope;
            SetDlgItemTextW(h,111,initial?initial:L"");sync_drives(h,a,false);
            SetDlgItemTextW(h,112,W("添加文件夹…","Add folders…"));
        } else if(type==5101) {SetWindowTextW(h,W("筛选与排序","Filter and sort"));filters(h,a);}
        else if(type==5102) {SetWindowTextW(h,W("结果详情","Result details"));detail_text(h,a,dlg->row);}
        else {SetWindowTextW(h,W("目录树","Folder tree"));TreeView_SetBkColor(GetDlgItem(h,160),a->theme.surface);TreeView_SetTextColor(GetDlgItem(h,160),a->theme.ink);children(a,GetDlgItem(h,160),&b->cache,b->cache.first,TVI_ROOT);}
        return TRUE;
    }
    if(msg==WM_NOTIFY && type==5103) {
        NMHDR *nm=(NMHDR *)lp;
        if(nm->code==TVN_ITEMEXPANDINGW) {NMTREEVIEWW *event=(NMTREEVIEWW *)lp;
            if(event->action==TVE_EXPAND && !TreeView_GetChild(nm->hwndFrom,event->itemNew.hItem))
                children(a,nm->hwndFrom,&b->cache,event->itemNew.lParam<0?(size_t)~event->itemNew.lParam:b->cache.branches[(size_t)event->itemNew.lParam].child,event->itemNew.hItem);
        } else if(nm->code==NM_DBLCLK) SendMessageW(h,WM_COMMAND,IDOK,0);
    }
    if(msg==WM_COMMAND) {
        int id=LOWORD(wp);
        if(type==5100){
            if(id==113 && HIWORD(wp)==LBN_SELCHANGE){sync_drives(h,a,true);return TRUE;}
            if(id==111 && HIWORD(wp)==EN_CHANGE){sync_drives(h,a,false);return TRUE;}
            if(id==114){SendDlgItemMessageW(h,113,LB_SETSEL,TRUE,-1);sync_drives(h,a,true);return TRUE;}
            if(id==116){SetDlgItemTextW(h,111,L"");sync_drives(h,a,false);return TRUE;}
        }
        if(id==112 && type==5100) {add_folders(h);return TRUE;}
        if(id>=151 && id<=153 && type==5102) {ex_locate(h,dlg->row,id);return TRUE;}
        if(id==146 && type==5101){
            for(int i=130;i<=139;i++)if(i!=132 && i!=137)SetDlgItemTextW(h,i,i==136?L"0":L"");
            SendDlgItemMessageW(h,132,CB_SETCURSEL,0,0);SendDlgItemMessageW(h,141,CB_SETCURSEL,0,0);
            CheckDlgButton(h,145,BST_UNCHECKED);return TRUE;
        }
        if(id==IDOK) {
            if(type==5100 && !set_scope(h,a,dlg->scope?dlg->scope:&b->scope))return TRUE;
            if(type==5101 && !apply_filter(h,a))return TRUE;
            if(type==5103) {HWND tree=GetDlgItem(h,160);TVITEMW item={0};item.mask=TVIF_PARAM;item.hItem=TreeView_GetSelection(tree);
                if(!item.hItem || !SendMessageW(tree,TVM_GETITEMW,0,(LPARAM)&item))return TRUE;
                if(item.lParam<0){TreeView_Expand(tree,item.hItem,TVE_EXPAND);return TRUE;}
                dlg->dir=(size_t)item.lParam;}
            EndDialog(h,IDOK);return TRUE;
        }
        if(id==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    }
    return FALSE;
}
static bool show(Dialog *dlg)
{
    App *a=dlg->app;a->browser->modal=true;
    INT_PTR result=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(dlg->type),a->hwnd,proc,(LPARAM)dlg);
    a->browser->modal=false;if(result==-1)shell_error(a->hwnd,GetLastError());return result==IDOK;
}
bool sm_choose(App *a,wchar_t **scope)
{
    Dialog d={a,5100,NULL,0,scope};return show(&d);
}
void ex_controls(App *a,int id)
{
    Dialog dlg={a,id==EX_SCOPE?5100:5101,NULL,0,NULL};
    if(show(&dlg) && id==EX_FILTER) {ex_projection_free(&a->browser->pages[a->page-1]);if(a->page==3)a->browser->views[2].group=SIZE_MAX;}
}
void ex_details(App *a,const ViewRow *row) {Dialog dlg={a,5102,row,0,NULL};show(&dlg);}
void ex_tree(App *a,bool crumbs)
{
    Browser *b=a->browser;size_t dir=b->views[0].directory;
    if(crumbs) {
        HMENU menu=CreatePopupMenu();if(!menu)return;
        AppendMenuW(menu,MF_OWNERDRAW,1,W("扫描范围","Scan roots"));
        for(size_t i=dir;i!=SIZE_MAX;i=b->cache.data.dirs[i].directory.parent)
            AppendMenuW(menu,MF_OWNERDRAW,(UINT_PTR)i+2,ex_path(b->cache.data.dirs[i].directory.path));
        POINT pt;GetCursorPos(&pt);UINT id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,a->hwnd,NULL);
        DestroyMenu(menu);if(!id)return;dir=id==1?SIZE_MAX:(size_t)id-2;
    } else {
        INITCOMMONCONTROLSEX cc={sizeof(cc),ICC_TREEVIEW_CLASSES};InitCommonControlsEx(&cc);
        Dialog dlg={a,5103,NULL,dir,NULL};if(!show(&dlg))return;dir=dlg.dir;
    }
    b->views[0].directory=dir;ex_projection_free(b->pages);
}
