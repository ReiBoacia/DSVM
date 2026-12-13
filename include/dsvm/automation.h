#ifndef DSVM_AUTOMATION_H
#define DSVM_AUTOMATION_H
#include "history.h"
#include "index.h"

/* UTC minutes since the Windows epoch. Calendar keys use the same units in wall time. */
typedef int64_t AuTime;
enum {AU_DAY,AU_WEEK,AU_MONTH,AU_INTERVAL};
enum {AU_WAIT,AU_QUEUED,AU_RUNNING,AU_STOPPING,AU_DONE,AU_PARTIAL,AU_CANCELLED,
      AU_FAILED,AU_MISSED,AU_MISSING,AU_DISABLED};
enum {AU_OK,AU_WARN,AU_CRITICAL,AU_UNKNOWN};
enum {AU_SILENT,AU_SUBMITTED,AU_BLOCKED,AU_UNCONFIRMED};
enum {AU_MINIMIZE=1,AU_CLOSE=2,AU_HIDDEN=4,AU_TRAY=8};
enum {AU_ENABLE=1,AU_LOW=2,AU_SNAPSHOT=4,AU_SUCCESS=8,AU_EXCEPTION=16,AU_INCREMENTAL=32,AU_AUTOMATIC=64};
enum {AU_MONITOR=1,AU_FREE=2,AU_USED=4,AU_ALERT=8};
#define AU_GIB (UINT64_C(1)<<30)
#define AU_RECORDS 32
typedef struct {
    uint32_t cycle,hour,minute,weekday,day,interval;
    AuTime next,watermark,civil;
} AuSchedule;
typedef struct {
    wchar_t guid[64];
    FILE_ID_INFO identity;
    uint32_t length;
} AuIdentity;
typedef struct {AuIdentity ref; wchar_t *path;} AuTarget;
typedef struct {
    uint64_t id;
    wchar_t name[80];
    uint32_t flags,count;
    AuSchedule plan;
    AuTime last,automatic;
    uint32_t state,result;
} AuSpec;
typedef struct {
    AuSpec spec;
    AuTarget *targets;
    uint64_t ticket;
    bool manual;
} AuTask;
typedef struct {
    wchar_t guid[64],root[4];
    uint32_t flags,gib,percent,period,cooldown,state,notice,latched;
    AuTime sampled,alerted;
    uint64_t free,total,used;
} AuMonitor;
typedef struct {
    uint64_t id;
    AuTime at;
    int64_t snapshot;
    uint64_t files,logical;
    uint32_t state,code,save_error,notice,manual;
    uint16_t actual,reason; /* v1 reserved tail, zero in legacy files */
} AuRecord;
typedef struct {
    uint32_t version,options,count,disks,records;
    uint64_t serial;
    AuRecord log[AU_RECORDS];
} AuHeader;
typedef struct {
    AuHeader h;
    AuTask *tasks;
    AuMonitor *volumes;
    uint64_t sequence;
} AuModel;

AuTime au_now(void);
AuTime au_time(const SYSTEMTIME *);
bool au_local(AuTime,const TIME_ZONE_INFORMATION *,SYSTEMTIME *);
AuTime au_next(const AuSchedule *,AuTime,const TIME_ZONE_INFORMATION *);
int au_due(AuSchedule *,AuTime,const TIME_ZONE_INFORMATION *,bool skip,bool reset);
void au_stamp(AuTime,wchar_t out[32]);
AuMonitor au_defaults(void);
bool au_sample(AuMonitor *,const DsvmVolume *,AuTime);
bool au_target(const wchar_t *,AuTarget *);
bool au_overlap(const AuTask *,const AuTask *);
void au_drop(AuTask *);
void au_free(AuModel *);
bool au_put(AuModel *,AuTask *); /* ownership transferred on success */
bool au_remove(AuModel *,size_t);
bool au_enqueue(AuModel *,size_t,bool);
AuTask *au_first(AuModel *,bool);
void au_record(AuModel *,AuTask *,AuRecord);
bool au_load(const wchar_t *,AuModel *);
bool au_save(const wchar_t *,const AuModel *);
HANDLE au_owner(const wchar_t *);
typedef struct {
    AuTask task; /* target strings are borrowed and immutable until collection */
    HANDLE cancel;
    const wchar_t *history,*rules;
    ULONGLONG tick;
    volatile LONG64 files,bytes,errors,skips,reused;
    volatile LONG phase;
    IxRequest index;
    AuRecord result;
} AuWork;
DWORD WINAPI au_worker(void *);
#endif
