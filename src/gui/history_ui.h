#ifndef DSVM_HISTORY_UI_H
#define DSVM_HISTORY_UI_H
#include "explorer.h"
#include "dsvm/history.h"
enum {HV_REFRESH=900,HV_SAVE,HV_LATER,HV_CANCEL,HV_AUTO,HV_INTEGRITY,HV_FOLDER,HV_CLEAR,HV_DELETE,HV_BASE,HV_NEW,HV_CMP,HV_FILTER,HV_SORT,HV_PREV,HV_NEXT,HV_INFO,HV_SUM,HV_FILES,HV_RANK,HV_GRAPH,HV_METRIC,HV_DRILL,HV_JUMP,HV_RESET,HV_ROWS=950};
enum {HW_INIT=1,HW_LOAD,HW_SAVE,HW_DELETE,HW_CLEAR,HW_CHECK};
enum {HV_LIST_PAGE=6,HV_COMPARE_PAGE=5};
typedef struct {
    int op,page,view,sort;size_t offset;
    int64_t a,b,cutoff,*ids,saved;size_t count;
    int64_t only;
    wchar_t search[256],path[1024],volume[100],*dir;
    const Inventory *inventory;
    HistGrid grid,overview;HistError error;uint64_t bytes;bool size_known;
} HistWork;
typedef struct HUI {
    HWND owner;HANDLE thread,cancel;wchar_t database[32768];
    HistWork work;HistGrid grid,overview;HistError error;
    int shown,view,sort,listSort,metric,lastOp,pick;size_t offset,selected;
    int64_t a,b,cutoff,*ids,lastSaved;size_t count,capacity;
    int64_t only;
    wchar_t search[256],path[1024],volume[100],*dir,*jump;
    uint64_t bytes;bool size_known,refresh,autosave,hidden,modal;
} HUI;
const wchar_t *history_label(App *,const wchar_t *);
bool hu_init(App *);
void hu_request(App *,int);
bool hu_collect(App *);
void hu_cancel(App *);
void hu_free(App *);
bool hu_saving(App *);
void hu_new_scan(App *);
void hu_action(App *,int);
int hu_draw(Canvas *,int,int,int);
int hu_savebar(Canvas *,int,int,int);
void hu_overview(Canvas *,int,int,int,int);
#endif
