#include "automation_ui.h"
#include <shellapi.h>
#include <objbase.h>
#ifdef _MSC_VER
_Use_decl_annotations_
#endif
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR command,int show)
{
    (void)previous;(void)command;
    HRESULT hr=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return 1;
    int count=0;wchar_t **args=CommandLineToArgvW(GetCommandLineW(),&count);
    bool valid=args && (count==1 || (count==3 && !wcscmp(args[1],L"--settings")));
    App *a=valid?calloc(1,sizeof(*a)):NULL;
    HWND hwnd=a?gui_create(a,instance,count==3?args[2]:NULL):NULL;
    if (args) LocalFree(args);
    int status=valid?1:2;
    if (hwnd) {
        hu_request(a,HW_INIT);
        if(!am_hide(a,AU_HIDDEN))ShowWindow(hwnd,a->prefs.remember&&a->prefs.maximized?SW_MAXIMIZE:show);
        UpdateWindow(hwnd);
        MSG msg;BOOL got;
        while ((got=gui_next(a,&msg))>0) {
            if (a->scopeEdit && msg.hwnd==a->scopeEdit && msg.message==WM_KEYDOWN &&
                (msg.wParam==VK_TAB || msg.wParam==VK_ESCAPE || msg.wParam==VK_RETURN)) {
                SetFocus(hwnd);SendMessageW(hwnd,WM_KEYDOWN,msg.wParam,msg.lParam);continue;
            }
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        status=got<0?1:(int)msg.wParam;
    }
    if (a) {task_release(a);free(a->pending);free(a);}
    CoUninitialize();return status;
}
