#include "hub.h"
#include "semantic_ui.h"
#include "product.h"
#define COBJMACROS
#include "automation_ui.h"
#include "cleanup_ui.h"
#include <shobjidl.h>
#include <commdlg.h>
#include <dbt.h>
#include <string.h>
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
static UINT window_dpi(HWND hwnd)
{
    typedef UINT (WINAPI *Query)(HWND);
    HMODULE user=GetModuleHandleW(L"user32.dll");
    FARPROC raw=user?GetProcAddress(user,"GetDpiForWindow"):NULL;
    Query query=NULL;memcpy(&query,&raw,sizeof(query));return query?query(hwnd):96;
}
void gui_redraw(App *a) {InvalidateRect(a->hwnd,NULL,FALSE);}
void gui_scroll(App *a,int pos)
{
    if (pos<0) pos=0;
    if (pos>a->scrollMax) pos=a->scrollMax;
    if (a->scroll!=pos) {if(a->product)a->product->hover=false;a->scroll=pos;a->hot=-1;gui_redraw(a);}
}
static void reset_page(App *a)
{
    a->scroll=0;a->hot=a->pressed=a->focus=-1;gui_redraw(a);
}
static void notice(App *a,TextId id,DWORD code)
{
    a->banner=id;a->notice[0]=0;
    if (code) swprintf(a->notice,1024,L"%ls  (%lu)",tr(a,id),code);
    gui_redraw(a);
}
bool gui_persist(App *a)
{
    if (!settings_save(a)) {
        DWORD code=GetLastError();
        notice(a,T_saveError,code ? code : ERROR_WRITE_FAULT);
        return false;
    }
    if (a->banner==T_saveError) {a->banner=-1;a->notice[0]=0;gui_redraw(a);}
    return true;
}
static void scope_edit(App *a);
bool gui_prompt(App *a,int slot,const wchar_t *path)
{
    if (a->closing || a->dialog || ex_busy(a) || a->job.thread || slot<0 || slot>=26 || !a->present[slot] || !a->volumes[slot].accessible) return false;
    if (!path || _wcsnicmp(path,a->volumes[slot].root,3)) {notice(a,T_wrongVolume,0);return false;}
    wchar_t *copy=_wcsdup(path);
    if (!copy) {notice(a,T_scanError,ERROR_OUTOFMEMORY);return false;}
    free(a->pending);a->pending=copy;a->selected=slot;a->dialog=D_SCAN;
    memcpy(a->pendingGuid,a->volumes[slot].guid,sizeof(a->pendingGuid));
    reset_page(a);scope_edit(a);a->focus=DISMISS_DIALOG;return true;
}
static void pick_folder(App *a,int k)
{
    IFileOpenDialog *dlg=NULL;IShellItem *root=NULL,*item=NULL;
    HRESULT hr=CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void **)&dlg);
    if (SUCCEEDED(hr)) {
        DWORD flags=0;hr=IFileOpenDialog_GetOptions(dlg,&flags);
        if (SUCCEEDED(hr)) hr=IFileOpenDialog_SetOptions(dlg,flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT|FOS_PATHMUSTEXIST);
        if (SUCCEEDED(hr)) hr=SHCreateItemFromParsingName(a->volumes[k].root,NULL,&IID_IShellItem,(void **)&root);
        if (SUCCEEDED(hr)) hr=IFileOpenDialog_SetFolder(dlg,root);
        if (SUCCEEDED(hr)) hr=IFileOpenDialog_Show(dlg,a->hwnd);
        if (SUCCEEDED(hr)) hr=IFileOpenDialog_GetResult(dlg,&item);
        PWSTR path=NULL;
        if (SUCCEEDED(hr)) hr=IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path);
        if (SUCCEEDED(hr)) gui_prompt(a,k,path);
        CoTaskMemFree(path);
    }
    if (item) IShellItem_Release(item);
    if (root) IShellItem_Release(root);
    if (dlg) IFileOpenDialog_Release(dlg);
    if (FAILED(hr) && hr!=HRESULT_FROM_WIN32(ERROR_CANCELLED)) notice(a,T_scanError,(DWORD)hr);
}
static void scope_edit(App *a)
{
    if (a->dialog!=D_SCAN) {
        if (a->scopeEdit) DestroyWindow(a->scopeEdit);
        a->scopeEdit=NULL;return;
    }
    if (!a->scopeEdit) {
        a->scopeEdit=CreateWindowExW(0,L"EDIT",a->pending,
            WS_CHILD|WS_VISIBLE|ES_READONLY|ES_AUTOHSCROLL,0,0,0,0,a->hwnd,(HMENU)(INT_PTR)410,
            GetModuleHandleW(NULL),NULL);
    }
    if (a->scopeEdit) {
        RECT r;GetClientRect(a->hwnd,&r);
        SendMessageW(a->scopeEdit,WM_SETFONT,(WPARAM)a->fonts[F_BODY],FALSE);
        SetWindowPos(a->scopeEdit,NULL,gui_scale(a,42),gui_scale(a,98-a->scroll),
            r.right-gui_scale(a,84),gui_scale(a,23),SWP_NOACTIVATE|SWP_NOZORDER);
    }
}
static void close_when_ready(App *a)
{
    a->closing=true;sm_cancel(a);recent_close(a);rp_cancel(a);im_cancel(a);am_stop(a);a->refreshing=false;a->dialog=D_NONE;job_cancel(a);ex_cancel(a);hu_cancel(a);cu_ui_cancel(a);
    if (!recent_busy(a) && !sm_busy(a) && !a->job.thread && !ex_busy(a) && !a->history->thread && !cu_ui_busy(a) && !a->automation->thread && !im_busy(a) && !a->report && !a->enumeration.thread) DestroyWindow(a->hwnd);
    else {a->banner=T_closing;a->notice[0]=0;gui_redraw(a);}
}
bool gui_direct(App *a,int slot,const wchar_t *root)
{
    if(a->page || a->closing || a->dialog)return false;
    SetLastError(ERROR_BUSY);
    if(job_start(a,slot,root)){
        a->detail=-1;a->view=0;a->display=(Snapshot){0};a->displayMs=0;a->banner=-1;
        gui_redraw(a);return true;
    }
    DWORD e=GetLastError();
    if(e==ERROR_BUSY){
        a->banner=T_scanError;
        gui_copy(a->notice,recent_busy(a)?recent_state(a):ex_word(a,L"已有任务正在运行，请稍后重试",L"A task is running. Try again when it finishes."),1024);
    }else notice(a,e==ERROR_MEDIA_CHANGED?T_deviceChanged:T_scanError,0);
    gui_redraw(a);return false;
}
void gui_dispatch(App *a,int id)
{
    if (a->closing) return;
    if (a->dialog) {
        if (id==DISMISS_DIALOG) {a->automation->quit=false;a->dialog=D_NONE;free(a->pending);a->pending=NULL;reset_page(a);}
        else if (id==CONFIRM && a->dialog==D_EXIT) close_when_ready(a);
        else if (id==CONFIRM && a->dialog==D_SCAN) {
            a->dialog=D_NONE;
            if (!a->present[a->selected] || _wcsicmp(a->pendingGuid,a->volumes[a->selected].guid)) notice(a,T_deviceChanged,0);
            else if (job_start(a,a->selected,a->pending)) {a->job.insights=!a->prefs.skipInsights;a->showPath=false;a->page=0;a->detail=a->selected;a->view=0;a->banner=-1;}
            else notice(a,T_scanError,GetLastError());
            free(a->pending);a->pending=NULL;reset_page(a);
        }
        if (!a->closing) {scope_edit(a);SetFocus(a->hwnd);}
        return;
    }
    if(rc_dispatch(a,id))return;
    if(id==ACK_RESULTS){a->prefs.privacySeen=true;gui_persist(a);gui_redraw(a);return;}
    if(id>=SM_OPEN&&id<SM_END){sm_action(a,id);return;}
    if(id>=PR_TASKS){pr_action(a,id);return;}
    if((id>=NAV && id<NAV+8) || (id>=AM_OPEN && id<=AM_SYSTEM) || id==AM_STATUS){
        if(a->product->first){a->product->first=false;gui_persist(a);}
        a->product->panel=a->product->previous=0;a->indexes->open=false;
    }
    if(id>=IM_OPEN && id<IM_END){im_action(a,id);return;}
    if(id>=AM_OPEN && id<AM_OFFLINE+AM_BATCH){am_action(a,id);return;}
    if (id>=NAV && id<NAV+8) {a->indexes->open=false;a->automation->open=false;a->page=id-NAV;a->detail=-1;reset_page(a);a->focus=id;recent_visit(a,false);ex_query(a);a->history->offset=0;if(a->page==0||a->page>=5)hu_request(a,HW_LOAD);return;}
    if(id>=HV_REFRESH && id<HV_ROWS+8){hu_action(a,id);return;}
    if (id==DISMISS) {a->banner=-1;a->notice[0]=0;reset_page(a);return;}
    if(a->hub.drawer==RC_OPTIONS&&(id==SOLID_LIGHT||id==SOLID_DARK||id==THEME+1||id==THEME+2)){
        a->prefs.standard=id==SOLID_LIGHT||id==SOLID_DARK;
        a->prefs.theme=a->prefs.standard?id-SOLID_LIGHT+1:id-THEME;
        theme_apply(a);gui_persist(a);gui_redraw(a);return;
    }
    if (a->page==0) {
        if (id==REFRESH) volume_start(a);
        else if (id==BACK) {a->detail=-1;reset_page(a);}
        else if (id==USE_VIEW || id==FORMAT_VIEW) a->view=id==FORMAT_VIEW;
        else if(id>=CARD_USAGE && id<CARD_USAGE+26)a->view=0;
        else if(id>=CARD_FORMAT && id<CARD_FORMAT+26)a->view=1;
        else if (id==CANCEL_SCAN) job_cancel(a);
        else if(id==LIVE_PATH)a->showPath=!a->showPath;
        else if (id>=SCAN && id<SCAN+26) {
            int slot=id-SCAN;
            if(gui_direct(a,slot,a->volumes[slot].root))a->job.insights=!a->prefs.skipInsights;
        }
        else if (id>=FOLDER && id<FOLDER+26 && !a->job.thread && a->present[id-FOLDER]) pick_folder(a,id-FOLDER);
        else if (id>=DETAILS && id<DETAILS+26) {a->detail=id-DETAILS;reset_page(a);}
        gui_redraw(a);return;
    }
    if (a->page>=1 && a->page<=3) {ex_action(a,id);return;}
    if (a->page==4) {cu_ui_action(a,id);return;}
    if (a->page!=7) return;
    if(id>=PREF_TAB && id<PREF_TAB+3){a->settingsTab=id-PREF_TAB;reset_page(a);return;}
    if(id==AUTO_INSIGHTS){
        a->prefs.skipInsights=!a->prefs.skipInsights;
        if(!gui_persist(a))a->prefs.skipInsights=!a->prefs.skipInsights;
        else if(a->prefs.skipInsights){
            if(a->browser)a->browser->cache.insightsPending=a->browser->parked.insightsPending=false;
            if(sm_background(a))sm_cancel(a);
        }
        gui_redraw(a);return;
    }
    if(id==SAVE_RESULTS && !recent_busy(a)){
        a->prefs.noResults=!a->prefs.noResults;a->prefs.privacySeen=true;
        if(!gui_persist(a))a->prefs.noResults=!a->prefs.noResults;
        else if(!a->prefs.noResults)recent_init(a);
        gui_redraw(a);return;
    }
    if(id==ERASE_RESULTS && !recent_busy(a)){
        if(gui_message(a,ex_word(a,L"清除本机保存的最近结果？历史快照和快速扫描记录将保留。",L"Clear saved results on this PC? History and quick scan records will be kept."),
            L"DSVM",MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)==IDYES)recent_clear(a);
        gui_redraw(a);return;
    }
    if(id==THEME)a->prefs.theme=a->prefs.theme?0:(a->theme.dark?2:1);
    else if (id==THEME+1 || id==THEME+2){a->prefs.theme=id-THEME;a->prefs.standard=false;}
    else if (id==SOLID_LIGHT || id==SOLID_DARK){a->prefs.theme=id-SOLID_LIGHT+1;a->prefs.standard=true;}
    else if (id==ACCENT) a->prefs.custom=0;
    else if (id==ACCENT+1) {
        static COLORREF swatches[16];
        CHOOSECOLORW cc={0};cc.lStructSize=sizeof(cc);cc.hwndOwner=a->hwnd;cc.rgbResult=a->prefs.accent;
        cc.lpCustColors=swatches;cc.Flags=CC_FULLOPEN|CC_RGBINIT;
        if (!ChooseColorW(&cc)) return;
        a->prefs.custom=1;a->prefs.accent=cc.rgbResult;
    } else if (id>=LANG && id<LANG+3) {a->prefs.language=id-LANG;fonts_update(a);if (!language_load(a)) notice(a,T_localeError,0);}
    else if (id>=UNITS && id<UNITS+2) a->prefs.binary=id-UNITS;
    else if (id>=WELCOME && id<WELCOME+2) a->prefs.welcome=id-WELCOME;
    else if (id>=REMEMBER && id<REMEMBER+2) a->prefs.remember=id-REMEMBER;
    else return;
    theme_apply(a);gui_persist(a);gui_redraw(a);
}
static void update_hover(App *a,int id)
{
    if (id!=a->hot) {
        int old=a->hot;a->hot=id;
        if(a->page==1 && a->browser && !ex_busy(a) && !a->product->panel){
            Projection *p=a->browser->pages;
            ViewRequest *v=a->browser->views;
            if(p->laidOut && (v->map || v->mixed)){
                RECT caption={gui_scale(a,p->area.left),gui_scale(a,p->area.bottom-a->scroll),
                    gui_scale(a,p->area.right),gui_scale(a,p->area.bottom+34-a->scroll)};
                InvalidateRect(a->hwnd,&caption,FALSE);
            }
            for(size_t j=0;j<a->hitCount;j++){
                Hit *h=a->hits+j;
                if(h->id==old || h->id==id || (v->mixed && ((h->id>=EX_ROW && h->id<EX_ROW+EX_BATCH) ||
                    (h->id>=EX_TILE && h->id<EX_TILE+EX_TILES))))InvalidateRect(a->hwnd,&h->rect,FALSE);
            }
        }else if(a->product->panel)gui_redraw(a);
        else for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==id || a->hits[i].id==old){
            RECT bounds=a->hits[i].rect;InflateRect(&bounds,3,3);InvalidateRect(a->hwnd,&bounds,FALSE);
        }
    }
}
static int hit_test(App *a,int x,int y)
{
    POINT pt={x,y};
    if(!a->dialog&&a->hub.drawer){
        if(x<gui_scale(a,rc_drawer_left(a)))return RC_CLOSE;
        if(y<gui_scale(a,73)){
            for(size_t k=0;k<a->hitCount;k++)if(a->hits[k].id==RC_CLOSE&&PtInRect(&a->hits[k].rect,pt))return RC_CLOSE;
            return -1;
        }
    }
    if(!a->hub.drawer&&!a->dialog && x<gui_scale(a,rail_width(a))){
        for(size_t i=a->hitCount;i--;){
            Hit h=a->hits[i];if((h.id==PR_TASKS || h.id==RC_QUICK || (h.id>=NAV && h.id<NAV+8)) && PtInRect(&h.rect,pt))return h.id;
        }
        return -1;
    }
    for (size_t i=0;i<a->hitCount;i++) if (a->hits[i].enabled && PtInRect(&a->hits[i].rect,pt)) return a->hits[i].id;
    return -1;
}
static void tab(App *a,bool backwards)
{
    int n=(int)a->hitCount;
    if (!n) return;
    int index=backwards?0:-1;
    for (int i=0;i<n;i++) if (a->hits[i].id==a->focus) index=i;
    for(int i=0;i<n;i++) {
        index=(index+(backwards?n-1:1))%n;
        Hit h=a->hits[index];if (!h.enabled) continue;
        a->focus=h.id;
        if(a->hub.drawer){
            if(h.id!=RC_CLOSE){
                int top=MulDiv(h.rect.top,96,(int)a->dpi),bottom=MulDiv(h.rect.bottom,96,(int)a->dpi);
                if(top<74)a->hub.drawerScroll+=top-85;
                else if(bottom>a->height)a->hub.drawerScroll+=bottom-a->height+9;
                rc_wheel(a,0);
            }
            gui_redraw(a);break;
        }
        rail_to(a,h.id==PR_TASKS || h.id==RC_QUICK || (h.id>=NAV && h.id<NAV+8));
        if (h.id<NAV || h.id>=NAV+8) {
            int top=MulDiv(h.rect.top,96,(int)a->dpi),bottom=MulDiv(h.rect.bottom,96,(int)a->dpi);
            if (top<0) gui_scroll(a,a->scroll+top-12);
            else if (bottom>a->height-24) gui_scroll(a,a->scroll+bottom-a->height+33);
        }
        gui_redraw(a);break;
    }
}
static void remember_bounds(App *a)
{
    if (!a->initialized || !a->prefs.remember || IsIconic(a->hwnd)) return;
    a->prefs.maximized=IsZoomed(a->hwnd)!=0;
    if (!a->prefs.maximized) GetWindowRect(a->hwnd,&a->prefs.bounds);
}
static LRESULT CALLBACK window_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp)
{
    App *a=(App *)GetWindowLongPtrW(hwnd,GWLP_USERDATA);
    if (msg==WM_NCCREATE) {
        a=(App *)((CREATESTRUCTW *)lp)->lpCreateParams;a->hwnd=hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,(LONG_PTR)a);
    }
    if (!a) return DefWindowProcW(hwnd,msg,wp,lp);
    if(a->automation && a->automation->created && msg==a->automation->created){
        a->automation->tray=false;am_tray(a,false);return 0;
    }
    switch(msg) {
        case AM_CALLBACK:am_shell(a,lp);return 0;
        case WM_TIMECHANGE:case WM_POWERBROADCAST:
            if(a->automation && (msg==WM_TIMECHANGE || wp==PBT_APMRESUMEAUTOMATIC || wp==PBT_APMRESUMESUSPEND))
                a->automation->reset=true;
            return TRUE;
        case WM_CREATE:
            a->product=calloc(1,sizeof(Product));if(!a->product)return -1;
            if(a->prefs.welcome && GetFileAttributesW(a->settingsPath)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND){
                a->product->first=true;a->banner=-1;
            }
            if (!im_init(a) || !ex_init(a) || !hu_init(a) || !am_init(a)) return -1;
            a->dpi=window_dpi(hwnd);fonts_update(a);theme_apply(a);
            if (!SetTimer(hwnd,1,100,NULL)) return -1;
            volume_start(a);return 0;
        case WM_MEASUREITEM:case WM_DRAWITEM:
            if(gui_menu(a,msg,lp))return TRUE;
            break;
        case WM_PAINT: {PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);gui_paint(a,dc);EndPaint(hwnd,&ps);rc_sync_edit(a);return 0;}
        case WM_APP+95:rc_wheel(a,0);return 0;
        case WM_COMMAND:
            if(a->hub.edit&&(HWND)lp==a->hub.edit&&HIWORD(wp)==EN_CHANGE){rc_search_change(a);return 0;}
            break;
        case WM_CTLCOLOREDIT:
            if((HWND)lp==a->hub.edit){SetTextColor((HDC)wp,a->theme.ink);SetBkColor((HDC)wp,a->theme.surface);SetDCBrushColor((HDC)wp,a->theme.surface);return (LRESULT)GetStockObject(DC_BRUSH);}
            break;
        case WM_ERASEBKGND:return 1;
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:
        case WM_DWMCOLORIZATIONCOLORCHANGED:case WM_DWMCOMPOSITIONCHANGED:
            if(msg==WM_SETTINGCHANGE && a->automation && lp && !_wcsicmp((const wchar_t *)lp,L"TimeZoneInformation"))a->automation->reset=true;
            theme_apply(a);
            if(!a->prefs.language)fonts_update(a);
            if (!a->prefs.language && !language_load(a)) notice(a,T_localeError,0);
            gui_redraw(a);return 0;
        case WM_DEVICECHANGE:
            if ((wp==DBT_DEVNODES_CHANGED || wp==DBT_DEVICEARRIVAL || wp==DBT_DEVICEREMOVECOMPLETE) && !a->closing) {recent_invalidate(a);ex_mark_stale(a);volume_start(a);}
            return 0;
        case CU_NOTIFY:
            if(a->cleanup)InterlockedExchange(&a->cleanup->queued,0);
            if(cu_ui_collect(a) || a->page==4)gui_redraw(a);
            return 0;
        case WM_APP+43:
        case SM_NOTIFY:
        case EX_NOTIFY:
            if(a->browser) InterlockedExchange(&a->browser->queued,0);
            /* A completion message may precede the thread exit; the timer also collects. */
            /* fall through */
        case WM_TIMER: {
            if(msg==WM_TIMER && wp==74){gui_layers_free(a);return 0;}
            if(!a->automation || !a->history || !a->product)return 0;
            bool sampled=volume_collect(a),changed=sampled;changed=sm_poll(a)||changed;changed=job_collect(a)||changed;changed=ex_collect(a)||changed;changed=hu_collect(a)||changed;changed=cu_ui_collect(a)||changed;
            changed=rp_collect(a)||changed;changed=recent_poll(a)||changed;
            changed=sm_auto_poll(a)||changed;
            if(a->product->panel==PR_TASKS && !a->automation->slowTimer && GetTickCount64()-a->product->last>=250){
                a->product->last=GetTickCount64();changed=true;
            }
            changed=im_collect(a)||changed;changed=am_collect(a,sampled)||changed;
            bool idle=!recent_busy(a) && !sm_busy(a) && !a->job.thread && !ex_busy(a) && !a->history->thread && !cu_ui_busy(a) &&
                      !a->automation->thread && !im_busy(a) && !a->report && !a->enumeration.thread;
            if(a->automation->slowTimer!=idle && SetTimer(hwnd,1,idle?1000:100,NULL))
                a->automation->slowTimer=idle;
            if (a->closing && idle) {DestroyWindow(hwnd);return 0;}
            if (changed || (msg==EX_NOTIFY && a->page>=1 && a->page<=3) || (a->job.thread && a->page==0 && (a->detail<0 || a->detail==a->job.slot))) gui_redraw(a);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO *mm=(MINMAXINFO *)lp;UINT dpi=a->dpi?a->dpi:96;
            mm->ptMinTrackSize=(POINT){MulDiv(540,dpi,96),MulDiv(490,dpi,96)};return 0;
        }
        case WM_DPICHANGED: {
            a->dpi=HIWORD(wp);fonts_update(a);RECT r=*(RECT *)lp;
            SetWindowPos(hwnd,NULL,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
            gui_redraw(a);return 0;
        }
        case WM_CTLCOLORSTATIC:
            if ((HWND)lp==a->scopeEdit) {SetTextColor((HDC)wp,a->theme.ink);SetBkColor((HDC)wp,a->theme.surface);SetDCBrushColor((HDC)wp,a->theme.surface);return (LRESULT)GetStockObject(DC_BRUSH);}
            break;
        case WM_SIZE:case WM_MOVE:if(msg==WM_SIZE && wp==SIZE_MINIMIZED && am_hide(a,AU_MINIMIZE))return 0;
            if (a->scopeEdit) scope_edit(a);
            remember_bounds(a);gui_redraw(a);return 0;
        case WM_VSCROLL: {
            if(a->hub.drawer)return 0;
            SCROLLINFO si={0};si.cbSize=sizeof(si);si.fMask=SIF_TRACKPOS;GetScrollInfo(hwnd,SB_VERT,&si);
            switch(LOWORD(wp)) {
                case SB_THUMBTRACK:case SB_THUMBPOSITION:gui_scroll(a,si.nTrackPos);break;
                case SB_LINEUP:gui_scroll(a,a->scroll-36);break;case SB_LINEDOWN:gui_scroll(a,a->scroll+36);break;
                case SB_PAGEUP:gui_scroll(a,a->scroll-a->height+48);break;case SB_PAGEDOWN:gui_scroll(a,a->scroll+a->height-48);break;
            }
            return 0;
        }
        case WM_MOUSEWHEEL:if(rc_wheel(a,GET_WHEEL_DELTA_WPARAM(wp)))return 0;if(sm_wheel(a,GET_WHEEL_DELTA_WPARAM(wp)))return 0;gui_scroll(a,a->scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(wp),60,WHEEL_DELTA));return 0;
        case WM_MOUSEHOVER:
            a->product->hover=true;a->product->point=(POINT){GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};gui_redraw(a);return 0;
        case WM_MOUSEMOVE: {
            if(!a->hub.drawer&&sm_track(a,msg,GET_Y_LPARAM(lp)))return 0;
            rail_to(a,!a->dialog && GET_X_LPARAM(lp)<gui_scale(a,rail_width(a)));
            a->product->keyHint=false;
            if(a->product->hover){a->product->hover=false;gui_redraw(a);}
            int id=hit_test(a,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
            update_hover(a,id);
            TRACKMOUSEEVENT e={sizeof(e),TME_LEAVE|TME_HOVER,hwnd,1001};TrackMouseEvent(&e);
            SetCursor(LoadCursorW(NULL,id>=0?IDC_HAND:IDC_ARROW));return 0;
        }
        case WM_MOUSELEAVE:
            rail_to(a,false);
            if(a->product->hover)gui_redraw(a);
            a->product->hover=false;update_hover(a,-1);return 0;
        case WM_CONTEXTMENU: {
            if(a->hub.drawer)return 0;
            POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};int id=a->focus;
            if(pt.x==-1 && pt.y==-1){
                for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==id){pt.x=a->hits[i].rect.left;pt.y=a->hits[i].rect.bottom;break;}
                ClientToScreen(hwnd,&pt);
            }else{POINT local=pt;ScreenToClient(hwnd,&local);id=hit_test(a,local.x,local.y);}
            pr_context(a,pt,id);return 0;
        }
        case WM_LBUTTONDBLCLK:{
            int id=hit_test(a,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));
            if(a->page==1 && ((id>=EX_ROW && id<EX_ROW+EX_BATCH)||(id>=EX_TILE && id<EX_TILE+EX_TILES-1))){
                if(ex_select(a,id))gui_action(a,id);
                return 0;
            }
        }
        /* fall through */
        case WM_LBUTTONDOWN:
            a->product->hover=false;
            a->pressed=a->focus=hit_test(a,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));SetFocus(hwnd);
            if(!a->hub.drawer&&sm_track(a,msg,GET_Y_LPARAM(lp)))return 0;
            if (a->pressed>=0) SetCapture(hwnd);
            gui_redraw(a);return 0;
        case WM_LBUTTONUP: {
            if(!a->hub.drawer&&sm_track(a,msg,GET_Y_LPARAM(lp)))return 0;
            int id=a->pressed;a->pressed=-1;
            if (GetCapture()==hwnd) ReleaseCapture();
            if (id>=0 && id==hit_test(a,GET_X_LPARAM(lp),GET_Y_LPARAM(lp))) {
                if(!ex_select(a,id))gui_action(a,id);
            }
            else gui_redraw(a);
            return 0;
        }
        case WM_CAPTURECHANGED:sm_track(a,msg,0);a->pressed=-1;return 0;
        case WM_XBUTTONUP:
            if(a->hub.drawer){rc_close(a);return TRUE;}
            trail_go(a,GET_XBUTTON_WPARAM(wp)==XBUTTON2);return TRUE;
        case WM_SYSKEYDOWN:
            if(a->hub.drawer&&wp==VK_LEFT){rc_close(a);return 0;}
            if((wp==VK_LEFT || wp==VK_RIGHT) && (lp&(1L<<29)) && pr_key(a,wp,false,true))return 0;
            break;
        case WM_KEYDOWN:
            if(wp==VK_F1 && advanced_hint(a,a->focus)){
                for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==a->focus){
                    RECT r=a->hits[i].rect;a->product->point=(POINT){r.left,r.bottom};break;
                }
                a->product->keyHint=a->product->hover=true;gui_redraw(a);return 0;
            }
            a->product->keyHint=false;a->product->hover=false;gui_redraw(a);
            if(rc_key(a,wp,(GetKeyState(VK_CONTROL)&0x8000)!=0))return 0;
            if(!a->hub.drawer&&pr_key(a,wp,(GetKeyState(VK_CONTROL)&0x8000)!=0,false))return 0;
            if (wp==VK_TAB || wp==VK_DOWN || wp==VK_UP || wp==VK_RIGHT || wp==VK_LEFT)
                tab(a,wp==VK_UP||wp==VK_LEFT||(wp==VK_TAB&&(GetKeyState(VK_SHIFT)&0x8000)));
            else if (wp==VK_SPACE || wp==VK_RETURN) {if (!(lp&(1L<<30))) gui_action(a,a->focus);}
            else if (wp==VK_ESCAPE) {if (a->dialog) gui_action(a,DISMISS_DIALOG);else if (a->detail>=0) gui_action(a,BACK);}
            else if (wp==VK_NEXT || wp==VK_PRIOR) gui_scroll(a,a->scroll+(wp==VK_NEXT?1:-1)*(a->height-48));
            else break;
            return 0;
        case WM_CLOSE:
            rc_close(a);
            if (a->closing || !a->automation || !a->history || !a->product) return 0;
            if(am_hide(a,AU_CLOSE))return 0;
            if (sm_busy(a) || a->report || im_busy(a) || a->automation->thread || a->job.thread || ex_busy(a) || hu_saving(a) || cu_ui_busy(a)) {a->dialog=D_EXIT;reset_page(a);a->focus=DISMISS_DIALOG;}
            else close_when_ready(a);
            return 0;
        case WM_DESTROY:
            sm_free(a);gui_layers_free(a);
            if(a->product && a->product->clock){CloseHandle(a->product->clock);a->product->clock=NULL;}
            recent_release(a);rp_release(a);am_release(a);cu_ui_release(a);KillTimer(hwnd,1);remember_bounds(a);
            if (a->initialized && !settings_save(a)) OutputDebugStringW(L"DSVM: settings write failed on close\n");
            fonts_free(a);PostQuitMessage(0);return 0;
        case WM_NCDESTROY:SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
