#ifndef DSVM_CACHE_PLAN_H
#define DSVM_CACHE_PLAN_H
#include "cleanup_ui.h"
#include "../cleanup/private.h"
enum { CP_ALL=1300,CP_CLEAR_SELECTION,CP_START,CP_BACK,CP_ACCEPT,CP_RECOVERY,CP_BIN,CP_APPS,CP_TOGGLE,CP_LEFT,CP_RIGHT,
       CP_GROUP=1320,CP_FILE=1330,CP_INFO=1340,CP_RULES=1350,CP_GUIDE };
enum { REVIEW, CHECKING, ASK, MOVING, FINISHED };
enum { AVAILABLE, OUTSIDE, BUSY_FILE, BLOCKED, CHANGED, MISSING, META_ERROR, CACHE_ERROR, STOPPED, MOVED };
typedef struct {
    CuHit *hit;
    CuGroup group;
    bool selected,allowed,requested;
    int reason;
} CacheItem;
typedef struct {size_t possible,count;uint64_t logical,allocated,eligible;} CacheSum;
typedef struct CachePlan {
    CacheItem *items;
    size_t count,start,shown,visible[6],selected,moved,rejected,requested;
    CacheSum sums[CU_GROUPS+1];
    uint64_t before,after,bytes,possible;
    bool beforeKnown,afterKnown,allOpen,rulesOpen,cancelled,invalidated;
    int stage;
    volatile LONG64 progress;
    wchar_t *local,*recovery,*batch,*indexPath,*recentPath;
#ifdef CU_FIXTURE
    HANDLE pause,proceed;
    bool denyOne;
#endif
} CachePlan;
void cache_prepare(CleanupPage *);
void cache_free(CleanupPage *);
void cache_select(CachePlan *,CacheItem *,bool);
#ifdef CU_FIXTURE
void cache_finish(App *,CleanupPage *);
bool cache_start(App *,CleanupPage *,int);
#endif
bool cache_action(App *,CleanupPage *,int);
int cache_draw(Canvas *,int,int,int,CleanupPage *);
bool recent_retire(const wchar_t *,const wchar_t *,bool);
#endif
