#ifndef DSVM_PRODUCT_H
#define DSVM_PRODUCT_H
#include "report.h"
enum {PR_TASKS=1900,PR_GUIDE,PR_ABOUT,PR_CLOSE,PR_EXPORT,PR_CANCEL=1920,PR_DRIVE=2000,PR_RESULT=2200,
      PR_LOCATION=2400,PR_SELECT,PR_NAME,PR_PATH,PR_INFO,PR_FOLDER,PR_GROUP,PR_SCOPE};
enum {PJ_VOLUME,PJ_BROWSER,PJ_CLEAN,PJ_INDEX,PJ_HISTORY,PJ_AUTO,PJ_REPORT,PJ_SEM,PJ_COUNT};
typedef struct Product {
    int panel,previous,scroll;
    ULONGLONG start[PJ_COUNT],last;
    struct Place *prev[48],*next[48];
    int prevCount,nextCount,rail,railTarget,railStart;
    double railAt,nextFrame,frameInterval;
    HANDLE clock;
    bool hover,first,travel,keyHint;
    POINT point;
    wchar_t hint[32768];
} Product;
void gui_dispatch(App *,int);
bool trail_go(App *,bool);
void trail_free(App *);
int rail_width(const App *);
void rail_to(App *,bool);
double gui_now(void);
void rail_step(App *);
const wchar_t *advanced_hint(App *,int);
void pr_action(App *,int);
bool pr_key(App *,WPARAM,bool,bool);
void pr_context(App *,POINT,int);
bool pr_command(App *,int,int);
int pr_draw(Canvas *,int,int,int);
void pr_icon(Canvas *,int,int,int);
void pr_hint(Canvas *);
void pr_summary(Canvas *,int);
void pr_stop(App *,int);
const wchar_t *pr_subtitle(App *);
const wchar_t *phase_text(App *,DsvmPhase);
#endif
