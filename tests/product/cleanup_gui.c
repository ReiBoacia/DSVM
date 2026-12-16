#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "cleanup_ui.h"
#include "fixture.h"
#include <stdio.h>

static HWND owner;
static bool inspected,english;
static BOOL CALLBACK inspect_popup(HWND popup,LPARAM data)
{
    (void)data;
    wchar_t cls[64];
    if(GetWindow(popup,GW_OWNER)!=owner || !GetClassNameW(popup,cls,64) || wcscmp(cls,L"#32770"))return TRUE;
    wchar_t text[4096];
    for(HWND h=GetWindow(popup,GW_CHILD);h;h=GetWindow(h,GW_HWNDNEXT)){
        if(GetWindowTextW(h,text,ARRAYSIZE(text)) && wcsstr(text,L"system.user-temp") &&
           wcsstr(text,english?L"Matched by":L"识别依据") && wcsstr(text,english?L"Known allocation":L"已知分配") &&
           wcsstr(text,english?L"Impact":L"影响") && wcsstr(text,english?L"Storage settings":L"存储设置"))inspected=true;
    }
    PostMessageW(popup,WM_CLOSE,0,0);
    return FALSE;
}
static void CALLBACK inspect_detail(HWND w,UINT msg,UINT_PTR id,DWORD time)
{
    (void)msg;(void)time;
    if(!EnumThreadWindows(GetCurrentThreadId(),inspect_popup,0))KillTimer(w,id);
}
static bool has(App *a,int id)
{
    HDC dc=GetDC(a->hwnd);gui_paint(a,dc);ReleaseDC(a->hwnd,dc);
    for(size_t i=0;i<a->hitCount;i++)if(a->hits[i].id==id && a->hits[i].enabled)return true;
    return false;
}
int cleanup_gui_case(App *a,Fixture *f,const wchar_t *which)
{
    (void)f;
    gui_action(a,NAV+4);CHECK(has(a,RC_TOOLS));gui_action(a,RC_TOOLS);
    CHECK(has(a,CU_SCOPE) && has(a,CU_SCOPE+1) && !has(a,CU_SCOPE+2) && has(a,CU_STORAGE));
    CleanupPage *p=a->cleanup;CHECK(p && !p->completed && !p->thread);
    bool apps=!wcscmp(which,L"cleanup-groups");
    bool closing=!wcscmp(which,L"cleanup-close");
    bool cancel=!wcscmp(which,L"cleanup-cancel");
    if(apps){
        gui_action(a,CU_SCOPE+1);
        CHECK(!has(a,CU_STORAGE) && p->scope==CU_APPLICATIONS);
    }
    if(p->scope==CU_ALL)gui_action(a,CU_SCOPE); /* exercise the Windows-only filter */
    gui_action(a,CU_START);CHECK(p->thread);
    HANDLE first=p->thread;gui_action(a,CU_START);CHECK(p->thread==first);
    if(closing){
        SendMessageW(a->hwnd,WM_CLOSE,0,0);CHECK(a->dialog==D_EXIT);
        gui_action(a,CONFIRM);
    }else{
        if(cancel)gui_action(a,CU_CANCEL);
        gui_action(a,NAV+7);
    }
    ULONGLONG limit=GetTickCount64()+15000;
    while(IsWindow(a->hwnd) && (cu_ui_busy(a) || closing) && GetTickCount64()<limit){
        MSG msg;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE))if(msg.message!=WM_QUIT){TranslateMessage(&msg);DispatchMessageW(&msg);}
        Sleep(2);
    }
    CHECK(!cu_ui_busy(a));
    if(closing){CHECK(!IsWindow(a->hwnd) && !a->cleanup);return 0;}
    CHECK(p->completed && !p->result.error && a->page==7);
    if(cancel){CHECK(p->result.cancelled && p->total.incomplete);return 0;}
    gui_action(a,NAV+4);CHECK(has(a,RC_TOOLS));gui_action(a,RC_TOOLS);
    if(apps){
        CHECK(!has(a,CU_DETAIL));
        for(int g=CU_EDGE;g<=CU_FIREFOX;g++){
            CHECK(has(a,CU_EXPAND+g));gui_action(a,CU_EXPAND+g);
            CHECK(has(a,CU_DETAIL) && p->visible_count && !has(a,CU_STORAGE));
            for(size_t k=0;k<p->visible_count;k++)CHECK((int)p->result.items[p->visible[k]].rule.group==g);
            gui_action(a,CU_EXPAND+g);CHECK(!has(a,CU_DETAIL));
        }
        gui_action(a,CU_SCOPE);CHECK(!p->completed && !p->result.count && has(a,CU_STORAGE));
    }else{
        CHECK(has(a,CU_DETAIL) && p->visible_count==6 && p->result.count==6);
        CuCandidate *c=p->result.items;CHECK(!wcscmp(c->rule.id,L"system.user-temp"));
        printf("measurement %llu %llu %llu %llu %d\n",c->totals.files,c->totals.logical,c->totals.allocated,c->totals.unknown,c->totals.incomplete);
        if(!wcscmp(which,L"cleanup-settings")){
            owner=a->hwnd;
            for(int lang=1;lang<=2;lang++){
                inspected=false;english=lang==2;a->prefs.language=lang;a->prefs.theme=lang;
                CHECK(language_load(a));theme_apply(a);
                CHECK(a->theme.dark==english && has(a,CU_STORAGE));
                UINT_PTR timer=SetTimer(owner,71,50,inspect_detail);CHECK(timer);
                gui_action(a,CU_DETAIL);KillTimer(owner,timer);
                CHECK(inspected);
            }
        }
    }
    return 0;
}
