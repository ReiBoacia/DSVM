#include "gui.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <string.h>

/* Keep keyboard, accessibility and native selection semantics. Only paint
   the closed button/combo face. The native list receives WM_CTLCOLORLISTBOX. */
static void fill(HDC dc,RECT *r,COLORREF color)
{
    SetDCBrushColor(dc,color);FillRect(dc,r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static LRESULT CALLBACK face(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data)
{
    App *a=(App *)data;
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,face,id);
    if(m==WM_MOUSEMOVE && !GetPropW(h,L"DSVM.Hot")){
        TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,h,0};TrackMouseEvent(&track);
        SetPropW(h,L"DSVM.Hot",(HANDLE)1);InvalidateRect(h,NULL,FALSE);
    }
    if(m==WM_MOUSELEAVE || m==WM_NCDESTROY){RemovePropW(h,L"DSVM.Hot");if(m==WM_MOUSELEAVE)InvalidateRect(h,NULL,FALSE);}
    if(m==WM_ERASEBKGND)return 1;
    if(m==WM_PAINT || m==WM_PRINTCLIENT){
        PAINTSTRUCT ps;HDC dc=m==WM_PAINT?BeginPaint(h,&ps):(HDC)w;
        int saved=SaveDC(dc);RECT r;GetClientRect(h,&r);
        int t=GetWindowLongW(h,GWL_STYLE)&BS_TYPEMASK;
        bool box=id==1 && (t==BS_AUTOCHECKBOX || t==BS_CHECKBOX || t==BS_AUTORADIOBUTTON);
        bool check=box && SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;
        bool primary=id==1 && (GetDlgCtrlID(h)==IDOK || t==BS_DEFPUSHBUTTON);
        bool enabled=IsWindowEnabled(h),hover=GetPropW(h,L"DSVM.Hot")!=NULL;
        Theme *pal=&a->theme;
        fill(dc,&r,pal->surface);
        COLORREF ink=enabled?pal->ink:pal->muted;
        int pad=gui_scale(a,7);
        if(box){
            int size=gui_scale(a,15),top=(r.bottom-size)/2;
            RECT mark={0,top,size,top+size};fill(dc,&mark,check?pal->accent:pal->line);
            InflateRect(&mark,-2,-2);fill(dc,&mark,check?pal->accent:pal->raised);
            if(check){InflateRect(&mark,-size/5,-size/5);fill(dc,&mark,pal->accentInk);}
            r.left+=size+pad;
        }else{
            SelectObject(dc,GetStockObject(DC_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
            SetDCPenColor(dc,hover?pal->accent:pal->line);
            SetDCBrushColor(dc,!enabled?pal->surface:primary?pal->accent:hover?pal->selected:pal->raised);
            RoundRect(dc,0,0,r.right,r.bottom,pad,pad);
            if(primary && enabled)ink=pal->accentInk;
        }
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ink);
        SelectObject(dc,(HFONT)SendMessageW(h,WM_GETFONT,0,0));
        wchar_t text[512]={0};GetWindowTextW(h,text,512);
        if(id==2){
            RECT arrow=r;arrow.right-=pad;DrawTextW(dc,L"⌄",-1,&arrow,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
            r.left+=pad;r.right-=pad*3;
        }
        DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|(box || id==2?DT_LEFT:DT_CENTER));
        if(h==GetFocus()){InflateRect(&r,-3,-3);DrawFocusRect(dc,&r);}
        RestoreDC(dc,saved);if(m==WM_PAINT)EndPaint(h,&ps);return 0;
    }
    LRESULT result=DefSubclassProc(h,m,w,l);
    if(m==WM_SETFOCUS || m==WM_KILLFOCUS || m==BM_SETCHECK || m==CB_SETCURSEL ||
       m==WM_ENABLE || m==WM_SETTEXT || m==WM_LBUTTONUP)InvalidateRect(h,NULL,FALSE);
    return result;
}
static BOOL CALLBACK skin_child(HWND h,LPARAM ctx)
{
    App *a=(App *)ctx;wchar_t cls[40];GetClassNameW(h,cls,40);
    int style=GetWindowLongW(h,GWL_STYLE);
    if(!_wcsicmp(cls,L"Button") && (style&BS_TYPEMASK)!=BS_GROUPBOX)SetWindowSubclass(h,face,1,(DWORD_PTR)a);
    if(!_wcsicmp(cls,L"ComboBox") && (style&3)==CBS_DROPDOWNLIST)SetWindowSubclass(h,face,2,(DWORD_PTR)a);
    if(!_wcsicmp(cls,L"SysTreeView32")){
        TreeView_SetTextColor(h,a->theme.ink);TreeView_SetBkColor(h,a->theme.surface);
    }
    if(!_wcsicmp(cls,L"Edit") || !_wcsicmp(cls,L"ListBox") || !_wcsicmp(cls,L"ComboBox") ||
       !_wcsicmp(cls,L"SysTreeView32"))SetWindowTheme(h,a->theme.dark?L"DarkMode_Explorer":L"Explorer",NULL);
    return TRUE;
}
static LRESULT CALLBACK dialog_proc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data)
{
    App *a=(App *)data;
    if(m==WM_NCDESTROY)RemoveWindowSubclass(h,dialog_proc,id);
    if(m>=WM_CTLCOLOREDIT && m<=WM_CTLCOLORSTATIC){
        COLORREF bg=(m==WM_CTLCOLOREDIT || m==WM_CTLCOLORLISTBOX)?a->theme.raised:a->theme.surface;
        SetTextColor((HDC)w,a->theme.ink);SetBkColor((HDC)w,bg);SetDCBrushColor((HDC)w,bg);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    if(m==WM_ERASEBKGND){
        RECT r;GetClientRect(h,&r);fill((HDC)w,&r,a->theme.surface);return 1;
    }
    return DefSubclassProc(h,m,w,l);
}
void gui_dialog(App *a,HWND h)
{
    if(!a || a->theme.contrast)return;
    BOOL dark=a->theme.dark;DwmSetWindowAttribute(h,20,&dark,sizeof(dark));
    SetWindowSubclass(h,dialog_proc,92,(DWORD_PTR)a);
    EnumChildWindows(h,skin_child,(LPARAM)a);
}
/* Only the modal box owned by this UI thread, never OS pickers. */
static App *owner;
static LRESULT CALLBACK boxed(int code,WPARAM w,LPARAM l)
{
    if(code==HCBT_ACTIVATE && owner && GetWindow((HWND)w,GW_OWNER)==owner->hwnd){
        wchar_t cls[32];GetClassNameW((HWND)w,cls,32);
        if(!wcscmp(cls,L"#32770"))gui_dialog(owner,(HWND)w);
    }
    return CallNextHookEx(NULL,code,w,l);
}
int gui_message(App *a,const wchar_t *body,const wchar_t *title,UINT flags)
{
    App *prev=owner;owner=a;
    HHOOK hook=SetWindowsHookExW(WH_CBT,boxed,NULL,GetCurrentThreadId());
    int result=MessageBoxW(a->hwnd,body,title,flags);
    if(hook)UnhookWindowsHookEx(hook);
    owner=prev;return result;
}
bool gui_menu(App *a,UINT m,LPARAM l)
{
    if(m==WM_MEASUREITEM){
        MEASUREITEMSTRUCT *measure=(MEASUREITEMSTRUCT *)l;
        if(!measure || measure->CtlType!=ODT_MENU)return false;
        measure->itemHeight=gui_scale(a,33);measure->itemWidth=gui_scale(a,236);return true;
    }
    DRAWITEMSTRUCT *draw=(DRAWITEMSTRUCT *)l;
    if(!draw || draw->CtlType!=ODT_MENU || !draw->itemData)return false;
    RECT rc=draw->rcItem;HDC dc=draw->hDC;int saved=SaveDC(dc);
    fill(dc,&rc,(draw->itemState&ODS_SELECTED)?a->theme.selected:a->theme.surface);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,(draw->itemState&ODS_DISABLED)?a->theme.muted:a->theme.ink);
    SelectObject(dc,a->fonts[F_BODY]);rc.left+=gui_scale(a,12);rc.right-=gui_scale(a,10);
    DrawTextW(dc,(const wchar_t *)draw->itemData,-1,&rc,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    RestoreDC(dc,saved);return true;
}
