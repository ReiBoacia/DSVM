#ifndef DSVM_CLEANUP_UI_H
#define DSVM_CLEANUP_UI_H
#include "explorer.h"
#include "dsvm/cleanup.h"
enum { CU_SCOPE=1200, CU_START=1210, CU_CANCEL, CU_PREV, CU_NEXT, CU_STORAGE,CU_UNIFIED,
       CU_EXPAND=1220, CU_DETAIL=1250 };
#define CU_NOTIFY (WM_APP+56)
typedef struct CleanupPage {
    CuResult result;
    struct CachePlan *plan;
    CuOptions options;
    CuTotals total,groups[CU_GROUPS];
    size_t offset,visible[6],visible_count,group_count[CU_GROUPS];
    unsigned scope;
    CuGroup expanded;
    HANDLE thread,cancel;
    HWND window;
    volatile LONG64 observed;
    LONG progress,queued;
    bool completed,restored,handling,retired;
    SYSTEMTIME at;
    wchar_t *ruleText;
    wchar_t config[32768];
} CleanupPage;
int cu_ui_draw(Canvas *,int,int,int);
void cu_ui_action(App *,int);
bool cu_ui_collect(App *);
void cu_ui_cancel(App *);
void recent_rules_free(CleanupPage *);
void cu_ui_release(App *);
bool cu_ui_busy(const App *);
#endif
