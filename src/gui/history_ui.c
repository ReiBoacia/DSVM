#include "history_ui.h"
#include <shellapi.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
const wchar_t *history_label(App *a,const wchar_t *v)
{
    static const struct {const wchar_t *key,*zh;} labels[]={
        {L"id",L"快照编号"},
        {L"time",L"扫描时间"},
        {L"scope",L"扫描范围"},
        {L"phase",L"扫描状态"},
        {L"complete",L"完整覆盖"},
        {L"files",L"文件路径数"},
        {L"dirs",L"目录数"},
        {L"logical",L"按路径逻辑字节"},
        {L"allocation",L"按路径已知分配字节"},
        {L"unknown_alloc",L"未知分配数"},
        {L"duration_ms",L"扫描耗时（毫秒）"},
        {L"drives",L"盘符和卷标"},
        {L"volumes",L"逻辑卷标识"},
        {L"errors",L"错误数"},
        {L"skips",L"跳过数"},
        {L"kind",L"变化类型"},
        {L"confidence",L"身份可信度"},
        {L"oldpath",L"原路径"},
        {L"newpath",L"新路径"},
        {L"old_bytes",L"原逻辑字节"},
        {L"new_bytes",L"新逻辑字节"},
        {L"size_delta",L"逻辑变化字节"},
        {L"old_alloc",L"原分配字节"},
        {L"new_alloc",L"新分配字节"},
        {L"old_mtime",L"原修改时间（FILETIME）"},
        {L"new_mtime",L"新修改时间（FILETIME）"},
        {L"old_attrs",L"原属性"},
        {L"new_attrs",L"新属性"},
        {L"old_usage",L"原用途"},
        {L"new_usage",L"新用途"},
        {L"old_format",L"原格式"},
        {L"new_format",L"新格式"},
        {L"path",L"目录路径"},
        {L"key",L"卷内规范键"},
        {L"unique_growth",L"独立对象逻辑变化"},
        {L"path_growth",L"按路径逻辑变化"},
        {L"file_delta",L"文件路径数变化"},
        {L"known_alloc_growth",L"独立对象已知分配小计变化"},
        {L"added",L"新增对象数"},
        {L"unknown",L"未知"},
        {L"Different or unresolved volumes / scan roots",L"逻辑卷或扫描根目录不一致，或范围尚未确认"},
        {L"Incompatible scan mode or traversal policy",L"扫描模式或遍历策略不兼容"},
        {L"Classification rule fingerprints differ",L"分类规则指纹不同"},
        {L"Baseline must precede comparison",L"基准快照的扫描时间必须早于对比快照"},
        {L"Select two different snapshots",L"请选择两个不同的快照"},
        {L"Cancelled or failed snapshot has summary only",L"取消或失败的快照仅保留摘要"},
        {L"Unrecognized database or unsupported schema version",L"数据库格式或版本不受支持"},
        {L"Operation cancelled",L"操作已取消"},
        {L"file is not a database",L"所选文件不是可识别的历史数据库"},
        {L"database is locked",L"历史数据库正由其他写入操作占用"},
        {L"Snapshot records are inconsistent. Comparison stopped.",L"快照记录不一致，已停止比较。"},
        {L"Database or snapshot integrity check failed",L"数据库或快照完整性检查失败"},
        {L"database disk image is malformed",L"历史数据库损坏"},
        {L"identity",L"可靠身份"},
        {L"path-only",L"仅路径匹配"},
        {L"uncertain",L"不确定"}
    };
    for(size_t i=0;i<sizeof(labels)/sizeof(*labels);i++)if(!wcscmp(v,labels[i].key))return ex_word(a,labels[i].zh,v);
    return v;
}
bool hu_init(App *a)
{
    HUI *s=calloc(1,sizeof(*s));if(!s)return false;
    a->history=s;s->owner=a->hwnd;s->selected=SIZE_MAX;s->view=H_SUMMARY;s->shown=-1;
    size_t n=wcslen(a->settingsPath);const wchar_t *slash=wcsrchr(a->settingsPath,L'\\');
    if(!slash || n>=32768 || swprintf(s->database,32768,L"%.*ls\\history.db",(int)(slash-a->settingsPath),a->settingsPath)<0) {
        gui_copy(s->error.text,L"Invalid local database directory",512);s->error.code=14;
    }
    return true;
}
bool hu_saving(App *a){return a->history && (a->history->autosave||(a->history->thread && a->history->work.op==HW_SAVE));}
void hu_cancel(App *a){if(a->history){a->history->autosave=false;if(a->history->cancel)SetEvent(a->history->cancel);}}
static void discard(HistWork *w)
{
    free(w->ids);free(w->dir);hist_grid_free(&w->grid);hist_grid_free(&w->overview);*w=(HistWork){0};
}
void hu_free(App *a)
{
    HUI *s=a->history;if(!s)return;hu_cancel(a);
    if(s->thread){WaitForSingleObject(s->thread,INFINITE);CloseHandle(s->thread);CloseHandle(s->cancel);}
    discard(&s->work);hist_grid_free(&s->grid);hist_grid_free(&s->overview);free(s->ids);free(s->dir);free(s->jump);free(s);a->history=NULL;
}
static void footprint(const wchar_t *file,HistWork *w)
{
    uint64_t bytes=0;const wchar_t *parts[]={L"",L"-wal",L"-shm"};
    wchar_t *path=malloc(32768*sizeof(*path));if(!path)return;
    for(size_t i=0;i<3;i++){
        if(swprintf(path,32768,L"%ls%ls",file,parts[i])<0)goto done;
        WIN32_FILE_ATTRIBUTE_DATA d;
        if(GetFileAttributesExW(path,GetFileExInfoStandard,&d)){
            uint64_t n=((uint64_t)d.nFileSizeHigh<<32)|d.nFileSizeLow;
            if(UINT64_MAX-bytes<n)goto done;
            bytes+=n;
        }else if(GetLastError()!=ERROR_FILE_NOT_FOUND)goto done;
    }
    w->bytes=bytes;w->size_known=true;
done:
    free(path);
}
static DWORD WINAPI run(void *ctx)
{
    HUI *s=ctx;HistWork *w=&s->work;History *h=NULL;HistError *e=&w->error;
    if(w->op==HW_LOAD){
        bool exists=false;if(hist_exists(s->database,&exists,e))goto finished;
        if(!exists){w->size_known=true;goto finished;}
    }
    int rc=hist_open(s->database,w->op!=HW_LOAD && w->op!=HW_CHECK,s->cancel,&h,e);
    if(rc)goto finished;
    HistQuery q={0};q.a=w->a;q.b=w->b;q.limit=8;q.offset=w->offset;q.order=w->sort;
    if(w->op==HW_SAVE){rc=hist_save(h,&w->inventory->data,w->inventory->scope,&w->saved,e);}
    else if(w->op==HW_DELETE)rc=hist_remove(h,w->ids,w->count,e);
    else if(w->op==HW_CLEAR)rc=hist_clear(h,w->cutoff,e);
    else if(w->op==HW_CHECK)rc=hist_integrity(h,e);
    if(!rc && w->op==HW_LOAD){
        q.totals=true;
        if(w->page==6){q.a=w->only;q.path=w->path;q.volume=w->volume;rc=hist_query(h,H_LIST,&q,&w->grid,e);}
        else if(w->page==5 && w->a>0){
            if(w->view==H_TREND){q.limit=48;rc=hist_query(h,H_TREND,&q,&w->grid,e);}
            else if(w->b>0){rc=hist_compare(h,w->a,w->b,e);q.directory=w->dir;q.search=w->search;
                if(!rc)rc=hist_query(h,(HistTable)w->view,&q,&w->grid,e);}
        }
    }
    if(!rc){
        HistQuery all={0};all.limit=64;HistGrid status={0};rc=hist_query(h,H_STATUS,&all,&status,e);
        if(!rc && status.rows && status.cells[0])w->cutoff=_wtoi64(status.cells[0]);else w->cutoff=0;
        hist_grid_free(&status);if(!rc)hist_query(h,H_OVERVIEW,&all,&w->overview,e);
    }
    hist_close(h);footprint(s->database,w);
finished:
    PostMessageW(s->owner,WM_APP+43,0,0);return 0;
}
void hu_request(App *a,int op)
{
    HUI *s=a->history;if(!s||a->closing)return;
    if(s->thread){if(op==HW_LOAD)s->refresh=true;return;}
    if(op==HW_SAVE && (!a->browser->cache.scope||a->browser->cache.stale||a->job.thread||(ex_busy(a)&&a->browser->scan)))return;
    HistWork *w=&s->work;discard(w);w->op=op;w->page=a->page;w->view=s->view;w->a=s->a;w->b=s->b;w->offset=s->offset;
    w->sort=a->page==6?s->listSort:s->sort;w->cutoff=s->cutoff;
    w->only=s->only;gui_copy(w->search,s->search,256);
    gui_copy(w->path,s->path,1024);gui_copy(w->volume,s->volume,100);
    if(s->dir && !(w->dir=_wcsdup(s->dir)))goto failed;
    if(op==HW_DELETE){if(!s->count)return;w->ids=malloc(s->count*sizeof(*w->ids));if(!w->ids)goto failed;
        memcpy(w->ids,s->ids,s->count*sizeof(*w->ids));w->count=s->count;}
    if(op==HW_SAVE)w->inventory=&a->browser->cache;
    s->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);if(s->cancel)s->thread=CreateThread(NULL,0,run,s,0,NULL);
    if(s->thread){s->error=(HistError){0};gui_redraw(a);return;}