static int clamp(int v,int lo,int hi) {if (v<lo) v=lo;return v>hi?hi:v;}
HWND gui_create(App *a,HINSTANCE instance,const wchar_t *settingsFile)
{
    a->dpi=96;a->detail=a->selected=a->focus=a->pressed=a->hot=a->banner=-1;
    a->customSettings=settingsFile!=NULL;
    bool paths=gui_paths(a,settingsFile);
    if(!paths)return NULL;
    const wchar_t *leaf=wcsrchr(a->settingsPath,L'\\');
    if(leaf && (!_wcsnicmp(leaf+1,L"results.db",10)||!_wcsnicmp(leaf+1,L"index.db",8)||!_wcsicmp(leaf+1,L"automation.dat")||!_wcsicmp(leaf+1,L"history.db")||!_wcsicmp(leaf+1,L"history.db-wal")||!_wcsicmp(leaf+1,L"history.db-shm")||!_wcsicmp(leaf+1,L"history.db-journal")))return NULL;
    bool loaded=settings_load(a),language=language_load(a);
    if (!paths || !loaded) a->banner=T_recovered;
    else if (!language) a->banner=T_localeError;

    WNDCLASSEXW wc={0};wc.style=CS_DBLCLKS;wc.cbSize=sizeof(wc);wc.hInstance=instance;wc.lpfnWndProc=window_proc;
    wc.lpszClassName=L"DSVM.StorageOverview";wc.hCursor=LoadCursorW(NULL,IDC_ARROW);
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(101));wc.hIconSm=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED);
    if (!RegisterClassExW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return NULL;
    RECT saved=a->prefs.bounds;
    MONITORINFO mi={0};mi.cbSize=sizeof(mi);
    bool restore=a->prefs.remember && saved.right>saved.left && saved.bottom>saved.top;
    HMONITOR monitor=restore?MonitorFromRect(&saved,MONITOR_DEFAULTTONEAREST):MonitorFromPoint((POINT){0,0},MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoW(monitor,&mi)) return NULL;
    RECT work=mi.rcWork;int aw=work.right-work.left,ah=work.bottom-work.top;
    HDC dc=GetDC(NULL);int dpi=dc?GetDeviceCaps(dc,LOGPIXELSX):96;if (dc) ReleaseDC(NULL,dc);
    int w=restore?saved.right-saved.left:MulDiv(1160,dpi,96);
    int h=restore?saved.bottom-saved.top:MulDiv(800,dpi,96);
    w=clamp(w,MulDiv(540,dpi,96),aw);h=clamp(h,MulDiv(490,dpi,96),ah);
    int x=restore?clamp(saved.left,work.left,work.right-w):work.left+(aw-w)/2;
    int y=restore?clamp(saved.top,work.top,work.bottom-h):work.top+(ah-h)/2;
    HWND hwnd=CreateWindowExW(0,wc.lpszClassName,gui_product_title(a),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        x,y,w,h,NULL,NULL,instance,a);
    if (hwnd){a->initialized=true;recent_init(a);}
    return hwnd;
}
