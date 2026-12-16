#ifndef DSVM_EXPLORER_H
#define DSVM_EXPLORER_H
#include "gui.h"
enum { EX_SCOPE=500, EX_SCAN, EX_FILTER, EX_CANCEL, EX_UP, EX_TREE, EX_MAP, EX_METRIC,
       EX_PREV, EX_NEXT, EX_CRUMB, EX_BACK, EX_DETAILS, EX_MIX, EX_SORT_NAME, EX_SORT_SIZE, EX_SORT_TIME, EX_PICK, EX_TAIL, EX_PARENT, EX_LIST, EX_MORE, EX_PRECISE, EX_KIND=530,EX_LIMIT=542, EX_ROW=600, EX_ENTER=630, EX_TILE=700 };
#define EX_NOTIFY (WM_APP+42)
#define EX_BATCH 12
#define EX_TILES 48
typedef struct {
    wchar_t size[64], search[256], extension[80], format[180], within[32768], since[16], limit[32];
    wchar_t maximumText[64],until[16],usage[180];
    uint64_t minimum,maximum,after,before;
    size_t top;
    int sort;
    bool asc, allocated;
} ViewFilter;
typedef enum {ROW_DIR, ROW_FILE, ROW_GROUP} RowKind;
typedef struct {
    size_t index;
    RowKind kind;
    const wchar_t *name,*path;
    uint64_t logical, allocated, modified, files, key;
    size_t format;
    bool known;
} ViewRow;
typedef struct {ViewRow row; uint64_t weight; size_t combined;} Tile;
typedef struct {
    ViewRow *rows;
    size_t count, matched, capacity, offset, directFiles, directDirs, zeros, unknown;
    Tile tiles[EX_TILES]; size_t tilesCount;
    size_t tilePos[EX_TILES], selection, tailFirst;
    uint64_t denominator, areaBytes, matchedBytes, redundantBytes;
    RECT area, rects[EX_TILES]; bool laidOut, exactLayout;
    size_t shown, groupedFirst;
    Tile grouped;
    DWORD error; bool ready;
} Projection;
typedef struct {size_t child,sibling,begin,end,ordinal; uint64_t files,weak;} Branch;
typedef struct Inventory {
    DsvmAnalysis data; Branch *branches; size_t first,*groupOf,*children;
    wchar_t *scope; SYSTEMTIME at; Snapshot status;
    bool verified, stale, restored, insightsPending;
    Summary *cards;
    RcTop *tops; /* Borrow paths only until ex_inventory_free. */
    LONG *owners; /* Shared immutable analysis. Explorer projections remain private. */
} Inventory;
typedef struct {
    int page; size_t directory, group;
    ViewFilter filter; bool map, allocationMap, relative, mixed, expanded, exact;
} ViewRequest;
typedef struct Browser {
    HWND hwnd; HANDLE thread,event; SRWLOCK lock; ULONGLONG tick;
    bool scan,modal,invalidated,runInsights; int origin,resume;size_t resumeOffset,resumeSelection;
    volatile LONG queued;
    wchar_t *scope,*runScope; wchar_t rules[32768];
    Inventory cache, incoming, parked;
    IxRequest index;
    Snapshot status;
    ViewRequest request, views[3]; Projection result, pages[3];
} Browser;
const wchar_t *ex_word(const App *,const wchar_t *,const wchar_t *);
const wchar_t *ex_path(const wchar_t *);
const wchar_t *ex_leaf(const wchar_t *);
uint64_t ex_time(FILETIME);
void ex_date(uint64_t,wchar_t *,size_t);
bool ex_date_filter(const wchar_t *,uint64_t *);
void ex_projection_free(Projection *);
DWORD ex_project(Browser *,const Inventory *,const ViewRequest *,Projection *);
DWORD ex_index(Inventory *);
const DsvmVolume *ex_volume(const Inventory *,const wchar_t *);
void ex_arrange(Projection *,RECT,bool);
uint64_t ex_basis(const Inventory *,const ViewRequest *,const Projection *,const ViewRow *);
COLORREF ex_color(const Theme *,const Inventory *,const ViewRow *);
bool ex_directory_known(const Inventory *,size_t);
void ex_inventory_free(Inventory *);
void ex_data_release(DsvmAnalysis *,LONG **);
bool ex_data_share(DsvmAnalysis *,LONG **,const DsvmAnalysis *,LONG **);
bool ex_init(App *);
bool ex_busy(const App *);
void ex_release(App *);
bool ex_collect(App *);
void ex_query(App *);
void ex_cancel(App *);
bool ex_scan(App *);
void ex_action(App *,int);
bool ex_select(App *,int);
int ex_draw(Canvas *,int,int,int);
void ex_controls(App *,int);
void ex_locate(HWND,const ViewRow *,int);
void ex_details(App *,const ViewRow *);
void ex_tree(App *,bool);
void ex_mark_stale(App *);
bool ex_restore(App *,const wchar_t *);
DWORD summary_build(Inventory *);
void summary_observe(App *,const Inventory *);
void ex_take_overview(App *,Inventory *);
bool ex_copy(HWND,const wchar_t *);
void ex_layout(const Tile *,size_t,RECT *,RECT);
#endif
