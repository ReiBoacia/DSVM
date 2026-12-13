#include "private.h"
#include "internal.h"
typedef struct {Stmt *snap,*root,*dir,*obj,*path;} Writer;
#define TRY(x) do {int result=(x);if(result)return result;} while(0)
bool hist_complete(const DsvmAnalysis *a)
{
    return a && a->progress.phase==DSVM_DONE && a->progress.complete && a->scope_resolved && a->root_count &&
        !a->progress.errors && !a->progress.skipped_files && !a->progress.skipped_dirs;
}
static int header(History *h,Writer *w,const DsvmAnalysis *a,const wchar_t *scope,int64_t *id)
{
    Stmt *s=w->snap;FILETIME now;GetSystemTimeAsFileTime(&now);
    TRY(h_num(s,1,h_ticks(now)));TRY(h_num(s,2,h_ticks(a->started)));TRY(h_num(s,3,h_ticks(a->finished)));
    TRY(h_text(s,4,scope));TRY(h_num(s,5,a->scope_resolved && a->root_count));TRY(h_num(s,6,a->duplicates?2:a->index.actual==1?3:a->deep?1:0));
    TRY(h_num(s,7,a->progress.phase));
    bool complete=hist_complete(a);
    TRY(h_num(s,8,complete));TRY(h_num(s,9,a->count));TRY(h_num(s,10,a->dir_count));
    TRY(h_num(s,11,a->progress.logical));TRY(h_num(s,12,a->path_allocated));TRY(h_num(s,13,a->unknown_allocation));TRY(h_num(s,14,a->progress.errors));
    uint64_t skips;if(!ds_add(a->progress.skipped_dirs,a->progress.skipped_files,&skips))return SQLITE_TOOBIG;
    TRY(h_num(s,15,skips));TRY(sqlite3_bind_blob(s,16,a->rule_digest,32,SQLITE_TRANSIENT));TRY(h_done(s));
    *id=sqlite3_last_insert_rowid(h->db);return 0;
}
static int write_root(Stmt *s,int64_t id,const struct DsvmHistoryRoot *r)
{
    TRY(sqlite3_bind_int64(s,1,id));TRY(h_text(s,2,r->key));TRY(h_text(s,3,r->path));
    const DsvmVolume *v=&r->volume;TRY(h_text(s,4,v->guid));TRY(h_text(s,5,v->root));TRY(h_text(s,6,v->label));TRY(h_text(s,7,v->filesystem));
    for(int i=8;i<=10;i++){
        uint64_t n=i==8?v->total:i==9?v->used:v->free;
        TRY(v->volume_space_known?h_num(s,i,n):sqlite3_bind_null(s,i));
    }
    return h_done(s);
}
typedef struct {wchar_t *key;uint64_t files;} DirKey;
static wchar_t *child(const wchar_t *parent,const wchar_t *name)
{
    size_t a=wcslen(parent),b=wcslen(name);
    if(!a || a>SIZE_MAX/sizeof(wchar_t)-b-2)return NULL;
    wchar_t *p=malloc((a+b+2)*sizeof(*p));if(!p)return NULL;
    memcpy(p,parent,a*sizeof(*p));if(p[a-1]!=L'\\')p[a++]=L'\\';
    memcpy(p+a,name,(b+1)*sizeof(*p));return p;
}
static int directories(History *h,Stmt *s,int64_t id,const DsvmAnalysis *a,DirKey *keys)
{
    for(size_t i=0;i<a->count;i++){size_t d=a->entries[i].directory;if(d>=a->dir_count)return SQLITE_CORRUPT;keys[d].files++;}
    for(size_t i=a->dir_count;i--;){size_t p=a->dirs[i].directory.parent;if(p!=SIZE_MAX){if(p>=i)return SQLITE_CORRUPT;keys[p].files+=keys[i].files;}}
    for(size_t i=0;i<a->dir_count;i++){
        if(h_cancel(h))return SQLITE_INTERRUPT;
        const DsvmAnalysisDir *d=a->dirs+i;const wchar_t *path=d->directory.path;size_t p=d->directory.parent;
        if(p==SIZE_MAX){
            for(size_t j=0;j<a->root_count;j++)if(!wcscmp(path,a->roots[j].path)){keys[i].key=_wcsdup(a->roots[j].key);break;}
        }else {const wchar_t *leaf=wcsrchr(path,L'\\');if(!leaf)return SQLITE_CORRUPT;keys[i].key=child(keys[p].key,leaf+1);}
        if(!keys[i].key)return SQLITE_ERROR;
        TRY(sqlite3_bind_int64(s,1,id));TRY(h_num(s,2,i));TRY(h_text(s,3,keys[i].key));TRY(h_text(s,4,path));
        TRY(p==SIZE_MAX?sqlite3_bind_null(s,5):h_num(s,5,p));TRY(h_num(s,6,keys[i].files));TRY(h_num(s,7,d->directory.tree_bytes));
        TRY(h_num(s,8,d->path_allocated));TRY(h_num(s,9,d->unknown_allocation));TRY(h_num(s,10,d->unique_logical));TRY(h_num(s,11,d->unique_allocated));
        TRY(h_done(s));
    }
    return 0;
}
static int object(Stmt *s,int64_t id,size_t index,const DsvmEntry *e)
{
    const DsvmFile *f=&e->file;
    TRY(sqlite3_bind_int64(s,1,id));TRY(h_num(s,2,index));TRY(h_text(s,3,f->volume_guid));
    TRY(f->identity_known?sqlite3_bind_blob(s,4,f->file_id,16,SQLITE_TRANSIENT):sqlite3_bind_null(s,4));
    TRY(h_num(s,5,h_ticks(f->created)));TRY(h_num(s,6,f->logical_bytes));
    TRY(f->allocated_known?h_num(s,7,f->allocated_bytes):sqlite3_bind_null(s,7));
    TRY(h_num(s,8,h_ticks(f->modified)));TRY(h_num(s,9,f->attributes));TRY(h_num(s,10,f->links));
    TRY(h_num(s,11,f->identity_known && e->consistent && f->volume_guid && *f->volume_guid && h_ticks(f->created)));
    return h_done(s);
}
static int pathname(Stmt *s,int64_t id,const DsvmAnalysis *a,const DsvmEntry *e,const wchar_t *key)
{
    const DsvmFile *f=&e->file;
    TRY(sqlite3_bind_int64(s,1,id));TRY(h_num(s,2,e->owner));TRY(h_num(s,3,e->directory));TRY(h_text(s,4,key));
    TRY(h_text(s,5,f->path));TRY(h_text(s,6,f->name));TRY(h_text(s,7,f->extension));
    TRY(h_text(s,8,e->usage<a->usage_count?a->usage[e->usage].name:NULL));
    TRY(h_text(s,9,e->format<a->format_count?a->format[e->format].name:NULL));return h_done(s);
}
static int write_all(History *h,Writer *w,const DsvmAnalysis *a,const wchar_t *scope,DirKey *keys,int64_t *id)
{
    TRY(h_prepare(h,"INSERT INTO snapshots VALUES(NULL,?,?,?,'" DSVM_HISTORY_VERSION "',1,?,?,?,1,?,?,?,?,?,?,?,?,?,?)",&w->snap));
    TRY(h_prepare(h,"INSERT INTO roots VALUES(?,?,?,?,?,?,?,?,?,?)",&w->root));
    TRY(h_prepare(h,"INSERT INTO dirs VALUES(?,?,?,?,?,?,?,?,?,?,?)",&w->dir));
    TRY(h_prepare(h,"INSERT INTO objects VALUES(?,?,?,?,?,?,?,?,?,?,?)",&w->obj));
    TRY(h_prepare(h,"INSERT INTO paths VALUES(?,?,?,?,?,?,?,?,?)",&w->path));
    TRY(header(h,w,a,scope,id));
    for(size_t j=0;j<a->root_count;j++)TRY(write_root(w->root,*id,a->roots+j));
    if(a->progress.phase==DSVM_STOPPED||a->progress.phase==DSVM_ERROR)return 0; /* Summary only. */
    TRY(directories(h,w->dir,*id,a,keys));
    for(size_t i=0;i<a->count;i++){
        if(h_cancel(h))return SQLITE_INTERRUPT;
        const DsvmEntry *e=a->entries+i;
        if(e->owner>i||e->directory>=a->dir_count)return SQLITE_CORRUPT;
        if(e->owner==i)TRY(object(w->obj,*id,i,e));
        wchar_t *key=child(keys[e->directory].key,e->file.name);if(!key)return SQLITE_NOMEM;
        int rc=pathname(w->path,*id,a,e,key);free(key);if(rc)return rc;
    }
    return 0;
}
int hist_save(History *h,const DsvmAnalysis *a,const wchar_t *scope,int64_t *id,HistError *error)
{
    *id=0;if(!scope||!a||a->progress.phase<DSVM_DONE)return h_error(h,error,SQLITE_MISUSE,L"No terminal scan to save");
    Writer w={0};DirKey *keys=calloc(a->dir_count?a->dir_count:1,sizeof(*keys));if(!keys)return h_error(h,error,SQLITE_NOMEM,NULL);
    int rc=h_exec(h,"BEGIN IMMEDIATE");int64_t inserted=0;
    if(!rc)rc=write_all(h,&w,a,scope,keys,&inserted);
    for(size_t i=0;i<a->dir_count;i++)free(keys[i].key);
    free(keys);
    sqlite3_finalize(w.snap);sqlite3_finalize(w.root);sqlite3_finalize(w.dir);sqlite3_finalize(w.obj);sqlite3_finalize(w.path);
    if(!rc && h_cancel(h))rc=SQLITE_INTERRUPT;
    if(!rc)rc=h_exec(h,"COMMIT");
    if(rc){h_error(h,error,rc,NULL);h_exec(h,"ROLLBACK");}else *id=inserted;
    return rc;
}
