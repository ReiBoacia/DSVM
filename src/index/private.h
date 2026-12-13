#ifndef DSVM_INDEX_PRIVATE_H
#define DSVM_INDEX_PRIVATE_H
#include "dsvm/index.h"
#include "dsvm/history.h"
#include "analysis_internal.h"
#include "sqlite3.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
typedef struct {uint64_t id;int64_t first,next,lowest;} IxMark;
typedef struct {BYTE file[16],parent[16];DWORD reason,attr;int64_t usn;} IxEvent;
typedef bool (*IxSink)(const IxEvent *,void *);
typedef struct {
    void *context;
    unsigned (*query)(void *,IxMark *,DWORD *);
    unsigned (*read)(void *,uint64_t,int64_t,int64_t,IxSink,void *,DWORD *);
} IxSource;
typedef struct {
    sqlite3 *db;
    DsGuard guard;
    HANDLE cancel;
    int64_t sid;
} IxDb;
typedef struct {
    IxDb store;
    const IxRequest *req;
    const DsvmTaskOptions *options;
    const wchar_t *root;
    DsvmVolume volume;
    FILE_ID_INFO identity;
    BYTE digest[32];
    wchar_t token[128];
    IxMark saved;
    IxReport info;
    uint64_t started;
    IxSource source;
    bool active,changed;
} IxRun;
unsigned ix_parse(const BYTE *,size_t,int64_t,int64_t,IxSink,void *,int64_t *);
unsigned ix_native(wchar_t,HANDLE *,IxSource *,DWORD *);
DsvmPhase ix_run(const wchar_t *,const DsvmTaskOptions *,const IxRequest *,DsvmAnalysis *,const IxSource *,const IxScope *);
uint64_t ix_ticks(void);
static inline uint64_t ix_millis(void)
{
    LARGE_INTEGER t,f;QueryPerformanceCounter(&t);QueryPerformanceFrequency(&f);
    return (uint64_t)(t.QuadPart/f.QuadPart)*1000+(uint64_t)(t.QuadPart%f.QuadPart)*1000/(uint64_t)f.QuadPart;
}
int ix_open(IxDb *,const wchar_t *,bool,HANDLE);
void ix_close(IxDb *);
int ix_exec(IxDb *,const char *);
int ix_prepare(IxDb *,const char *,sqlite3_stmt **);
int ix_step(sqlite3_stmt *);
int ix_text(sqlite3_stmt *,int,const wchar_t *);
int ix_num(sqlite3_stmt *,int,uint64_t);
int ix_look(IxRun *,unsigned *);
int ix_reset(IxRun *);
int ix_publish(IxRun *,const DsvmAnalysis *,const IxMark *,unsigned);
int ix_write(IxRun *,const DsvmAnalysis *,int64_t,bool);
int ix_materialize(IxRun *,DsvmAnalysis *);
unsigned ix_refresh(IxRun *,bool,bool *);
unsigned ix_events(IxRun *,IxMark *,const IxMark *);
bool ix_stopped(HANDLE);
#define IX_TRY(call) do{rc=(call);if(rc)goto done;}while(0)
#endif
