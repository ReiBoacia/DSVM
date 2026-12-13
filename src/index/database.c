#include "private.h"
#include <shlobj.h>
#define IX_APP 1146308952
static const char initial[]=
"CREATE TABLE scopes(s INTEGER PRIMARY KEY AUTOINCREMENT,path TEXT NOT NULL UNIQUE,guid TEXT NOT NULL,fs TEXT NOT NULL,"
"rid BLOB NOT NULL,serial INTEGER,token TEXT,rules BLOB,options INTEGER,jid INTEGER,pos INTEGER,first INTEGER,lowest INTEGER,"
"full_at INTEGER,updated INTEGER,delta_at INTEGER,state INTEGER,reason INTEGER,files INTEGER,dirs INTEGER,logical INTEGER,"
"alloc INTEGER,unknown INTEGER) STRICT;"
"CREATE TABLE dirs(n INTEGER PRIMARY KEY AUTOINCREMENT,s INTEGER NOT NULL REFERENCES scopes ON DELETE CASCADE,"
"parent INTEGER,name TEXT NOT NULL,fid BLOB NOT NULL CHECK(length(fid)=16),birth INTEGER,mtime INTEGER,attrs INTEGER,"
"direct INTEGER,tree INTEGER,dirty INTEGER DEFAULT 0,UNIQUE(s,parent,name)) STRICT;"
"CREATE TABLE objects(s INTEGER REFERENCES scopes ON DELETE CASCADE,fid BLOB NOT NULL CHECK(length(fid)=16),"
"size INTEGER NOT NULL,alloc INTEGER,birth INTEGER,mtime INTEGER,ctime INTEGER,attrs INTEGER,links INTEGER,"
"PRIMARY KEY(s,fid)) STRICT, WITHOUT ROWID;"
"CREATE TABLE names(s INTEGER NOT NULL,d INTEGER REFERENCES dirs ON DELETE CASCADE,name TEXT NOT NULL,fid BLOB NOT NULL,"
"usage TEXT NOT NULL,format TEXT NOT NULL,PRIMARY KEY(d,name),FOREIGN KEY(s,fid) REFERENCES objects ON DELETE CASCADE) STRICT, WITHOUT ROWID;"
"CREATE INDEX ids ON dirs(s,fid);CREATE INDEX parents ON dirs(s,n);CREATE INDEX aliases ON names(s,fid);"
"PRAGMA application_id=1146308952;PRAGMA user_version=1;";
static const char upgrade[]=
"ALTER TABLE dirs ADD COLUMN hot INTEGER NOT NULL DEFAULT 0;"
"UPDATE scopes SET state=7,reason=22;PRAGMA user_version=2;";
bool ix_stopped(HANDLE cancel){return cancel && WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT;}
uint64_t ix_ticks(void)
{
    FILETIME ft;GetSystemTimeAsFileTime(&ft);return ((uint64_t)ft.dwHighDateTime<<32)|ft.dwLowDateTime;
}
int ix_path(const wchar_t *settings,wchar_t out[32768])
{
    wchar_t *standard=NULL;
    if(!settings){
        standard=calloc(32768,sizeof(*standard));
        if(!standard)return SQLITE_NOMEM;
        if(hist_default_path(standard)){free(standard);return SQLITE_CANTOPEN;}
        settings=standard;
    }
    const wchar_t *end=wcsrchr(settings,L'\\');
    int rc=end && end-settings<32759 && swprintf(out,32768,L"%.*ls\\index.db",(int)(end-settings),settings)>0?0:SQLITE_CANTOPEN;
    free(standard);
    return rc;
}
int ix_exec(IxDb *x,const char *sql){return sqlite3_exec(x->db,sql,NULL,NULL,NULL);}
int ix_prepare(IxDb *x,const char *sql,sqlite3_stmt **st){return sqlite3_prepare_v2(x->db,sql,-1,st,NULL);}
int ix_step(sqlite3_stmt *st)
{
    int rc=sqlite3_step(st);return rc==SQLITE_DONE?sqlite3_reset(st):rc;
}
int ix_text(sqlite3_stmt *st,int i,const wchar_t *s)
{
    if(!s || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s,-1,NULL,0,NULL,NULL))return SQLITE_MISMATCH;
    return sqlite3_bind_text16(st,i,s,-1,SQLITE_TRANSIENT);
}
int ix_num(sqlite3_stmt *st,int i,uint64_t n)
{
    return n<=INT64_MAX?sqlite3_bind_int64(st,i,(int64_t)n):SQLITE_TOOBIG;
}
static int probe(IxDb *x,const char *sql,int *value)
{
    sqlite3_stmt *st=NULL;int rc=ix_prepare(x,sql,&st);
    if(!rc){
        rc=sqlite3_step(st);
        if(rc==SQLITE_ROW){*value=sqlite3_column_int(st,0);rc=0;}
    }
    sqlite3_finalize(st);return rc;
}
static int interrupt(void *p){return ix_stopped(p);}
void ix_close(IxDb *x)
{
    if(x->db){
        sqlite3_progress_handler(x->db,0,NULL,NULL);
        if(!sqlite3_get_autocommit(x->db))ix_exec(x,"ROLLBACK");
        sqlite3_close(x->db);
    }
    ds_guard_close(&x->guard);*x=(IxDb){0};
}
int ix_open(IxDb *x,const wchar_t *path,bool write,HANDLE cancel)
{
    *x=(IxDb){0};x->cancel=cancel;
    const wchar_t *name=path?wcsrchr(path,L'\\'):NULL;
    if(!name || _wcsicmp(name+1,L"index.db"))return SQLITE_CANTOPEN;
    wchar_t *wide=NULL;char *utf=NULL;int id=0,v=0,ok=0;
    int rc=ds_db_filename(path,write,&wide,&utf,&x->guard);
    if(rc)goto done;
    bool fresh=GetFileAttributesW(wide)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND;
    IX_TRY(sqlite3_open_v2(utf,&x->db,write?(SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE):SQLITE_OPEN_READONLY,NULL));
    sqlite3_busy_timeout(x->db,700);
    sqlite3_progress_handler(x->db,2048,interrupt,cancel);
    IX_TRY(ix_exec(x,"PRAGMA trusted_schema=OFF;PRAGMA foreign_keys=ON;PRAGMA cache_size=-4096;"));
    if(write)IX_TRY(ix_exec(x,"BEGIN IMMEDIATE"));
    IX_TRY(probe(x,"PRAGMA application_id",&id));
    IX_TRY(probe(x,"PRAGMA user_version",&v));
    if(fresh && write && !id && !v){
        IX_TRY(probe(x,"SELECT count(*) FROM sqlite_schema",&ok));
        if(ok){rc=SQLITE_NOTADB;goto done;}
        IX_TRY(ix_exec(x,initial));id=IX_APP;v=1;
    }
    if(id!=IX_APP || v<1 || v>2){rc=SQLITE_SCHEMA;goto done;}
    if(v==1){
        if(!write){rc=SQLITE_SCHEMA;goto done;}
        IX_TRY(ix_exec(x,upgrade));
    }
    IX_TRY(probe(x,"SELECT count(*) FROM pragma_quick_check WHERE quick_check!='ok'",&ok));
    if(ok){rc=SQLITE_CORRUPT;goto done;}
    if(write)IX_TRY(ix_exec(x,"COMMIT"));
done:
    free(wide);free(utf);if(rc)ix_close(x);return rc;
}
static bool equal16(sqlite3_stmt *st,int col,const wchar_t *s)
{
    const wchar_t *v=sqlite3_column_text16(st,col);return v && !wcscmp(v,s);
}
static bool blob_is(sqlite3_stmt *st,int i,const void *data,int len)
{
    const void *p=sqlite3_column_blob(st,i);return p && sqlite3_column_bytes(st,i)==len && !memcmp(p,data,(size_t)len);
}
int ix_look(IxRun *r,unsigned *why)
{
    IxDb *x=&r->store;sqlite3_stmt *st=NULL;int rc;
    IX_TRY(ix_prepare(x,"SELECT s,guid,rid,serial,token,rules,options,jid,pos,first,lowest,full_at,delta_at,state,fs FROM scopes WHERE path=?",&st));
    IX_TRY(ix_text(st,1,r->root));
    rc=sqlite3_step(st);
    if(rc==SQLITE_DONE){*why=IX_FIRST;rc=0;goto done;}
    if(rc!=SQLITE_ROW)goto done;
    rc=0;x->sid=sqlite3_column_int64(st,0);
    r->info.full_at=sqlite3_column_int64(st,11);
    r->info.incremental_at=sqlite3_column_int64(st,12);
    r->saved=(IxMark){(uint64_t)sqlite3_column_int64(st,7),sqlite3_column_int64(st,9),
                      sqlite3_column_int64(st,8),sqlite3_column_int64(st,10)};
    if(!equal16(st,1,r->volume.guid) || !equal16(st,14,r->volume.filesystem) ||
       !blob_is(st,2,&r->identity.FileId,16) || (uint64_t)sqlite3_column_int64(st,3)!=r->identity.VolumeSerialNumber){
        *why=IX_IDENTITY;r->info.full_at=r->info.incremental_at=0;
    }
    else if(!equal16(st,4,r->token))*why=IX_ACCESS;
    else if(!blob_is(st,5,r->digest,32) || sqlite3_column_int(st,6)!=701)*why=IX_RULES;
    else if(sqlite3_column_int(st,13)!=IX_VALID)*why=IX_FIRST;
    else if(r->started<r->info.full_at || (r->started-r->info.full_at)/864000000000ull>=(r->req->days?r->req->days:7))*why=IX_AGE;
    else{
        *why=IX_OK;
        sqlite3_finalize(st);st=NULL;
        IX_TRY(ix_prepare(x,"SELECT 1 FROM scopes WHERE s=? AND files=(SELECT count(*) FROM names WHERE s=scopes.s)"
            " AND dirs=(SELECT count(*) FROM dirs WHERE s=scopes.s) AND pos>=first AND pos>=lowest AND first>=0 AND lowest>=0"
            " AND NOT EXISTS(SELECT 1 FROM dirs WHERE s=scopes.s AND dirty<>0)"
            " AND (files,logical,alloc,unknown)=(SELECT count(o.fid),coalesce(sum(o.size),0),coalesce(sum(o.alloc),0),"
            " count(*)-count(o.alloc) FROM names p LEFT JOIN objects o ON o.s=p.s AND o.fid=p.fid WHERE p.s=scopes.s)",&st));
        IX_TRY(sqlite3_bind_int64(st,1,x->sid));
        rc=sqlite3_step(st);
        if(rc==SQLITE_DONE)*why=IX_STORAGE;
        if(rc==SQLITE_DONE || rc==SQLITE_ROW)rc=0;
    }
done:
    sqlite3_finalize(st);return rc;
}
static int erase(IxDb *x,int64_t id)
{
    sqlite3_stmt *st=NULL;int rc;
    IX_TRY(ix_prepare(x,"DELETE FROM scopes WHERE s=?",&st));
    IX_TRY(sqlite3_bind_int64(st,1,id));IX_TRY(ix_step(st));
    if(sqlite3_changes(x->db)!=1)rc=SQLITE_NOTFOUND;
done:
    sqlite3_finalize(st);return rc;
}
int ix_reset(IxRun *r)
{
    IxDb *x=&r->store;sqlite3_stmt *st=NULL;int rc;
    if(x->sid)IX_TRY(erase(x,x->sid));
    IX_TRY(ix_prepare(x,"INSERT INTO scopes(path,guid,fs,rid,serial,token,rules,options) VALUES(?,?,?,?,?,?,?,701)",&st));
    IX_TRY(ix_text(st,1,r->root));IX_TRY(ix_text(st,2,r->volume.guid));IX_TRY(ix_text(st,3,r->volume.filesystem));
    IX_TRY(sqlite3_bind_blob(st,4,&r->identity.FileId,16,SQLITE_TRANSIENT));
    IX_TRY(sqlite3_bind_int64(st,5,(int64_t)r->identity.VolumeSerialNumber));
    IX_TRY(ix_text(st,6,r->token));IX_TRY(sqlite3_bind_blob(st,7,r->digest,32,SQLITE_TRANSIENT));
    IX_TRY(ix_step(st));x->sid=sqlite3_last_insert_rowid(x->db);
done:
    sqlite3_finalize(st);return rc;
}
int ix_publish(IxRun *r,const DsvmAnalysis *a,const IxMark *m,unsigned state)
{
    IxDb *x=&r->store;sqlite3_stmt *st=NULL;int rc;uint64_t now=ix_ticks();
    uint64_t full=r->info.actual==IX_FULL?now:r->info.full_at,delta=r->info.actual==IX_FULL?r->info.incremental_at:now;
    if(r->changed){
        IX_TRY(ix_prepare(x,"UPDATE dirs SET dirty=0 WHERE s=? AND dirty=-1",&st));
        IX_TRY(sqlite3_bind_int64(st,1,x->sid));IX_TRY(ix_step(st));sqlite3_finalize(st);st=NULL;
    }
    IX_TRY(ix_prepare(x,"UPDATE scopes SET jid=?,pos=?,first=?,lowest=?,full_at=?,updated=?,delta_at=?,state=?,reason=?,"
        "files=?,dirs=?,logical=?,alloc=?,unknown=? WHERE s=?",&st));
    IX_TRY(sqlite3_bind_int64(st,1,(int64_t)m->id));IX_TRY(sqlite3_bind_int64(st,2,m->next));
    IX_TRY(sqlite3_bind_int64(st,3,m->first));IX_TRY(sqlite3_bind_int64(st,4,m->lowest));
    IX_TRY(ix_num(st,5,full));IX_TRY(ix_num(st,6,now));IX_TRY(ix_num(st,7,delta));
    IX_TRY(ix_num(st,8,state));IX_TRY(ix_num(st,9,r->info.reason));IX_TRY(ix_num(st,10,a->count));
    IX_TRY(ix_num(st,11,a->dir_count));IX_TRY(ix_num(st,12,a->progress.logical));IX_TRY(ix_num(st,13,a->path_allocated));
    IX_TRY(ix_num(st,14,a->unknown_allocation));IX_TRY(sqlite3_bind_int64(st,15,x->sid));IX_TRY(ix_step(st));
    if(sqlite3_changes(x->db)!=1){rc=SQLITE_CORRUPT;goto done;}
    if(ix_stopped(x->cancel)){rc=SQLITE_INTERRUPT;goto done;}
    IX_TRY(ix_exec(x,"COMMIT"));
    r->info.state=state;r->info.full_at=full;r->info.incremental_at=delta;
done:
    sqlite3_finalize(st);return rc;
}
int ix_remove(const wchar_t *path,int64_t sid,HANDLE cancel)
{
    IxDb x={0};int rc;
    if(sid<=0 || !path || GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES)return SQLITE_NOTFOUND;
    IX_TRY(ix_open(&x,path,true,cancel));
    IX_TRY(ix_exec(&x,"PRAGMA secure_delete=ON;BEGIN IMMEDIATE"));
    IX_TRY(erase(&x,sid));
    if(ix_stopped(cancel)){rc=SQLITE_INTERRUPT;goto done;}
    IX_TRY(ix_exec(&x,"COMMIT"));
done:
    ix_close(&x);return rc;
}
void ix_free(IxPage *p)
{
    for(size_t i=0;i<p->count;i++)free(p->rows[i].path);
    free(p->rows);*p=(IxPage){0};
}
int ix_list(const wchar_t *path,size_t offset,size_t limit,IxPage *page)
{
    *page=(IxPage){0};
    if(!path || !limit || limit>1024 || offset>INT64_MAX)return SQLITE_MISUSE;
    WIN32_FILE_ATTRIBUTE_DATA info;
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&info)){
        DWORD err=GetLastError();
        if(err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND)return 0;
        page->state=IX_FAILED;return SQLITE_CANTOPEN;
    }
    page->bytes=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
    IxDb x={0};sqlite3_stmt *st=NULL;int rc;
    IX_TRY(ix_open(&x,path,false,NULL));
    IX_TRY(ix_prepare(&x,"SELECT s,path,guid,fs,rid,serial,state,reason,full_at,updated,delta_at,files,logical,alloc,unknown "
                      "FROM scopes ORDER BY s DESC LIMIT ? OFFSET ?",&st));
    IX_TRY(ix_num(st,1,limit+1));IX_TRY(ix_num(st,2,offset));
    if(!(page->rows=calloc(limit,sizeof(IxScope)))){rc=SQLITE_NOMEM;goto done;}
    while((rc=sqlite3_step(st))==SQLITE_ROW){
        if(page->count==limit){page->more=true;break;}
        IxScope *s=page->rows+page->count++;
        const wchar_t *p=sqlite3_column_text16(st,1),*g=sqlite3_column_text16(st,2),*fs=sqlite3_column_text16(st,3);
        if(!p || !g || !fs || sqlite3_column_bytes(st,4)!=16 || !(s->path=_wcsdup(p))){rc=SQLITE_CORRUPT;goto done;}
        s->id=sqlite3_column_int64(st,0);if(wcslen(g)>=64 || wcslen(fs)>=64 ||
            !lstrcpynW(s->guid,g,64) || !lstrcpynW(s->fs,fs,64)){rc=SQLITE_CORRUPT;goto done;}
        const void *identity=sqlite3_column_blob(st,4);
        if(!identity){rc=SQLITE_CORRUPT;goto done;}
        memcpy(&s->identity.FileId,identity,16);
        s->identity.VolumeSerialNumber=(uint64_t)sqlite3_column_int64(st,5);
        s->state=(unsigned)sqlite3_column_int(st,6);s->reason=(unsigned)sqlite3_column_int(st,7);
        s->full_at=sqlite3_column_int64(st,8);s->updated=sqlite3_column_int64(st,9);
        s->incremental_at=sqlite3_column_int64(st,10);s->files=sqlite3_column_int64(st,11);
        s->logical=sqlite3_column_int64(st,12);s->allocated=sqlite3_column_int64(st,13);
        s->unknown=sqlite3_column_int64(st,14);page->state=s->state;
    }
    if(rc==SQLITE_DONE || page->more)rc=0;
done:
    sqlite3_finalize(st);ix_close(&x);
    if(rc){uint64_t size=page->bytes;ix_free(page);page->bytes=size;page->state=rc==SQLITE_SCHEMA?IX_INCOMPATIBLE:IX_REBUILD;}
    return rc;
}
