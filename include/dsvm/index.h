#ifndef DSVM_INDEX_H
#define DSVM_INDEX_H
#include "analysis.h"
enum {IX_FULL,IX_DELTA,IX_AUTO};
enum {IX_NONE,IX_BUILDING,IX_VALID,IX_UPDATING,IX_PARTIAL,IX_STALE,IX_INCOMPATIBLE,IX_REBUILD,IX_FAILED};
enum {IX_OK,IX_OFF,IX_FIRST,IX_FORCED,IX_FS,IX_DENIED,IX_NOLOG,IX_CHANGED,IX_TRUNCATED,IX_RECORD,
      IX_SCOPE,IX_RULES,IX_AGE,IX_STORAGE,IX_BUSY,IX_UNSTABLE,IX_CANCEL,IX_IDENTITY,IX_ACCESS,
      IX_INCOMPLETE,IX_SELF,IX_SUBTREE,IX_SCHEMA,IX_REASONS};
typedef struct {
    const wchar_t *database;
    bool enabled;
    unsigned mode,days;
    HANDLE cancel;
} IxRequest;
typedef struct {
    int64_t id;
    wchar_t *path;
    wchar_t guid[64],fs[64];
    FILE_ID_INFO identity;
    unsigned state,reason;
    uint64_t full_at,updated,incremental_at,files,logical,allocated,unknown;
} IxScope;
typedef struct {
    IxScope *rows;
    size_t count;
    bool more;
    uint64_t bytes;
    unsigned state;
} IxPage;
int ix_path(const wchar_t *settings,wchar_t out[32768]);
const wchar_t *ix_reason(unsigned,bool);
const wchar_t *ix_state(unsigned,bool);
const wchar_t *ix_mode(unsigned,bool);
DsvmPhase ix_scan(const wchar_t *const *,size_t,const DsvmTaskOptions *,const IxRequest *,DsvmAnalysis *);
int ix_list(const wchar_t *,size_t,size_t,IxPage *);
void ix_free(IxPage *);
int ix_remove(const wchar_t *,int64_t,HANDLE);
DsvmPhase ix_rebuild(const IxScope *,const DsvmTaskOptions *,const IxRequest *,DsvmAnalysis *);
#endif
