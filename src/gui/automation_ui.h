#ifndef DSVM_AUTOMATION_UI_H
#define DSVM_AUTOMATION_UI_H
#include "history_ui.h"
#include "dsvm/automation.h"
enum {AM_OPEN=1500,AM_DISKS,AM_LOG,AM_SYSTEM,AM_BACK,AM_NEW,AM_PREV,AM_NEXT,AM_PAUSE,
      AM_ICON,AM_MIN,AM_CLOSE,AM_START,AM_LOGIN,AM_SHOW,AM_QUIT,AM_STATUS,
      AM_EDIT=1550,AM_TOGGLE=1560,AM_REMOVE=1570,AM_RUN=1580,AM_CANCEL=1590,
      AM_CARD=1600,AM_VOLUME=1630,AM_OFFLINE=1660};
#define AM_CALLBACK (WM_APP+60)
#define AM_BATCH 6
typedef struct Automation {
    AuModel model;
    wchar_t path[32768],rules[32768],filter[64];
    HANDLE owner,thread;
    AuWork work;
    UINT created;
    unsigned page,offset,rows[AM_BATCH];
    bool open,failed,paused,modal,tray,hidden,quit,custom,reset,slowTimer;
    int startup;
    AuTime now;
    ULONGLONG tick,refresh,notify,redraw;
} Automation;
bool am_init(App *);
bool am_collect(App *,bool);
void am_cancel(App *,AuTask *);
void am_stop(App *);
void am_release(App *);
bool am_save(App *);
bool am_lock(App *,bool);
void am_unlock(App *);
bool am_edit(App *,AuTask *);
bool am_monitor(App *,const wchar_t *,const wchar_t *);
int am_draw(Canvas *,int,int,int);
void am_card(Canvas *,int,int,int,int);
void am_action(App *,int);
const wchar_t *am_state(App *,unsigned);
const wchar_t *am_health(App *,const AuMonitor *);
void am_tray(App *,bool);
bool am_hide(App *,unsigned);
void am_shell(App *,LPARAM);
unsigned am_notify(App *,const wchar_t *,bool);
int am_link(const wchar_t *,const wchar_t *,int);
int am_startup(int);
#endif
