#include "private.h"
#include "analysis_internal.h"
#include <shlobj.h>
#define APP_ID 1146312269 /* DSVM */
static const char schema[]=
"CREATE TABLE snapshots(id INTEGER PRIMARY KEY AUTOINCREMENT,created INTEGER NOT NULL,start INTEGER NOT NULL,finish INTEGER NOT NULL,"
"version TEXT NOT NULL,data_version INTEGER NOT NULL,scope TEXT NOT NULL,resolved INTEGER NOT NULL,mode INTEGER NOT NULL,policy INTEGER NOT NULL,"
"phase INTEGER NOT NULL,complete INTEGER NOT NULL,files INTEGER NOT NULL,dirs INTEGER NOT NULL,logical INTEGER NOT NULL,allocation INTEGER NOT NULL,"
"unknown_alloc INTEGER NOT NULL,errors INTEGER NOT NULL,skips INTEGER NOT NULL,rules BLOB NOT NULL) STRICT;"
"CREATE TABLE roots(s INTEGER REFERENCES snapshots ON DELETE CASCADE,key TEXT NOT NULL,path TEXT NOT NULL,volume TEXT NOT NULL,"
"drive TEXT,label TEXT,fs TEXT,total INTEGER,used INTEGER,free INTEGER,PRIMARY KEY(s,key)) WITHOUT ROWID;"
"CREATE TABLE dirs(s INTEGER REFERENCES snapshots ON DELETE CASCADE,n INTEGER,key TEXT NOT NULL,path TEXT NOT NULL,parent INTEGER,"
"files INTEGER NOT NULL,logical INTEGER NOT NULL,alloc INTEGER NOT NULL,unknown_alloc INTEGER NOT NULL,unique_size INTEGER NOT NULL,unique_alloc INTEGER NOT NULL,"
"PRIMARY KEY(s,n),UNIQUE(s,key)) WITHOUT ROWID;"
"CREATE TABLE objects(s INTEGER REFERENCES snapshots ON DELETE CASCADE,n INTEGER,volume TEXT,id BLOB,birth INTEGER NOT NULL,logical INTEGER NOT NULL,"
"alloc INTEGER,mtime INTEGER NOT NULL,attrs INTEGER NOT NULL,links INTEGER NOT NULL,strong INTEGER NOT NULL,PRIMARY KEY(s,n)) WITHOUT ROWID;"
"CREATE TABLE paths(s INTEGER,n INTEGER,d INTEGER,key TEXT NOT NULL,path TEXT NOT NULL,name TEXT NOT NULL,ext TEXT,usage TEXT,format TEXT,"
"PRIMARY KEY(s,key),FOREIGN KEY(s,n) REFERENCES objects ON DELETE CASCADE,FOREIGN KEY(s,d) REFERENCES dirs ON DELETE CASCADE) WITHOUT ROWID;"
"PRAGMA application_id=1146312269;PRAGMA user_version=1;";
static const char migration[]=
"CREATE INDEX object_identity ON objects(s,volume,id,birth) WHERE strong=1;"
"CREATE INDEX object_paths ON paths(s,n,key);CREATE INDEX dir_paths ON paths(s,d);"
"CREATE INDEX volume_roots ON roots(volume,s);CREATE INDEX snapshot_time ON snapshots(start,id);"
"PRAGMA user_version=2;";
uint64_t h_ticks(FILETIME f){return (uint64_t)f.dwHighDateTime<<32|f.dwLowDateTime;}
bool h_cancel(History *h){return h->cancel && WaitForSingleObject(h->cancel,0)==WAIT_OBJECT_0;}
static int interrupted(void *ctx){return h_cancel(ctx);}
int h_error(History *h,HistError *out,int rc,const wchar_t *message)
{
    if(out){out->code=rc;const wchar_t *s=message?message:h&&h->db?sqlite3_errmsg16(h->db):NULL;
        if(!message && (!s || !wcscmp(s,L"not an error")))s=rc==SQLITE_CANTOPEN?L"History requires a local, accessible directory":L"Database operation failed";
        if(rc==SQLITE_INTERRUPT)s=L"Operation cancelled";
        if(!lstrcpynW(out->text,s?s:L"Database operation failed",512))out->text[0]=0;}
    return rc;
}
int h_exec(History *h,const char *sql){return sqlite3_exec(h->db,sql,NULL,NULL,NULL);}
int h_prepare(History *h,const char *sql,Stmt **st){return sqlite3_prepare_v2(h->db,sql,-1,st,NULL);}
int h_done(Stmt *st){int rc=sqlite3_step(st);return rc==SQLITE_DONE?sqlite3_reset(st):rc;}
int h_text(Stmt *st,int i,const wchar_t *s)
{
    if(!s)return sqlite3_bind_null(st,i);
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,NULL,0,NULL,NULL))return SQLITE_MISMATCH;
    return sqlite3_bind_text16(st,i,s,-1,SQLITE_TRANSIENT);
}
int h_num(Stmt *st,int i,uint64_t n){return n>INT64_MAX?SQLITE_TOOBIG:sqlite3_bind_int64(st,i,(int64_t)n);}
static int scalar(History *h,const char *sql,int *value)
{
    Stmt *st=NULL;int rc=h_prepare(h,sql,&st);
    if(!rc){rc=sqlite3_step(st);if(rc==SQLITE_ROW){*value=sqlite3_column_int(st,0);rc=0;}}
    sqlite3_finalize(st);return rc;
}
int hist_default_path(wchar_t path[32768])
{
    PWSTR local=NULL;if(FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData,0,NULL,&local)))return SQLITE_CANTOPEN;
    int n=swprintf(path,32768,L"%ls\\DSVM\\history.db",local);CoTaskMemFree(local);
    return n>0?0:SQLITE_CANTOPEN;
}
/* Pin the local parent and reject existing reparse points including SQLite sidecars. */
int ds_db_filename(const wchar_t *input,bool write,wchar_t **wide,char **utf8,DsGuard *guard)
{
    bool use_default=!input;
    wchar_t *standard=NULL;
    if(use_default){
        standard=calloc(32768,sizeof(*standard));
        if(!standard)return SQLITE_NOMEM;
        if(hist_default_path(standard)){free(standard);return SQLITE_CANTOPEN;}
        input=standard;
    }
    DWORD path_error=ds_path(input,wide);
    free(standard);
    if(path_error)return SQLITE_CANTOPEN;
    wchar_t *slash=wcsrchr(*wide,L'\\');if(!slash||slash<*wide+6||!slash[1])return SQLITE_CANTOPEN;
    wchar_t *parent=_wcsdup(*wide);if(!parent)return SQLITE_NOMEM;
    size_t cut=(size_t)(slash-*wide);parent[cut==6?7:cut]=0;
    if(write && use_default && GetFileAttributesW(parent)==INVALID_FILE_ATTRIBUTES)
        CreateDirectoryW(parent,NULL);
    DWORD err=ds_guard_open(parent,0,true,guard);free(parent);if(err)return SQLITE_CANTOPEN;
    const wchar_t *suffixes[]={L"",L"-wal",L"-shm",L"-journal"};
    for(size_t i=0;i<4;i++){
        size_t n=wcslen(*wide)+12;wchar_t *p=calloc(n,sizeof(*p));if(!p)return SQLITE_NOMEM;
        swprintf(p,n,L"%ls%ls",*wide,suffixes[i]);DWORD attrs=GetFileAttributesW(p);DWORD e=GetLastError();
        bool safe=attrs==INVALID_FILE_ATTRIBUTES && e==ERROR_FILE_NOT_FOUND;
        if(attrs!=INVALID_FILE_ATTRIBUTES && !(attrs&FILE_ATTRIBUTE_DIRECTORY) && ds_policy(attrs)==DSVM_IO){
            HANDLE fh=CreateFileW(p,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,
                                  OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
            if(fh!=INVALID_HANDLE_VALUE){
                BY_HANDLE_FILE_INFORMATION info;
                safe=GetFileInformationByHandle(fh,&info) && info.nNumberOfLinks==1 &&
                    !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) && ds_policy(info.dwFileAttributes)==DSVM_IO;
                CloseHandle(fh);
            }
        }
        free(p);
        if(!safe)return SQLITE_CANTOPEN;
    }
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,*wide,-1,NULL,0,NULL,NULL);
    if(n<=0)return SQLITE_CANTOPEN;
    *utf8=malloc((size_t)n);if(!*utf8)return SQLITE_NOMEM;
    return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,*wide,-1,*utf8,n,NULL,NULL)?0:SQLITE_CANTOPEN;
}
int hist_exists(const wchar_t *path,bool *exists,HistError *error)
{
    DsGuard pins={0};wchar_t *wide=NULL;char *utf=NULL;*exists=false;
    int rc=ds_db_filename(path,false,&wide,&utf,&pins);
    if(!rc)*exists=GetFileAttributesW(wide)!=INVALID_FILE_ATTRIBUTES;
    ds_guard_close(&pins);free(wide);free(utf);
    return rc?h_error(NULL,error,rc,L"History requires a local, accessible directory"):0;
}
int hist_open(const wchar_t *path,bool write,HANDLE cancel,History **out,HistError *error)
{
    *out=NULL;History *h=calloc(1,sizeof(*h));if(!h)return h_error(NULL,error,SQLITE_NOMEM,NULL);
    h->cancel=cancel;char *utf=NULL;wchar_t *wide=NULL;DsGuard guard={0};
    int rc=ds_db_filename(path,write,&wide,&utf,&guard);
    bool existing=!rc && GetFileAttributesW(wide)!=INVALID_FILE_ATTRIBUTES;
    if(!rc)rc=sqlite3_open_v2(utf,&h->db,write?(SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE):SQLITE_OPEN_READONLY,NULL);
    free(utf);free(wide);
    const wchar_t *why=NULL;int id=0,version=0,count=0;
    if(!rc){sqlite3_busy_timeout(h->db,2500);sqlite3_progress_handler(h->db,800,interrupted,h);
        rc=h_exec(h,"PRAGMA foreign_keys=ON;PRAGMA trusted_schema=OFF;");}
    if(!rc)rc=h_exec(h,write?"BEGIN IMMEDIATE":"BEGIN");
    if(!rc)rc=scalar(h,"PRAGMA application_id",&id);
    if(!rc)rc=scalar(h,"PRAGMA user_version",&version);
    if(!rc && !id && !version && write){
        rc=scalar(h,"SELECT count(*) FROM sqlite_schema",&count);
        if(!rc && !count && !existing){rc=h_exec(h,schema);version=1;id=APP_ID;}
    }
    if(!rc && (id!=APP_ID||version<1||version>2)){rc=SQLITE_NOTADB;why=L"Unrecognized database or unsupported schema version";}
    if(!rc && version==1){if(write)rc=h_exec(h,migration);else {rc=SQLITE_SCHEMA;why=L"Open the application to migrate this database";}}
    if(!rc)rc=h_exec(h,"SELECT s.start,p.key,o.birth,d.parent,r.volume FROM snapshots s,paths p,objects o,dirs d,roots r LIMIT 0;COMMIT;");
    if(!rc && write)rc=h_exec(h,"PRAGMA journal_mode=WAL;PRAGMA synchronous=NORMAL;");
    if(!rc && !write)rc=h_exec(h,"BEGIN");
    h->parent=guard;
    if(rc){h_error(h,error,rc,why);hist_close(h);return rc;}
    *out=h;return 0;
}
void hist_close(History *h){if(h){if(h->db)sqlite3_close_v2(h->db);ds_guard_close(&h->parent);free(h);}}
/* A readable SQLite file can still have an incomplete snapshot. Count both
 * paths and objects. For a comparison, obs must cover every object and all
 * aliases on each side before absence is interpreted as a removal. */
