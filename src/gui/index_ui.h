#ifndef DSVM_INDEX_UI_H
#define DSVM_INDEX_UI_H
#include "automation_ui.h"
#define IM_BATCH 5
enum { IM_OPEN=1800,IM_BACK,IM_TOGGLE,IM_REFRESH,IM_NEXT,IM_PREV,IM_CANCEL,
    IM_MODE=1810,IM_DAYS=1820,IM_REBUILD=1830,IM_REMOVE=1840,IM_END=1850 };
typedef struct IndexUI {
    wchar_t db[32768],rules[32768];
    bool open;
    IxPage list,incoming;
    size_t offset,item;
    HANDLE thread,cancel;
    IxRequest request;
    IxReport last;
    SRWLOCK lock;DsvmTaskProgress progress;
    int operation,result,error;
} IndexUI;
bool im_init(App *);
bool im_busy(App *);
void im_free(App *);
void im_cancel(App *);
bool im_collect(App *);
IxRequest im_request(App *,HANDLE);
bool im_start(App *,int,size_t);
void im_action(App *,int);
int im_draw(Canvas *,int,int,int);
int im_modes(Canvas *,int,int,int,const IxReport *,bool);
#endif
