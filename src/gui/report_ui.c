#include "semantic_ui.h"
#include "internal.h"
#include <commdlg.h>
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)

bool rp_available(App *a,unsigned t)
{
    if(a->report || a->closing || a->scanGate || t>=RP_TYPES)return false;
    Browser *b=a->browser;Inventory *i=&b->cache;HUI *h=a->history;
    if(t==RP_SEMANTIC)return sm_same(a)&&!sm_busy(a)&&!ex_busy(a)&&a->sem->display.result.count>0;
    if(t==RP_VOLUMES){for(int j=0;j<26;j++)if(a->present[j])return true;return false;}
    if(t==RP_TASKS)return a->automation->model.h.records!=0;
    if(t==RP_CACHE)return a->cleanup && a->cleanup->completed && !a->cleanup->retired && a->cleanup->result.count && !cu_ui_busy(a);
    if(t==RP_HISTORY || t==RP_CHANGES)return !h->thread && h->size_known && h->cutoff>0 &&
        (t==RP_HISTORY || (h->a>0 && (h->view==H_TREND || h->b>0)));
    return !i->stale && i->scope && b->scope && !wcscmp(i->scope,b->scope) && (t!=RP_GROUPS || i->verified)
        && (i->data.progress.phase==DSVM_DONE || i->data.progress.phase==DSVM_INCOMPLETE);
}
static void dispose(Report *r)
{
    if(r->thread)CloseHandle(r->thread);
    if(r->cancel)CloseHandle(r->cancel);
    free(r->semantic_ids);free(r->scope);free(r->dir);free(r->output);free(r);
}
static bool prepare(App *a,Report *r)
{
    Browser *b=a->browser;HUI *s=a->history;
    r->inventory=&b->cache;r->parked=&b->parked;
    switch(r->type){
    case RP_VOLUMES:
        r->sample=a->sampled;
        for(int i=0;i<26;i++)if(a->present[i]){
            size_t j=r->count++;r->disks[j]=a->volumes[i];r->indexes[j]=a->results[i].index;
            r->verified[j]=a->results[i].verified;r->times[j]=a->results[i].at;r->phases[j]=a->results[i].phase;
        }break;
    case RP_SEMANTIC:{
        const SemPanel *ins=a->sem;
        if(!sm_same(a)||sm_busy(a)||!(r->scope=_wcsdup(ins->display.scope)))return false;
        r->insights=ins;r->chinese=*W("中","en")==L'中';
        r->semantic_count=ins->display.result.count;
        if(r->filtered){
            if(!ins->view.ids)return false;
            size_t n=ins->view.count;
            if(n>r->semantic_count)return false;
            r->semantic_ids=malloc((n+1)*sizeof(uint32_t));
            if(!r->semantic_ids)return false;
            for(size_t k=0;k<n;k++)r->semantic_ids[k]=ins->view.ids[ins->ascending?n-1-k:k];
            r->semantic_count=n;
        }
        break;
    }
    case RP_TASKS:r->activity=a->automation->model.h;break;
    case RP_CACHE:r->cleanup=&a->cleanup->result;break;
    case RP_HISTORY:case RP_CHANGES:
        gui_copy(r->database,s->database,32768);
        r->a=s->a;r->b=s->b;r->only=s->only;r->order=r->type==RP_HISTORY?s->listSort:s->sort;
        r->table=r->type==RP_HISTORY?H_LIST:(HistTable)s->view;
        gui_copy(r->volume,s->volume,100);gui_copy(r->match,s->path,1024);gui_copy(r->search,s->search,256);
        if(s->dir && !(r->dir=_wcsdup(s->dir)))return false;
        break;
    default:
        if(!(r->scope=_wcsdup(b->scope)))return false;
        if(r->type>=RP_DIRS){
            if(r->filtered)r->request=b->views[r->type-RP_DIRS];
            else{
                r->request.page=(int)r->type-RP_DIRS+1;r->request.directory=r->request.group=SIZE_MAX;
                r->request.filter.sort=1;
            }
        }
    }
    return true;
}
static bool start_checked(App *a,unsigned t,bool json,bool filtered,bool hide,const wchar_t *path,bool confirm,const BY_HANDLE_FILE_INFORMATION *prior)
{
    if(!path || !rp_available(a,t)){SetLastError(ERROR_BUSY);return false;}
    Report *r=calloc(1,sizeof(*r));if(!r){SetLastError(ERROR_OUTOFMEMORY);return false;}
    r->type=t;r->json=json;r->hide=hide;r->filtered=filtered && ((t>=RP_DIRS&&t<=RP_CHANGES)||(t==RP_SEMANTIC&&a->sem->view.ids));
    DWORD e=ds_path(path,&r->output);
    if(!e){
        const wchar_t *name=ex_leaf(r->output),*dot=wcsrchr(name,L'.');
        if(!dot || dot==name || _wcsicmp(dot,json?L".json":L".csv") || wcschr(name,L':') ||
            !_wcsicmp(ex_path(r->output),ex_path(a->settingsPath)))e=ERROR_INVALID_NAME;
    }
    if(!e)e=rp_existing(r->output,&r->target,&r->replace);
    if(!e && r->replace && !confirm)e=ERROR_FILE_EXISTS;
    if(!e && prior && (!r->replace || prior->dwVolumeSerialNumber!=r->target.dwVolumeSerialNumber ||
       prior->nFileIndexHigh!=r->target.nFileIndexHigh || prior->nFileIndexLow!=r->target.nFileIndexLow ||
       CompareFileTime(&prior->ftLastWriteTime,&r->target.ftLastWriteTime)))e=ERROR_FILE_EXISTS;
    if(!e && !prepare(a,r))e=ERROR_OUTOFMEMORY;
    if(!e && !(r->cancel=CreateEventW(NULL,TRUE,FALSE,NULL)))e=GetLastError();
    if(!e && !am_lock(a,true))e=ERROR_BUSY;
    if(!e){
        r->start=GetTickCount64();r->thread=CreateThread(NULL,0,rp_worker,r,0,NULL);
        if(!r->thread){e=GetLastError();am_unlock(a);}
    }
    if(e){dispose(r);SetLastError(e);return false;}
    a->report=r;gui_redraw(a);return true;
}
bool rp_start(App *a,unsigned t,bool json,bool filtered,bool hide,const wchar_t *path,bool confirm)
{
    return start_checked(a,t,json,filtered,hide,path,confirm,NULL);
}
void rp_cancel(App *a){if(a->report)SetEvent(a->report->cancel);}
bool rp_collect(App *a)
{
    Report *r=a->report;if(!r || WaitForSingleObject(r->thread,0)!=WAIT_OBJECT_0)return false;
    a->banner=r->error?T_scanError:T_complete;
    if(r->error==ERROR_CANCELLED)gui_copy(a->notice,W("已取消导出","Export cancelled"),1024);
    else if(r->error)swprintf(a->notice,1024,W("导出失败 · 错误 %lu，未发布报告","Export failed · error %lu. No report published."),r->error);
    else swprintf(a->notice,1024,W("已导出 %lld 条记录 · %ls","Exported %lld records · %ls"),r->rows,ex_leaf(r->output));
    dispose(r);a->report=NULL;am_unlock(a);return true;
}
void rp_release(App *a)
{
    if(a->report){rp_cancel(a);WaitForSingleObject(a->report->thread,INFINITE);rp_collect(a);}
}
static void options(HWND h,App *a)
{
    unsigned t=(unsigned)SendDlgItemMessageW(h,102,CB_GETCURSEL,0,0);
    bool ready=rp_available(a,t);
    bool filter=t>=RP_DIRS && t<=RP_CHANGES && (t!=RP_CHANGES || a->history->view==H_EVENTS || a->history->view==H_DIRS);
    if(t==RP_SEMANTIC)filter=ready&&a->sem->view.ids;
    EnableWindow(GetDlgItem(h,IDOK),ready);EnableWindow(GetDlgItem(h,105),ready && filter);
    CheckDlgButton(h,105,filter?BST_CHECKED:BST_UNCHECKED);
    if(t==RP_SEMANTIC&&ready){
        SetDlgItemTextW(h,107,W("隐藏路径时，文件名、产品和模块名也会隐藏。分组视图可导出全部文件，进入文件列表后可仅导出筛选结果。",
            "Hiding paths also removes file, product and module names. Open a file list to export just its filtered rows."));
        return;
    }
    SetDlgItemTextW(h,107,ready?W("报告可能包含私人路径。隐藏路径后仍可能含文件名。取消筛选将导出全部记录，包括低于大小阈值的文件。",
        "Reports may contain private paths. Names can remain visible. Clear the filter option for all rows, including files below the size threshold."):
        W("暂无可导出的结果。请先完成对应分析、选择快照或等待当前任务结束。","No result available. Finish the analysis, select snapshots or wait for the active task."));
}
static INT_PTR CALLBACK choose(HWND h,UINT m,WPARAM wp,LPARAM lp)
{
    App *a=(App *)GetWindowLongPtrW(h,DWLP_USER);
    if(m==WM_INITDIALOG){
        a=(App *)lp;SetWindowLongPtrW(h,DWLP_USER,lp);gui_dialog(a,h);
        const wchar_t *types[]={W("磁盘概览","Volumes"),W("分类统计","Categories"),W("目录排行","Folder ranking"),W("大文件","Large files"),
            W("重复文件组","Duplicate groups"),W("历史摘要","Snapshot summaries"),W("空间变化 · 当前视图","Changes · selected view"),
            W("缓存候选","Cache candidates"),W("任务执行记录","Task activity"),W("文件识别与证据","File insights and evidence")};
        _Static_assert(ARRAYSIZE(types)==RP_TYPES,"report choices");
        const int pages[]={0,2,3,4,7,6,5,8};
        SetWindowTextW(h,W("导出报告","Export report"));SetDlgItemTextW(h,101,W("数据","Report"));
        SetDlgItemTextW(h,103,W("格式","Format"));SetDlgItemTextW(h,105,W("仅当前筛选或目录（所有页）","Current filters or folder only (all pages)"));
        SetDlgItemTextW(h,106,W("隐藏完整路径和卷标","Hide full paths and volume labels"));
        SetDlgItemTextW(h,IDOK,W("另存为…","Save as…"));SetDlgItemTextW(h,IDCANCEL,tr(a,T_cancel));
        for(unsigned i=0;i<RP_TYPES;i++)SendDlgItemMessageW(h,102,CB_ADDSTRING,0,(LPARAM)types[i]);
        SendDlgItemMessageW(h,102,CB_SETCURSEL,sm_active(a)?RP_SEMANTIC:pages[a->page],0);
        SendDlgItemMessageW(h,104,CB_ADDSTRING,0,(LPARAM)L"CSV");SendDlgItemMessageW(h,104,CB_ADDSTRING,0,(LPARAM)L"JSON");
        SendDlgItemMessageW(h,104,CB_SETCURSEL,0,0);CheckDlgButton(h,106,BST_CHECKED);options(h,a);return TRUE;
    }
    if(m!=WM_COMMAND)return FALSE;
    if(LOWORD(wp)==102 && HIWORD(wp)==CBN_SELCHANGE){options(h,a);return TRUE;}
    if(LOWORD(wp)==IDCANCEL){EndDialog(h,0);return TRUE;}
    if(LOWORD(wp)!=IDOK)return FALSE;
    unsigned t=(unsigned)SendDlgItemMessageW(h,102,CB_GETCURSEL,0,0);
    bool json=SendDlgItemMessageW(h,104,CB_GETCURSEL,0,0)==1;
    wchar_t *path=calloc(32768,sizeof(*path));
    if(!path){MessageBoxW(h,W("内存不足","Out of memory"),L"DSVM",MB_ICONERROR);return TRUE;}
    OPENFILENAMEW o={0};o.lStructSize=sizeof(o);o.hwndOwner=h;
    o.lpstrFilter=json?L"JSON\0*.json\0":L"CSV\0*.csv\0";o.lpstrDefExt=json?L"json":L"csv";
    o.lpstrFile=path;o.nMaxFile=32768;o.Flags=OFN_DONTADDTORECENT|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_NOTESTFILECREATE|OFN_EXPLORER;
    if(!GetSaveFileNameW(&o)){free(path);return TRUE;}
    bool replace=false;BY_HANDLE_FILE_INFORMATION prior={0};wchar_t *normalized=NULL;
    DWORD error=ds_path(path,&normalized);
    if(!error)error=rp_existing(normalized,&prior,&replace);
    free(normalized);
    if(error){
        free(path);MessageBoxW(h,W("无法安全写入该位置，请选择其他本地文件。","Choose another local destination. This file cannot be written safely."),L"DSVM",MB_ICONERROR);
        return TRUE;
    }
    if(replace && MessageBoxW(h,path,W("确认覆盖此文件？","Replace this file?"),MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES){free(path);return TRUE;}
    if(start_checked(a,t,json,IsDlgButtonChecked(h,105)==BST_CHECKED,IsDlgButtonChecked(h,106)==BST_CHECKED,path,replace,replace?&prior:NULL))EndDialog(h,1);
    else{
        DWORD e=GetLastError();wchar_t msg[160];swprintf(msg,160,W("无法导出。请核对结果、文件名和权限。错误 %lu","Check results, file name and permissions. Error %lu"),e);
        MessageBoxW(h,msg,L"DSVM",MB_ICONERROR);options(h,a);
    }
    free(path);return TRUE;
}
void rp_dialog(App *a)
{
    INT_PTR result=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(5400),a->hwnd,choose,(LPARAM)a);
    if(result==1)gui_action(a,PR_TASKS);
    if(result==-1)gui_message(a,W("无法打开导出窗口","Cannot open export dialog"),L"DSVM",MB_ICONERROR);
}
