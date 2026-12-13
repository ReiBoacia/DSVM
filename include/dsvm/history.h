#ifndef DSVM_HISTORY_H
#define DSVM_HISTORY_H
#include "analysis.h"
typedef struct History History;
/* SQLite result codes; user-facing diagnostics are returned separately. All text is UTF-16. */
typedef struct {int code;wchar_t text[512];} HistError;
typedef enum {H_LIST,H_INSPECT,H_SUMMARY,H_EVENTS,H_DIRS,H_TREND,H_ROOTS,H_OVERVIEW,H_STATUS} HistTable;
typedef struct {
    int64_t a,b; const wchar_t *path,*volume,*directory;
    int order; /* list: 0 newest, 1 oldest; directories: 0 growth, 1 decrease, 2 added */
    size_t offset,limit;
    const wchar_t *search;
    bool totals;
} HistQuery;
typedef struct {wchar_t **cells,**names;size_t rows,cols;bool more;uint64_t matched;} HistGrid;
int hist_default_path(wchar_t path[32768]);
int hist_exists(const wchar_t *path,bool *exists,HistError *);
int hist_open(const wchar_t *path,bool write,HANDLE cancel,History **out,HistError *error);
void hist_close(History *);
bool hist_complete(const DsvmAnalysis *);
int hist_save(History *,const DsvmAnalysis *,const wchar_t *requested,int64_t *id,HistError *);
int hist_remove(History *,const int64_t *ids,size_t count,HistError *); /* atomic explicit ID set */
int hist_clear(History *,int64_t confirmed_upper_id,HistError *);
int hist_integrity(History *,HistError *);
int hist_compare(History *,int64_t old_id,int64_t new_id,HistError *);
int hist_query(History *,HistTable,const HistQuery *,HistGrid *,HistError *);
/* Synchronous, all matching rows in query order (ignores pagination/totals).
 * First call has NULL values for the heading. Text is borrowed only during
 * the callback. Returning false interrupts the read. */
typedef bool (*HistVisitor)(void *,const wchar_t *const *,const wchar_t *const *,size_t);
int hist_stream(History *,HistTable,const HistQuery *,HistVisitor,void *,HistError *);
void hist_grid_free(HistGrid *);
#endif
