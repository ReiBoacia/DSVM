#ifndef DSVM_HIST_PRIVATE_H
#define DSVM_HIST_PRIVATE_H
#include "dsvm/history.h"
#include "sqlite3.h"
#include "analysis_internal.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef sqlite3_stmt Stmt;
struct History {sqlite3 *db;DsGuard parent;HANDLE cancel;int64_t old_id,new_id;bool full;};
int h_error(History *,HistError *,int,const wchar_t *);
int h_exec(History *,const char *);
int h_prepare(History *,const char *,Stmt **);
int h_done(Stmt *);
int h_coverage(History *,int64_t,int64_t,bool);
int h_text(Stmt *,int,const wchar_t *);
int h_num(Stmt *,int,uint64_t);
uint64_t h_ticks(FILETIME);
bool h_cancel(History *);
#endif