failed:
    if(s->cancel)CloseHandle(s->cancel);
    s->cancel=NULL;s->error.code=7;gui_copy(s->error.text,L"Cannot start history task",512);
}
void hu_new_scan(App *a)
{
    HUI *s=a->history;if(!s)return;s->hidden=false;s->lastSaved=0;
    const DsvmAnalysis *d=&a->browser->cache.data;
    if(a->prefs.autoHistory && a->prefs.historyConsent && hist_complete(d) && !a->closing){
        if(s->thread)s->autosave=true;else hu_request(a,HW_SAVE);
    }
}
bool hu_collect(App *a)
{
    HUI *s=a->history;if(!s||!s->thread||s->modal||WaitForSingleObject(s->thread,0)!=WAIT_OBJECT_0)return false;
    CloseHandle(s->thread);CloseHandle(s->cancel);s->thread=s->cancel=NULL;
    HistWork *w=&s->work;s->error=w->error;s->size_known=w->size_known;s->bytes=w->bytes;
    if(!s->error.code){
        s->cutoff=w->cutoff;hist_grid_free(&s->overview);s->overview=w->overview;w->overview=(HistGrid){0};
        if(w->op==HW_SAVE){s->hidden=true;s->lastSaved=w->saved;}
        if(w->op==HW_DELETE||w->op==HW_CLEAR){s->count=0;s->a=s->b=0;s->selected=SIZE_MAX;s->offset=0;}
    }
    if(w->op==HW_LOAD){
        hist_grid_free(&s->grid);s->grid=w->grid;w->grid=(HistGrid){0};s->shown=w->page;s->selected=SIZE_MAX;
    }else{s->lastOp=w->op;if(!s->error.code)s->refresh=true;}
    discard(w);if(!a->closing){
        if(s->autosave){s->autosave=false;hu_request(a,HW_SAVE);}
        else if(s->refresh){s->refresh=false;hu_request(a,HW_LOAD);}
    }
    return true;
}
static bool confirm(App *a,const wchar_t *text)
{
    a->history->modal=true;int answer=gui_message(a,text,L"DSVM",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2);
    a->history->modal=false;return answer==IDYES;
}
static bool privacy(App *a)
{
    if(a->prefs.historyConsent)return true;
    if(!confirm(a,W("保存后，本机未加密的历史数据库将记录文件路径、大小、时间、身份和分类；这些信息不会上传。允许保存？",
        "Save file paths, sizes, timestamps, identities and classifications in the local unencrypted history database? These records stay on this computer.")))return false;
    a->prefs.historyConsent=true;if(!gui_persist(a)){a->prefs.historyConsent=false;return false;}return true;
}
static void pick_id(App *a,int64_t id)
{
    HUI *s=a->history;for(size_t i=0;i<s->count;i++)if(s->ids[i]==id){
        memmove(s->ids+i,s->ids+i+1,(s->count-i-1)*sizeof(id));s->count--;return;}
    if(s->count==s->capacity){size_t n=s->capacity?s->capacity*2:8;int64_t *items=realloc(s->ids,n*sizeof(id));if(!items)return;s->ids=items;s->capacity=n;}
    s->ids[s->count++]=id;
}
static INT_PTR CALLBACK filter(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    App *a=(App *)GetWindowLongPtrW(h,DWLP_USER);
    if(msg==WM_INITDIALOG){a=(App *)lp;SetWindowLongPtrW(h,DWLP_USER,lp);gui_dialog(a,h);SetWindowTextW(h,W("历史筛选","History filters"));
        SetDlgItemTextW(h,131,W("范围包含","Scope contains"));SetDlgItemTextW(h,132,W("盘符根或卷 GUID","Drive root or volume GUID"));
        if(a->page==5){
            SetWindowTextW(h,W("搜索变化","Search changes"));SetDlgItemTextW(h,131,W("路径或事件类型","Path or kind"));
            SetDlgItemTextW(h,132,L"");ShowWindow(GetDlgItem(h,112),SW_HIDE);SendDlgItemMessageW(h,111,EM_SETLIMITTEXT,255,0);
        }
        SetDlgItemTextW(h,111,a->page==5?a->history->search:a->history->path);SetDlgItemTextW(h,112,a->history->volume);SetDlgItemTextW(h,IDCANCEL,tr(a,T_cancel));return TRUE;}
    if(!a)return FALSE;
    if(msg==WM_COMMAND && LOWORD(wp)==IDOK){
        if(a->page==5)GetDlgItemTextW(h,111,a->history->search,256);
        else{a->history->only=0;GetDlgItemTextW(h,111,a->history->path,1024);GetDlgItemTextW(h,112,a->history->volume,100);}EndDialog(h,IDOK);return TRUE;}
    if(msg==WM_COMMAND && LOWORD(wp)==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
void hu_action(App *a,int id)
{
    HUI *s=a->history;if(!s)return;
    if(id==HV_CANCEL){hu_cancel(a);return;}
    if(s->thread)return;
    HistGrid *g=&s->grid;wchar_t **row=s->selected<g->rows?g->cells+s->selected*g->cols:NULL;
    if(id==HV_SAVE){if(privacy(a) && (hist_complete(&a->browser->cache.data) ||
        confirm(a,W("保存明确标记为不完整的快照？","Save this snapshot marked incomplete?"))))hu_request(a,HW_SAVE);}
    else if(id==HV_LATER)s->hidden=true;
    else if(id==HV_AUTO){if(!a->prefs.autoHistory && (!privacy(a) || !confirm(a,W("自动保存以后手动启动且完整完成的扫描？","Automatically save future complete scans that you start?"))))return;
        bool old=a->prefs.autoHistory;a->prefs.autoHistory=!old;if(!gui_persist(a))a->prefs.autoHistory=old;}
    else if(id==HV_INTEGRITY)hu_request(a,HW_CHECK);
    else if(id==HV_FOLDER && s->size_known){wchar_t *dir=_wcsdup(s->database);if(!dir)return;wchar_t *end=wcsrchr(dir,L'\\');if(end){*end=0;ShellExecuteW(a->hwnd,L"explore",dir,NULL,NULL,SW_SHOWNORMAL);}free(dir);}
    else if(id==HV_DELETE||id==HV_CLEAR){
        if(!(id==HV_CLEAR?s->cutoff>0:s->count>0))return;
        wchar_t prompt[240];swprintf(prompt,240,id==HV_CLEAR?W("清空当前全部历史快照（截至 #%lld）？","Clear all current snapshots through #%lld?"):
            W("删除所选的 %lld 条历史快照？","Remove %lld selected snapshots?"),(long long)(id==HV_CLEAR?s->cutoff:(int64_t)s->count));
        if(confirm(a,prompt) && confirm(a,W("最终确认：仅删除 DSVM 数据库中的历史记录。磁盘上的原始文件会保留。继续？",
            "Final confirmation: remove these records from the DSVM database only? Original files on disk will be preserved.")))hu_request(a,id==HV_CLEAR?HW_CLEAR:HW_DELETE);
    }else if(id==HV_BASE||id==HV_NEW){s->pick=id;s->offset=0;gui_action(a,NAV+6);}
    else if(id==HV_CMP){if(a->page==6 && s->count==2){s->a=s->ids[0];s->b=s->ids[1];if(s->a>s->b){int64_t temp=s->a;s->a=s->b;s->b=temp;}}s->view=H_SUMMARY;s->offset=0;gui_action(a,NAV+5);}
    else if(id==HV_FILTER){s->modal=true;INT_PTR result=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(5104),a->hwnd,filter,(LPARAM)a);s->modal=false;
        if(result==IDOK){s->count=0;s->offset=0;hu_request(a,HW_LOAD);}}
    else if(id==HV_RESET){
        if(a->page==6){s->only=0;s->path[0]=s->volume[0]=0;s->count=0;}
        else{s->search[0]=0;free(s->dir);s->dir=NULL;}
        s->selected=SIZE_MAX;s->offset=0;hu_request(a,HW_LOAD);
    }
    else if(id==HV_SORT){if(a->page==6)s->listSort=!s->listSort;else s->sort=(s->sort+1)%3;s->offset=0;hu_request(a,HW_LOAD);}
    else if(id==HV_PREV||id==HV_NEXT){size_t step=a->page==5 && s->view==H_TREND?48:8;if(id==HV_NEXT && g->more)s->offset+=step;
        else if(id==HV_PREV && s->offset>=step)s->offset-=step;else return;
        hu_request(a,HW_LOAD);}
    else if(id>=HV_SUM && id<=HV_GRAPH){s->view=id==HV_SUM?H_SUMMARY:id==HV_FILES?H_EVENTS:id==HV_RANK?H_DIRS:H_TREND;
        free(s->dir);s->dir=NULL;s->offset=0;hu_request(a,HW_LOAD);}
    else if(id==HV_METRIC)s->metric=(s->metric+1)%5;
    else if(id==HV_DRILL && row && s->view==H_DIRS){free(s->dir);s->dir=_wcsdup(row[1]);if(s->dir){s->view=H_EVENTS;s->offset=0;hu_request(a,HW_LOAD);}}
    else if(id==HV_JUMP && row && s->view==H_DIRS && !ex_busy(a) && !a->job.thread){
        wchar_t *copy=_wcsdup(ex_path(row[0]));if(copy){free(a->browser->scope);a->browser->scope=copy;gui_action(a,NAV+1);
            a->banner=T_welcomeText;gui_copy(a->notice,W("已填入历史路径，尚未核验当前位置。","Historical path selected. Its current location is unverified."),1024);}
    }else if(id==HV_INFO && row){
        size_t n=1;for(size_t i=0;i<g->cols;i++)n+=wcslen(history_label(a,g->names[i]))+wcslen(history_label(a,row[i]?row[i]:L"unknown"))+4;
        wchar_t *info=calloc(n,sizeof(*info));if(info){size_t off=0;for(size_t i=0;i<g->cols;i++)off+=(size_t)swprintf(info+off,n-off,L"%ls: %ls\n",history_label(a,g->names[i]),history_label(a,row[i]?row[i]:L"unknown"));
            gui_message(a,info,W("历史元数据","Historical metadata"),MB_OK);free(info);}
    }else if(id>=HV_ROWS && id<HV_ROWS+8 && (size_t)(id-HV_ROWS)<g->rows){s->selected=(size_t)(id-HV_ROWS);
        if(a->page==6){int64_t snapshot=_wtoi64(g->cells[s->selected*g->cols]);
            if(s->pick){if(s->pick==HV_BASE)s->a=snapshot;else s->b=snapshot;s->pick=0;s->offset=0;gui_action(a,NAV+5);}
            else pick_id(a,snapshot);}}
    else if(id==HV_REFRESH)hu_request(a,HW_LOAD);
    gui_redraw(a);
}
