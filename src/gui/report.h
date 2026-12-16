#ifndef DSVM_REPORT_H
#define DSVM_REPORT_H
#include "index_ui.h"
#include "cleanup_ui.h"
enum {RP_VOLUMES,RP_CLASSES,RP_DIRS,RP_FILES,RP_GROUPS,RP_HISTORY,RP_CHANGES,RP_CACHE,RP_TASKS,RP_SEMANTIC,RP_TYPES};
typedef struct Report {
    unsigned type;
    bool json,filtered,hide,replace;
    wchar_t *output,*dir,*scope;
    wchar_t database[32768],match[1024],volume[100],search[256];
    BY_HANDLE_FILE_INFORMATION target;
    HANDLE thread,cancel,file;
    volatile LONG64 rows,bytes;
    ULONGLONG start;
    DWORD error;
    const Inventory *inventory,*parked; /* scan gate pins this object and the cleanup result */
    const CuResult *cleanup;
    const struct SemPanel *insights;
    bool chinese;
    uint32_t *semantic_ids;
    size_t semantic_count;
    ViewRequest request;
    HistTable table;
    int64_t a,b,only;
    int order;
    AuHeader activity;
    FILETIME sample;
    DsvmVolume disks[26];
    IxReport indexes[26];
    SYSTEMTIME times[26];
    bool verified[26];
    DWORD phases[26];
    size_t count;
    const wchar_t *meta[12];
    wchar_t when[48],began[48],ended[48],sequence[96],modes[64];
    BYTE buffer[65536];size_t used;
    char *utf;size_t capacity;
} Report;
bool rp_available(App *,unsigned);
bool rp_start(App *,unsigned,bool,bool,bool,const wchar_t *,bool);
void rp_dialog(App *);
void rp_cancel(App *);
bool rp_collect(App *);
void rp_release(App *);
DWORD WINAPI rp_worker(void *);
bool rp_stopped(Report *);
bool rp_columns(Report *,const wchar_t *const *,size_t);
bool rp_row(Report *,const wchar_t *const *,const wchar_t *const *,size_t);
bool rp_data(Report *);
DWORD rp_existing(const wchar_t *,BY_HANDLE_FILE_INFORMATION *,bool *);
#endif
