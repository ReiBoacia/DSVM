#ifndef DSVM_GUI_H
#define DSVM_GUI_H
#include "dsvm/index.h"
#include "hardware.h"
#include "hub_types.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* Fixed-size UI buffers are always terminated. Preserve the source for
   operations, shortening only display fields such as live paths. */
static inline void gui_copy(wchar_t *out,const wchar_t *src,size_t cap)
{
    if(!cap)return;
    size_t i=0;
    if(src)while(i+1<cap && src[i]){out[i]=src[i];++i;}
    if(i && out[i-1]>=0xd800 && out[i-1]<=0xdbff)--i;
    out[i]=0;
}
typedef enum {
#define GUI_STRING(id, key, fallback) T_##id,
#include "strings.def"
#undef GUI_STRING
    T_COUNT
} TextId;
typedef struct {
    int theme, language, custom, binary, welcome, remember;
    COLORREF accent;
    RECT bounds;
    bool maximized,autoHistory,historyConsent,indexed;
    unsigned scanMode,verifyDays;
    bool standard,noResults,privacySeen,skipInsights,cpuOnly;
} Settings;
typedef struct {
    COLORREF base, surface, raised, line, ink, muted, accent, accentInk, selected;
    bool dark, contrast, mica;
    HRESULT backdrop, frame, title, corner, queried;
    int actual;
} Theme;
typedef struct {
    DsvmTaskProgress counts;
    uint64_t reference;
    wchar_t path[1024], issuePath[1024];
    DWORD code;
} Snapshot;
typedef struct {
    wchar_t *scope;
    bool verified,restored;
    DsvmPhase phase;
    Snapshot last;
    uint64_t allocated, unknown, elapsed;
    DsvmCategory *usage, *format;
    size_t usages, formats;
    SYSTEMTIME at;
    IxReport index;
} Summary;
typedef struct {
    HANDLE thread, cancel;
    SRWLOCK lock;
    Snapshot live;
    Summary result;
    IxRequest index;
    struct Inventory *inventory;
    SYSTEMTIME at;
    wchar_t guid[64], rules[32768];
    ULONGLONG start, lastTick;
    int slot;
    bool insights;
} ScanJob;
typedef struct {
    DsvmVolume list[26];
    DiskSet devices[26];
    size_t count;
    DWORD error;
    HANDLE thread;
} VolumeJob;
typedef struct {int id; RECT rect; bool enabled;} Hit;
typedef struct {
    HWND hwnd, scopeEdit;
    struct Report *report;
    struct Product *product;
    struct Recent *recent;
    uint64_t resultBytes;
    DWORD resultError;
    bool catalogRead,hasResults,resultOffline,resultClosing;
    ULONGLONG resultDeadline;
    struct Automation *automation;
    struct IndexUI *indexes;
    HANDLE scanGate;
    bool customSettings;
    struct Browser *browser;
    struct SemPanel *sem;
    struct HUI *history;
    struct CleanupPage *cleanup;
    UINT dpi;
    int page, detail, view, scroll, scrollMax, focus, hot, pressed;
    int dialog, selected, banner;
    bool closing, refreshing, initialized, showPath;
    wchar_t *pending;
    wchar_t pendingGuid[64];
    wchar_t baseDir[32768], settingsPath[32768], strings[T_COUNT][180], notice[1024];
    Settings prefs;
    Theme theme;
    RcUi hub;
    DsvmVolume volumes[26];
    DiskSet hardware[26];
    int settingsTab;
    bool present[26];
    Summary results[26];
    FILETIME sampled;
    VolumeJob enumeration;
    ScanJob job;
    Snapshot display;
    ULONGLONG displayMs;
    DWORD volumeError;
    struct Backing *backing;
    HFONT fonts[6];
    Hit hits[576];
    size_t hitCount;
    int contentHeight, width, height;
} App;
enum { NAV=100, REFRESH=120, DISMISS, BACK, CONFIRM, DISMISS_DIALOG, CANCEL_SCAN,
       USE_VIEW, FORMAT_VIEW, THEME=150, ACCENT=154, LANG=158, UNITS=162, WELCOME=165,
       REMEMBER=168, SCAN=200, FOLDER=230, DETAILS=260 };
enum { SOLID_LIGHT=175,SOLID_DARK,SAVE_RESULTS,ERASE_RESULTS,ACK_RESULTS,AUTO_INSIGHTS,LIVE_PATH=298, PREF_TAB=300, CARD_USAGE=320, CARD_FORMAT=350 };
enum { D_NONE, D_SCAN, D_EXIT };
enum { F_BODY, F_SMALL, F_SUBTITLE, F_TITLE, F_METRIC, F_ICON };
const wchar_t *tr(const App *, TextId);
const wchar_t *category(const App *, const wchar_t *);
bool gui_paths(App *, const wchar_t *);
bool settings_load(App *);
bool settings_save(App *);
bool gui_persist(App *);
const wchar_t *gui_product_title(const App *);
bool language_load(App *);
bool theme_apply(App *);
bool theme_material(App *,bool available);
bool theme_palette(App *,bool available,bool contrast);
void fonts_update(App *);
void fonts_free(App *);
bool recent_busy(const App *);
void recent_init(App *);
void recent_visit(App *,bool);
void recent_save(App *,bool);
void recent_clear(App *);
bool recent_poll(App *);
void recent_release(App *);
void recent_invalidate(App *);
void recent_close(App *);
const wchar_t *recent_state(const App *);
void summary_free(Summary *);
bool job_start(App *, int, const wchar_t *);
void job_cancel(App *);
bool job_collect(App *);
void volume_start(App *);
bool volume_collect(App *);
void task_release(App *);
bool gui_direct(App *,int,const wchar_t *);
bool gui_prompt(App *, int, const wchar_t *);
void gui_dialog(App *,HWND);
int gui_message(App *,const wchar_t *,const wchar_t *,UINT);
bool gui_menu(App *,UINT,LPARAM);
void gui_action(App *, int);
HWND gui_create(App *, HINSTANCE, const wchar_t *);
void gui_redraw(App *);
void gui_scroll(App *, int);
int gui_scale(const App *, int);
BOOL gui_next(App *,MSG *);
void gui_layers_free(App *);
void gui_paint(App *, HDC);
typedef struct {App *a; HDC dc; int yoff; bool record;} Canvas;
void box(Canvas *, int,int,int,int,int,COLORREF,COLORREF);
void label(Canvas *, int,int,int,int,const wchar_t *,int,COLORREF,UINT);
void hit(Canvas *,int,int,int,int,int,bool);
void button(Canvas *,int,int,int,int,int,const wchar_t *,int,bool);
void bar(Canvas *,int,int,int,int,double,COLORREF);
COLORREF semantic(const Theme *,const wchar_t *);
COLORREF chart_ink(const Theme *,COLORREF);
bool card_amounts(const DsvmVolume *,const Summary *,uint64_t *);
double ratio_of(uint64_t,uint64_t);
int scan_percent(const Snapshot *,bool);
void draw_pages(Canvas *);
void size_text(const App *,uint64_t,wchar_t *,size_t);
#endif
