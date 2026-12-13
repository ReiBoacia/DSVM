#ifdef __MINGW32__
#define __USE_MINGW_ANSI_STDIO 1
#endif
#include "fixture.h"
#include "private.h"
#include <winioctl.h>

static bool stop_scan(const DsvmTaskProgress *progress, const wchar_t *path, void *context)
{
    (void)progress; (void)path; (void)context;
    return false;
}
static void interrupt_insert(void *context, int op, const char *database, const char *table, sqlite3_int64 row)
{
    (void)database; (void)row;
    if (op == SQLITE_INSERT && !strcmp(table, "snapshots")) SetEvent((HANDLE)context);
}
static sqlite3_int64 value(History *h, const char *sql)
{
    sqlite3_stmt *s = NULL;
    sqlite3_int64 answer = -1;
    if (!sqlite3_prepare_v2(h->db, sql, -1, &s, NULL) && sqlite3_step(s) == SQLITE_ROW)
        answer = sqlite3_column_int64(s, 0);
    sqlite3_finalize(s);
    return answer;
}
typedef struct {uint64_t hash;size_t rows;size_t stop;} ResultCheck;
static bool visit(void *opaque,const wchar_t *const *names,const wchar_t *const *row,size_t n)
{
    ResultCheck *check=opaque;
    if(!row){
        static const wchar_t *const columns[]={L"kind",L"confidence",L"oldpath",L"newpath",L"old_bytes",L"new_bytes",
            L"size_delta",L"old_alloc",L"new_alloc",L"old_mtime",L"new_mtime",L"old_attrs",L"new_attrs",
            L"old_usage",L"new_usage",L"old_format",L"new_format"};
        if(n!=ARRAYSIZE(columns))return false;
        for(size_t i=0;i<n;i++)if(wcscmp(names[i],columns[i]))return false;
        return true;
    }
    for(size_t i=0;i<n;i++){
        if(row[i])for(const wchar_t *p=row[i];*p;p++)check->hash=check->hash*65599u+*p;
        check->hash=check->hash*65599u+(row[i]?1u:2u);
    }
    return ++check->rows!=check->stop;
}
static double measure_time(void)
{
    LARGE_INTEGER f,t;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);
    return 1000.*t.QuadPart/f.QuadPart;
}
static int pages(History *h,int count)
{
    /* Synthetic temp rows exercise the real event SQL and UTF-16 conversion.
     * No changes are made to the persisted snapshots. */
    CHECK(h_exec(h,"CREATE TEMP TABLE ev(kind,confidence,a,b,oldpath,newpath,oldkey,newkey);"
        "CREATE TEMP TABLE obs(s,n,logical,alloc,mtime,attrs,usage,format,PRIMARY KEY(s,n)) WITHOUT ROWID;")==0);
    char sql[600];snprintf(sql,sizeof(sql),
        "WITH RECURSIVE seq(i) AS(VALUES(1) UNION ALL SELECT i+1 FROM seq WHERE i<%d) "
        "INSERT INTO ev SELECT 'added','identity',NULL,i,NULL,printf('data-%%06d',i),NULL,'key' FROM seq;"
        "INSERT INTO obs SELECT 2,b,b,CASE WHEN b%%3 THEN 32 END,b,0,'other','unknown' FROM ev",count);
    CHECK(!h_exec(h,sql));h->old_id=1;h->new_id=2;
    HistError error={0};HistQuery q={0};q.a=1;q.b=2;q.order=2;q.limit=512;
    ResultCheck paged={0},single={0};double t=measure_time();
    for(;;){
        HistGrid g={0};CHECK(!hist_query(h,H_EVENTS,&q,&g,&error));
        for(size_t i=0;i<g.rows;i++)CHECK(visit(&paged,(const wchar_t *const *)g.names,(const wchar_t *const *)(g.cells+i*g.cols),g.cols));
        q.offset+=g.rows;bool more=g.more;hist_grid_free(&g);if(!more)break;
    }
    double before=measure_time()-t;t=measure_time();q.offset=0;
    CHECK(!hist_stream(h,H_EVENTS,&q,visit,&single,&error));
    double after=measure_time()-t;
    ResultCheck abort_read={0};abort_read.stop=15;
    CHECK(hist_stream(h,H_EVENTS,&q,visit,&abort_read,&error)==SQLITE_INTERRUPT && abort_read.rows==15);
    CHECK(sqlite3_next_stmt(h->db,NULL)==NULL);
    CHECK(single.rows==(size_t)count && paged.rows==single.rows && paged.hash==single.hash);
    printf("{\"events\":%d,\"paged_ms\":%.3f,\"single_ms\":%.3f,\"digest\":\"%llx\"}\n",
        count,before,after,(unsigned long long)single.hash);
    return 0;
}
static int check_case(Fixture *f, History *h, HANDLE cancel, const wchar_t *which)
{
    if (!wcscmp(which,L"pages"))return pages(h,1041);
    if (!wcscmp(which,L"measure-pages"))return pages(h,8192);
    const wchar_t *scope = fixture_dir(f, f->root, L"dataset");
    CHECK(scope);
    wchar_t *file = fixture_file(f, scope, L"payload", 0);
    CHECK(file);
    DsvmTaskOptions opts = {0};
    opts.deep = wcscmp(which, L"fast") != 0;
    if (!wcscmp(which, L"sparse64")) {
        HANDLE fd = CreateFileW(file, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(fd != INVALID_HANDLE_VALUE);
        DWORD count;
        LARGE_INTEGER end;
        end.QuadPart = 5368709123LL;
        BOOL ok = DeviceIoControl(fd, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &count, NULL)
            && SetFilePointerEx(fd, end, NULL, FILE_BEGIN) && SetEndOfFile(fd);
        CloseHandle(fd);
        CHECK(ok);
    }
    if (!wcscmp(which, L"cancelled")) opts.progress = stop_scan;
    if (!wcscmp(which, L"failed")) opts.rules_file = L"?:\\invalid-rule-path";
    DsvmAnalysis data = {0};
    DsvmPhase phase = dsvm_analyze(&scope, 1, &opts, &data);
    HistError error = {0};
    int64_t id = 0;
    if (!wcscmp(which, L"interrupt"))
        sqlite3_update_hook(h->db, interrupt_insert, cancel);
    int rc = hist_save(h, &data, scope, &id, &error);
    if(!wcscmp(which,L"full")){
        CHECK(rc==SQLITE_OK && id==1);
        int count=(int)value(h,"PRAGMA page_count");
        char sql[80];snprintf(sql,sizeof(sql),"PRAGMA max_page_count=%d",count);
        CHECK(count>0 && value(h,sql)==count);
        wchar_t *large=calloc(65537,sizeof(*large));CHECK(large);
        wmemset(large,L'x',65536);
        rc=hist_save(h,&data,large,&id,&error);
        free(large);
        CHECK(rc==SQLITE_FULL && id==0 && sqlite3_get_autocommit(h->db));
        CHECK(value(h,"SELECT count(*) FROM snapshots")==1 && !hist_integrity(h,&error));
        CHECK(value(h,"PRAGMA max_page_count=100000")>count);
        CHECK(!hist_save(h,&data,scope,&id,&error) && id==2);
        dsvm_analysis_free(&data);return 0;
    }
    dsvm_analysis_free(&data);
    if (!wcscmp(which, L"interrupt")) {
        ResetEvent(cancel);
        CHECK(phase == DSVM_DONE && rc == SQLITE_INTERRUPT && id == 0);
        CHECK(value(h, "SELECT count(*) FROM snapshots") == 0);
    } else {
        CHECK(rc == SQLITE_OK && id > 0);
        if (!wcscmp(which, L"cancelled") || !wcscmp(which, L"failed")) {
            CHECK(phase == (!wcscmp(which,L"failed") ? DSVM_ERROR : DSVM_STOPPED));
            CHECK(value(h, "SELECT complete FROM snapshots") == 0);
            CHECK(value(h, "SELECT count(*) FROM paths") == 0);
        } else if (!wcscmp(which, L"fast")) {
            CHECK(phase == DSVM_DONE && value(h, "SELECT alloc IS NULL FROM objects") == 1);
        } else {
            CHECK(value(h, "SELECT logical FROM objects") == 5368709123LL);
            CHECK(value(h, "SELECT alloc=0 FROM objects") == 1);
        }
    }
    CHECK(value(h, "PRAGMA foreign_keys") == 1);
    CHECK(sqlite3_exec(h->db, "INSERT INTO paths VALUES(-1,0,0,'k','p','n','','','')", NULL,NULL,NULL) == SQLITE_CONSTRAINT);
    CHECK(hist_integrity(h, &error) == 0);
    return 0;
}
int wmain(int argc, wchar_t **argv)
{
    Fixture f = {0};
    CHECK(argc == 2 && fixture_begin(&f));
    wchar_t *db = ds_join(f.root, L"history.db");
    HANDLE cancel = CreateEventW(NULL,TRUE,FALSE,NULL);
    History *h = NULL;
    HistError error = {0};
    CHECK(cancel && db && !hist_open(db,true,cancel,&h,&error));
    int result = check_case(&f,h,cancel,argv[1]);
    hist_close(h);
    CloseHandle(cancel);
    CHECK(DeleteFileW(db));
    free(db);
    CHECK(fixture_end(&f));
    return result;
}