int h_coverage(History *h,int64_t a,int64_t b,bool comparing)
{
    static const char common[]=
        "SELECT 1 FROM snapshots t WHERE t.phase IN (?1,?2) AND (?3=0 OR t.id IN (?3,?4)) AND ("
        "(t.complete AND (t.phase<>?1 OR t.errors OR t.skips OR NOT t.resolved)) OR "
        "(t.resolved AND NOT EXISTS(SELECT 1 FROM roots WHERE s=t.id)) OR "
        "t.dirs<>(SELECT count(*) FROM dirs WHERE s=t.id) OR "
        "t.files<>(SELECT count(*) FROM paths WHERE s=t.id) OR ";
    const char *detail=comparing?
        "t.files<>coalesce((SELECT sum(paths) FROM obs WHERE s=t.id),0) OR "
        "(SELECT count(*) FROM objects WHERE s=t.id)<>(SELECT count(*) FROM obs WHERE s=t.id)) LIMIT 1":
        "EXISTS(SELECT 1 FROM objects o WHERE o.s=t.id AND NOT EXISTS"
        "(SELECT 1 FROM paths p WHERE p.s=o.s AND p.n=o.n))) LIMIT 1";
    char *sql=sqlite3_mprintf("%s%s",common,detail);
    if(!sql)return SQLITE_NOMEM;
    Stmt *st=NULL;int rc=h_prepare(h,sql,&st);sqlite3_free(sql);
    if(!rc)rc=sqlite3_bind_int(st,1,DSVM_DONE);
    if(!rc)rc=sqlite3_bind_int(st,2,DSVM_INCOMPLETE);
    if(!rc)rc=sqlite3_bind_int64(st,3,a);
    if(!rc)rc=sqlite3_bind_int64(st,4,b);
    if(!rc){
        int step=sqlite3_step(st);
        rc=step==SQLITE_ROW?SQLITE_CORRUPT:step==SQLITE_DONE?SQLITE_OK:step;
    }
    sqlite3_finalize(st);return rc;
}
int hist_integrity(History *h,HistError *error)
{
    Stmt *st=NULL;int rc=h_prepare(h,"PRAGMA integrity_check",&st);
    if(!rc){int step=sqlite3_step(st);if(step!=SQLITE_ROW)rc=step;
        else if(strcmp((const char *)sqlite3_column_text(st,0),"ok"))rc=SQLITE_CORRUPT;}
    sqlite3_finalize(st);st=NULL;
    if(!rc)rc=h_prepare(h,"PRAGMA foreign_key_check",&st);
    if(!rc){int step=sqlite3_step(st);if(step!=SQLITE_DONE)rc=step==SQLITE_ROW?SQLITE_CONSTRAINT:step;}
    sqlite3_finalize(st);
    if(!rc)rc=h_coverage(h,0,0,false);
    return rc?h_error(h,error,rc,L"Database or snapshot integrity check failed"):0;
}
int hist_remove(History *h,const int64_t *ids,size_t count,HistError *error)
{
    if(!count || !ids)return h_error(h,error,SQLITE_MISUSE,L"Select snapshots first");
    int rc=h_exec(h,"BEGIN IMMEDIATE");Stmt *st=NULL;
    if(!rc)rc=h_prepare(h,"DELETE FROM snapshots WHERE id=?",&st);
    for(size_t i=0;!rc&&i<count;i++){if(h_cancel(h)){rc=SQLITE_INTERRUPT;break;}rc=sqlite3_bind_int64(st,1,ids[i]);if(!rc)rc=h_done(st);
        if(!rc && sqlite3_changes(h->db)!=1)rc=SQLITE_NOTFOUND;}
    sqlite3_finalize(st);if(!rc && h_cancel(h))rc=SQLITE_INTERRUPT;
    if(!rc)rc=h_exec(h,"COMMIT");
    if(rc){h_error(h,error,rc,L"History deletion rolled back");h_exec(h,"ROLLBACK");}
    return rc;
}

int hist_clear(History *h,int64_t upper,HistError *error)
{
    if(upper<=0)return h_error(h,error,SQLITE_MISUSE,L"No confirmed snapshot range");
    int rc=h_exec(h,"BEGIN IMMEDIATE");Stmt *st=NULL;
    if(!rc)rc=h_prepare(h,"DELETE FROM snapshots WHERE id<=?",&st);
    if(!rc)rc=sqlite3_bind_int64(st,1,upper);
    if(!rc)rc=h_done(st);
    sqlite3_finalize(st);
    if(!rc && h_cancel(h))rc=SQLITE_INTERRUPT;
    if(!rc)rc=h_exec(h,"COMMIT");
    if(rc){h_error(h,error,rc,NULL);h_exec(h,"ROLLBACK");}return rc;
}
