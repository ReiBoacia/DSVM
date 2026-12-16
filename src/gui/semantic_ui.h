#ifndef DSVM_SEMANTIC_UI_H
#define DSVM_SEMANTIC_UI_H
#include "product.h"
#include "dsvm/semantic.h"
#define SM_NOTIFY (WM_APP+86)
#define SM_MAX_ROWS 160
enum {SM_OPEN=2600, SM_PICK,SM_START, SM_CANCEL,SM_SEARCH,SM_RESET,
      SM_PREV,SM_NEXT,SM_ORDER,SM_INFO,SM_SUMMARY,SM_CLEAR,SM_NAME,
      SM_TREE,SM_FILE_DEEP,SM_DIR_DEEP,SM_CHARGE,SM_BACK,SM_USE_CACHE,SM_RESULTS,
      SM_MODE=2620,SM_FILTER=2630,SM_DIM=2640,SM_CARD=2650,SM_DIR=2660,
      SM_DIR_APPS,SM_DIR_USES,SM_DIR_TYPES,SM_DIR_INFO,SM_TREE_DEEP,SM_REVIEW,
      SM_TRACK,SM_APPS,SM_OVERVIEW,SM_EXPORT,SM_APP_RANK,SM_GAME_RANK,SM_RANK_ALL,SM_RECHECK,
      SM_ROW=2680,SM_END=SM_ROW+SM_MAX_ROWS};
enum {SM_ALL,SM_KNOWN,SM_UNKNOWN,SM_CONFLICT,SM_MEMBER,SM_MODEL,SM_NFILTER};
enum {SM_FILES,SM_GROUPS,SM_TYPES,SM_USES,SM_PROGRAMS,SM_STORES,SM_OWNERS,SM_MODULES,SM_DETAILS,SM_ATTRIBUTION,SM_NDIM};
typedef struct {uint64_t bytes;uint32_t index;const wchar_t *name;} SmRank;
typedef struct {
    DsvmAnalysis inventory;
    DsvmSemantic result;
    RcLedger ledger;
    RcSlices *pending[26];
    uint64_t generation;
    wchar_t *scope;
    LONG *owners;
    Inventory *browse;
    ULONGLONG scan_ms,total_ms;
    bool partial,ready,borrowed;
    bool focus_file,focus_dir;
    uint32_t focus;
} SmSet;
typedef struct {
    int filter,role;
    uint32_t rcCard,drive,format;
    wchar_t term[180];
    uint32_t group,type,app,platform,directory,owner,module,detail,attribution; /* optional keys + 1 */
    int dimension;
    bool by_name,charge;
} SmFilter;
typedef struct {
    uint64_t bytes,files,known;
    uint32_t key,group,platform;
    const wchar_t *title;
} SmBucket;
typedef struct {
    SmFilter spec;
    uint32_t *ids;
    SmBucket *buckets;
    size_t count,files;
    uint64_t bytes,alias,unknown;
} SmView;
typedef struct SemPanel {
    HANDLE thread,stop;
    HWND hwnd;
    SRWLOCK state_lock;
    DsvmTaskProgress scan;
    SemProgress progress;
    bool identifying,searching,ascending,more,zh,prior,dragging;
    bool has_kb,has_so,has_lrm,cancelling,background,cpuOnly;
    DWORD result_code,error;
    ULONGLONG start,last;
    wchar_t *scope;
    size_t picked,offset,shown;
    int track_y,track_h,thumb_h,grab,wheel;
    SemMode mode;
    SmSet display,incoming;
    SmView view,next;
    SmFilter previous;
} SemPanel;
bool sm_busy(const App *);
bool sm_active(const App *);
void sm_cancel(App *);
void sm_free(App *);
bool sm_poll(App *);
bool sm_auto_poll(App *);
bool sm_background(const App *);
int sm_progress_line(Canvas *,int,int,int);
void sm_action(App *,int);
bool sm_key(App *,WPARAM,bool,bool);
int sm_draw(Canvas *,int,int,int);
bool sm_choose(App *,wchar_t **);
bool sm_find(App *,SmFilter *);
void sm_details(App *,uint32_t);
void sm_status(App *,DsvmTaskProgress *,SemProgress *,bool *);
uint32_t sm_id(const SemPanel *,size_t);
const wchar_t *sm_mode(const App *,unsigned);
const wchar_t *sm_origin(const App *,unsigned);
const wchar_t *sm_filter(const App *,unsigned);
const wchar_t *sm_dimension(const App *,unsigned);
const wchar_t *sm_bucket(const DsvmSemantic *,int,unsigned,bool);
bool sm_previous(const App *);
bool sm_same(const App *);
bool sm_can_use(const App *);
bool sm_hint(const App *,const ViewRow *,wchar_t *,size_t);
int sm_overview(Canvas *,int,int,int);
int sm_directory(Canvas *,int,int,int);
DWORD sm_filter_rows(SemPanel *);
bool sm_wheel(App *,int);
bool sm_scroll_band(const App *,RECT *);
void gui_paint_region(App *,HDC,const RECT *,bool);
bool sm_track(App *,UINT,int);
void sm_focus(App *,bool,uint32_t);
#endif
