#ifndef DSVM_HUB_TYPES_H
#define DSVM_HUB_TYPES_H
#include "dsvm/acceleration.h"
#define RC_RANKED 10
#define RC_PAGE 12
#define RC_PIECES 5
enum { RC_DRIVES=4100,RC_FOLDERS,RC_MORE,RC_FOLDER_METRIC,RC_QUICK,RC_AUTO,RC_CPU,RC_ADVANCED,
       RC_CLOSE,RC_WHY,RC_CONTENTS,RC_REVIEW,RC_RECOMMEND,RC_TOOLS,RC_SETTINGS,RC_RESUME,RC_FOCUS,
       RC_GROUPS,RC_TREE,RC_LIST,RC_MAP,RC_SEARCH,RC_CLEAR,RC_PREV,RC_NEXT,RC_SORT_SIZE,RC_SORT_NAME,
       RC_MATCHED,RC_REFRESH,RC_OPEN_DIR,RC_OPEN_FILE,RC_PEEK_DISK,RC_LAUNCH,RC_RETURN,RC_INSTRUCTIONS,
       RC_FILTER=4150,RC_DRIVE=4160,RC_ROW=4200,RC_RANK=4240,RC_LEGEND=4280,RC_RUN=4320,RC_MODE=4350,RC_DRILL=4360,
       RC_AXIS=4400,RC_LESS=4540,RC_MORE_ROWS=4570,RC_SLICE=4600,RC_END=4900 };
enum { RC_USE, RC_TYPE, RC_FORMAT, RC_INSTALL, RC_FOLDER, RC_AXES };
#define RC_PER_PAGE 5
typedef struct RcSlices RcSlices;
enum { RC_ALL,RC_GAMES,RC_PERSONAL,RC_SOFTWARE,RC_OTHER,RC_KIND_COUNT };
enum { RC_OFF,RC_OPTIONS,RC_CARD,RC_RANK_CARD,RC_VOLUME };
typedef struct {
    const wchar_t *path;
    uint64_t bytes,logical,files,unknown;
    size_t index;
    int slot;
} RcFolder;
typedef struct {
    RcFolder items[2][RC_RANKED];
    int count[2];bool present,whole,partial,restored;SYSTEMTIME at;
} RcTop;
typedef struct {
    size_t index;uint64_t bytes;
} RcPart;
typedef struct {
    uint32_t scope,category,group,type;
    int disk;
    uint64_t files,known,bytes,charged,uncertain,confirmed,conflicts,uses;
    RcPart parts[RC_PIECES];int shown;
} RcCard;
typedef struct {RcCard *cards;uint32_t *which;size_t count,capacity;} RcLedger;
typedef struct {
    int overview,drive,files,category,sort;
    int axis[26],slicePage[26];
    bool logical,map,tools;
    size_t offset;wchar_t term[128];
} RcView;
typedef struct {
    bool seen,adapter,limited;
    uint64_t candidates;uint32_t backend,problem,layers,total,error,attempts;
    uint64_t calls,gpu,cpu,ms;
    wchar_t device[100];
} RcLast;
typedef struct {
    RcView view;
    RcTop *top[26];
    RcSlices *slices[26];
    uint64_t generation;
    struct RcRing *ring;
    struct RcResults *results;
    RcLast last;
    int drawer,drawerScroll,drawerMax,priorFocus,focusDisk;
    bool why,packChecked,hasPack;
    uint32_t card,visible[RC_PAGE];
    size_t visibleCount;
    RcFolder folder;
    SYSTEMTIME at;
    HWND edit;
    RECT input;
    bool editShown,editing;
} RcUi;
#endif
