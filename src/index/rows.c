#include "private.h"
typedef sqlite3_stmt St;
static int64_t ticks(FILETIME t){return (int64_t)(((uint64_t)t.dwHighDateTime<<32)|t.dwLowDateTime);}
static FILETIME stamp(int64_t t){return (FILETIME){(DWORD)t,(DWORD)((uint64_t)t>>32)};}
static int id(St *q,int i,const void *p){return sqlite3_bind_blob(q,i,p,16,SQLITE_TRANSIENT);}
static bool component(const wchar_t *name)
{
    return name && *name && wcscmp(name,L".") && wcscmp(name,L"..") && !wcspbrk(name,L"\\/:*?<>|\"");
}
/* A writer can already be open at baseline. Keep common long-lived outputs
   under observation even when no new data reason arrives in this interval. */
static bool volatile_name(const DsvmFile *f)
{
    static const wchar_t *const suffix[]={L"log",L"part",L"partial",L"download",L"crdownload",
        L"db",L"db-wal",L"sqlite",L"sqlite-wal",L"sqlite3",L"sqlite3-wal",L"tmp"};
    if(!*f->extension)return false;
    for(size_t i=0;i<sizeof(suffix)/sizeof(*suffix);i++)
        if(!_wcsicmp(f->extension,suffix[i]))return true;
    return false;
}
int ix_write(IxRun *r,const DsvmAnalysis *a,int64_t existing,bool hot)
{
    IxDb *x=&r->store;int rc=0;St *dir=NULL,*obj=NULL,*name=NULL,*update=NULL;
    int64_t *ids=calloc(a->dir_count,sizeof(*ids));
    BYTE *watch=calloc(a->dir_count,1);
    if(!ids || !watch){free(ids);free(watch);return SQLITE_NOMEM;}
    for(size_t i=0;i<a->count;i++){
        const DsvmEntry *e=a->entries+i;
        if(e->directory>=a->dir_count){rc=SQLITE_CORRUPT;goto done;}
        if(!watch[e->directory] && volatile_name(&e->file))watch[e->directory]=1;
    }
    IX_TRY(ix_prepare(x,"INSERT INTO dirs(s,parent,name,fid,birth,mtime,attrs,direct,tree,hot,dirty) VALUES(?,?,?,?,?,?,?,?,?,?,?)",&dir));
    IX_TRY(ix_prepare(x,"UPDATE dirs SET birth=?5,mtime=?6,attrs=?7,direct=?8,tree=?9,dirty=-1,hot=max(hot,?10) WHERE s=?1 AND n=?2 AND fid=?4",&update));
    IX_TRY(ix_prepare(x,"INSERT INTO objects VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(s,fid) DO UPDATE SET "
        "size=excluded.size,alloc=excluded.alloc,birth=excluded.birth,mtime=excluded.mtime,ctime=excluded.ctime,"
        "attrs=excluded.attrs,links=excluded.links",&obj));
    IX_TRY(ix_prepare(x,"INSERT INTO names VALUES(?,?,?,?,?,?)",&name));
    for(size_t i=0;i<a->dir_count;i++){
        const DsvmDirectory *d=&a->dirs[i].directory;
        if(!d->identified || d->identity.VolumeSerialNumber!=r->identity.VolumeSerialNumber){rc=SQLITE_MISMATCH;goto done;}
        bool reuse=!i && existing;St *st=reuse?update:dir;
        IX_TRY(sqlite3_bind_int64(st,1,x->sid));
        if(reuse)IX_TRY(sqlite3_bind_int64(st,2,existing));
        else{
            if(i)IX_TRY(sqlite3_bind_int64(st,2,ids[d->parent]));
            else IX_TRY(sqlite3_bind_null(st,2));
            IX_TRY(ix_text(st,3,i?wcsrchr(d->path,L'\\')+1:L""));
            IX_TRY(sqlite3_bind_int(st,11,existing?-1:0));
        }
        IX_TRY(sqlite3_bind_int(st,10,hot || watch[i]));
        IX_TRY(id(st,4,&d->identity.FileId));IX_TRY(sqlite3_bind_int64(st,5,ticks(d->created)));
        IX_TRY(sqlite3_bind_int64(st,6,ticks(d->modified)));IX_TRY(ix_num(st,7,d->attributes));
        IX_TRY(ix_num(st,8,d->direct_bytes));IX_TRY(ix_num(st,9,d->tree_bytes));
        IX_TRY(ix_step(st));
        if(sqlite3_changes(x->db)!=1){rc=SQLITE_MISMATCH;goto done;}
        ids[i]=reuse?existing:sqlite3_last_insert_rowid(x->db);
    }
    for(size_t i=0;i<a->count;i++){
        const DsvmEntry *e=a->entries+i;const DsvmFile *f=&e->file;
        if(!f->identity_known || f->volume_serial!=r->identity.VolumeSerialNumber){rc=SQLITE_MISMATCH;goto done;}
        if(e->owner==i){
            IX_TRY(sqlite3_bind_int64(obj,1,x->sid));IX_TRY(id(obj,2,f->file_id));IX_TRY(ix_num(obj,3,f->logical_bytes));
            if(f->allocated_known)IX_TRY(ix_num(obj,4,f->allocated_bytes));
            else IX_TRY(sqlite3_bind_null(obj,4));
            IX_TRY(sqlite3_bind_int64(obj,5,ticks(f->created)));IX_TRY(sqlite3_bind_int64(obj,6,ticks(f->modified)));
            if(f->change_known)IX_TRY(sqlite3_bind_int64(obj,7,f->change_time));else IX_TRY(sqlite3_bind_null(obj,7));
            IX_TRY(ix_num(obj,8,f->attributes));IX_TRY(ix_num(obj,9,f->links));IX_TRY(ix_step(obj));
        }
        IX_TRY(sqlite3_bind_int64(name,1,x->sid));IX_TRY(sqlite3_bind_int64(name,2,ids[e->directory]));
        IX_TRY(ix_text(name,3,f->name));IX_TRY(id(name,4,f->file_id));IX_TRY(ix_text(name,5,a->usage[e->usage].name));
        IX_TRY(ix_text(name,6,a->format[e->format].name));IX_TRY(ix_step(name));
        if((i&255)==0 && ix_stopped(x->cancel)){rc=SQLITE_INTERRUPT;goto done;}
    }
done:
    sqlite3_finalize(dir);sqlite3_finalize(update);sqlite3_finalize(obj);sqlite3_finalize(name);
    free(watch);free(ids);return rc;
}

typedef struct {
    int64_t n;
    int dirty;
    bool covered,hot;
    uint64_t direct,tree;
} Slot;
static size_t find_slot(Slot *slots,size_t size,int64_t n)
{
    size_t lo=0,hi=size;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(slots[mid].n<n)lo=mid+1;else hi=mid;}
    return lo<size && slots[lo].n==n?lo:SIZE_MAX;
}
static int directory_rows(IxRun *r,DsvmAnalysis *a,Slot **slots)
{
    IxDb *x=&r->store;size_t cap=0,scap=0;St *st=NULL;int rc;
    IX_TRY(ix_prepare(x,"SELECT n,parent,name,fid,birth,mtime,attrs,direct,tree,dirty,hot FROM dirs WHERE s=? ORDER BY n",&st));
    IX_TRY(sqlite3_bind_int64(st,1,x->sid));
    while((rc=sqlite3_step(st))==SQLITE_ROW){
        size_t i=a->dir_count;
        DsvmAnalysisDir *dirs=ds_grow(a->dirs,i,&cap,sizeof(*dirs));
        if(!dirs){rc=SQLITE_NOMEM;goto done;}a->dirs=dirs;
        Slot *all=ds_grow(*slots,i,&scap,sizeof(Slot));
        if(!all){rc=SQLITE_NOMEM;goto done;}*slots=all;
        Slot *b=all+i;*b=(Slot){0};b->n=sqlite3_column_int64(st,0);
        b->direct=sqlite3_column_int64(st,7);b->tree=sqlite3_column_int64(st,8);
        b->dirty=sqlite3_column_int(st,9);b->hot=sqlite3_column_int(st,10)!=0;
        dirs[i]=(DsvmAnalysisDir){0};DsvmDirectory *d=&dirs[i].directory;
        const wchar_t *leaf=sqlite3_column_text16(st,2);
        if(sqlite3_column_bytes(st,3)!=16 || b->n<=0 || (!i && sqlite3_column_type(st,1)!=SQLITE_NULL)){rc=SQLITE_CORRUPT;goto done;}
        d->parent=i?find_slot(all,i,sqlite3_column_int64(st,1)):SIZE_MAX;
        if(i && (d->parent==SIZE_MAX || !component(leaf))){rc=SQLITE_CORRUPT;goto done;}
        if(i)b->covered=all[d->parent].covered || all[d->parent].dirty==2;
        d->path=i?ds_join(dirs[d->parent].directory.path,leaf):_wcsdup(r->root);
        if(!d->path){rc=SQLITE_NOMEM;goto done;}
        a->dir_count++;
        d->identified=true;d->identity.VolumeSerialNumber=r->identity.VolumeSerialNumber;
        memcpy(&d->identity.FileId,sqlite3_column_blob(st,3),16);
        if(!i && memcmp(&d->identity,&r->identity,sizeof(r->identity))){rc=SQLITE_CORRUPT;goto done;}
        d->created=stamp(sqlite3_column_int64(st,4));d->modified=stamp(sqlite3_column_int64(st,5));
        d->attributes=(DWORD)sqlite3_column_int64(st,6);
    }
    if(rc==SQLITE_DONE)rc=a->dir_count?0:SQLITE_CORRUPT;
done:
    sqlite3_finalize(st);return rc;
}
static int root_data(IxRun *r,DsvmAnalysis *a)
{
    a->deep=true;a->scope_resolved=true;a->started=stamp((int64_t)r->started);
    memcpy(a->rule_digest,r->digest,32);
    a->volumes=calloc(1,sizeof(*a->volumes));a->roots=calloc(1,sizeof(*a->roots));
    if(!a->volumes || !a->roots)return SQLITE_NOMEM;
    a->root_count=a->volume_count=1;
    a->volumes[0]=_wcsdup(r->volume.guid);
    a->roots[0].volume=r->volume;a->roots[0].path=_wcsdup(r->root);
    DsGuard guard={0};
    if(ds_guard_open(r->root,0,true,&guard) || !guard.h || guard.h==INVALID_HANDLE_VALUE){ds_guard_close(&guard);return SQLITE_IOERR;}
    DWORD n=GetFinalPathNameByHandleW(guard.h,NULL,0,VOLUME_NAME_GUID);
    wchar_t *key=a->roots[0].key=n?calloc(n,sizeof(*key)):NULL;
    DWORD got=key?GetFinalPathNameByHandleW(guard.h,key,n,VOLUME_NAME_GUID):0;
    ds_guard_close(&guard);
    return a->volumes[0] && a->roots[0].path && got && got<n?0:SQLITE_IOERR;
}
int ix_materialize(IxRun *r,DsvmAnalysis *a)
{
    Slot *slots=NULL;IxDb *x=&r->store;St *st=NULL,*upd=NULL;int rc;
    DsRules *rules=NULL;size_t bad=0,cap=0;BYTE hash[32]={0};
    IX_TRY(root_data(r,a));IX_TRY(directory_rows(r,a,&slots));
    IX_TRY(ix_prepare(x,"SELECT p.d,p.name,p.fid,o.size,o.alloc,o.birth,o.mtime,o.ctime,o.attrs,o.links FROM names p "
        "JOIN objects o ON o.s=p.s AND o.fid=p.fid WHERE p.s=?",&st));
    IX_TRY(sqlite3_bind_int64(st,1,x->sid));
    while((rc=sqlite3_step(st))==SQLITE_ROW){
        size_t d=find_slot(slots,a->dir_count,sqlite3_column_int64(st,0));
        const wchar_t *leaf=sqlite3_column_text16(st,1);
        if(d==SIZE_MAX || !component(leaf) || sqlite3_column_bytes(st,2)!=16 ||
           sqlite3_column_int64(st,3)<0 || sqlite3_column_int64(st,4)<0){rc=SQLITE_CORRUPT;goto done;}
        DsvmEntry *entries=ds_grow(a->entries,a->count,&cap,sizeof(*entries));
        if(!entries){rc=SQLITE_NOMEM;goto done;}
        if(!slots[d].dirty && r->info.actual==IX_DELTA)r->info.reused++;
        a->entries=entries;DsvmEntry *e=entries+a->count++;*e=(DsvmEntry){0};e->directory=d;
        DsvmFile *f=&e->file;f->directory_index=d;f->volume_guid=a->volumes[0];
        f->path=ds_join(a->dirs[d].directory.path,leaf);
        if(!f->path){rc=SQLITE_NOMEM;goto done;}
        f->name=wcsrchr(f->path,L'\\')+1;
        const wchar_t *dot=wcsrchr(f->name,L'.');f->extension=dot && dot!=f->name?dot+1:L"";
        f->identity_known=true;f->volume_serial=r->identity.VolumeSerialNumber;
        memcpy(f->file_id,sqlite3_column_blob(st,2),16);
        f->logical_bytes=sqlite3_column_int64(st,3);
        f->allocated_known=sqlite3_column_type(st,4)!=SQLITE_NULL;f->allocated_bytes=sqlite3_column_int64(st,4);
        f->created=stamp(sqlite3_column_int64(st,5));f->modified=stamp(sqlite3_column_int64(st,6));
        f->change_known=sqlite3_column_type(st,7)!=SQLITE_NULL;f->change_time=sqlite3_column_int64(st,7);
        f->attributes=(DWORD)sqlite3_column_int64(st,8);f->links=(DWORD)sqlite3_column_int64(st,9);
    }
    if(rc!=SQLITE_DONE)goto done;
    if(ds_rules_load(r->options->rules_file,&rules,&bad,hash) || memcmp(hash,r->digest,32)){rc=SQLITE_MISMATCH;goto done;}
    a->progress.reused=r->info.reused;
    DWORD err=ds_recount(a,r->options,rules);
    if(err){rc=err==ERROR_CANCELLED?SQLITE_INTERRUPT:SQLITE_CORRUPT;goto done;}
    IX_TRY(ix_prepare(x,"UPDATE dirs SET direct=?,tree=? WHERE s=? AND n=?",&upd));
    for(size_t i=0;i<a->dir_count;i++){
        DsvmDirectory *d=&a->dirs[i].directory;
        if(slots[i].direct==d->direct_bytes && slots[i].tree==d->tree_bytes)continue;
        if(!r->changed){rc=SQLITE_CORRUPT;goto done;}
        IX_TRY(ix_num(upd,1,d->direct_bytes));IX_TRY(ix_num(upd,2,d->tree_bytes));
        IX_TRY(sqlite3_bind_int64(upd,3,x->sid));IX_TRY(sqlite3_bind_int64(upd,4,slots[i].n));IX_TRY(ix_step(upd));
    }
    a->progress.phase=DSVM_DONE;a->progress.complete=true;GetSystemTimeAsFileTime(&a->finished);rc=0;
done:
    ds_rules_free(rules);sqlite3_finalize(st);sqlite3_finalize(upd);free(slots);return rc;
}
typedef struct {IxRun *r;St *mark;} Receiver;
static bool receive(const IxEvent *event,void *arg)
{
    Receiver *b=arg;St *q=b->mark;
    bool folder=(event->attr&FILE_ATTRIBUTE_DIRECTORY)!=0;
    bool tree=folder && (event->reason&0x00103f00u);
    bool hot=!(event->reason&0x80000000u);
    return !ix_stopped(b->r->store.cancel) && !sqlite3_bind_int64(q,1,b->r->store.sid) &&
        !id(q,2,event->parent) && !id(q,3,event->file) && !sqlite3_bind_int(q,4,tree?2:1) &&
        !sqlite3_bind_int(q,5,hot) && !sqlite3_bind_int(q,6,folder) && !ix_step(q);
}
unsigned ix_events(IxRun *r,IxMark *from,const IxMark *to)
{
    if(from->id!=to->id)return IX_CHANGED;
    if(from->next<to->first || from->next<to->lowest || from->next>to->next)return IX_TRUNCATED;
    if(from->next==to->next)return 0;
    Receiver b={r,NULL};
    /* Only persist marks against rows belonging to this scope. No journal names are copied. */
    if(ix_prepare(&r->store,"UPDATE dirs SET dirty=max(dirty,?4),hot=max(hot,?5) WHERE s=?1 AND n IN ("
        "SELECT n FROM dirs WHERE s=?1 AND fid=?2 UNION SELECT d FROM names WHERE s=?1 AND fid=?3 "
        "UNION SELECT CASE WHEN ?4=2 AND parent IS NOT NULL THEN parent ELSE n END FROM dirs WHERE s=?1 AND fid=?3 AND ?6)",&b.mark))
        return IX_STORAGE;
    unsigned why=r->source.read(r->source.context,from->id,from->next,to->next,receive,&b,&r->info.system_error);
    sqlite3_finalize(b.mark);
    if(!why)*from=*to;
    return why;
}
static int clear_rows(IxDb *x,const char *sql,int64_t n)
{
    St *st=NULL;int rc;IX_TRY(ix_prepare(x,sql,&st));
    IX_TRY(sqlite3_bind_int64(st,1,n));IX_TRY(ix_step(st));
done:
    sqlite3_finalize(st);return rc;
}
unsigned ix_refresh(IxRun *r,bool delta,bool *touched)
{
    IxDb *x=&r->store;Slot *slots=NULL;DsvmAnalysis dirs={0};St *st=NULL;
    unsigned why=IX_STORAGE;int rc;
    *touched=false;
    IX_TRY(ix_prepare(x,"SELECT 1 FROM dirs WHERE s=? AND dirty>0 LIMIT 1",&st));
    IX_TRY(sqlite3_bind_int64(st,1,x->sid));
    rc=sqlite3_step(st);
    if(rc==SQLITE_DONE){why=0;goto done;}
    if(rc!=SQLITE_ROW)goto done;
    sqlite3_finalize(st);st=NULL;
    IX_TRY(directory_rows(r,&dirs,&slots));
    if(delta && slots[0].dirty==2){why=IX_SUBTREE;goto done;}
    if(delta && !r->changed){
        /* Even a small journal can cover all populated directories. Choose the full engine early. */
        IX_TRY(ix_prepare(x,"SELECT 1 FROM dirs d WHERE d.s=? AND d.dirty=0 AND EXISTS(SELECT 1 FROM names WHERE names.d=d.n) LIMIT 1",&st));
        IX_TRY(sqlite3_bind_int64(st,1,x->sid));rc=sqlite3_step(st);
        if(rc==SQLITE_DONE){why=IX_SUBTREE;goto done;}
        if(rc!=SQLITE_ROW)goto done;
        sqlite3_finalize(st);st=NULL;
    }
    *touched=r->changed=true;
    ULONGLONG erased=ix_millis();
    for(size_t i=dirs.dir_count;i;i--){
        Slot *b=slots+i-1;
        if(b->covered)IX_TRY(clear_rows(x,"DELETE FROM dirs WHERE n=?",b->n));
    }
    r->info.write_ms+=ix_millis()-erased;
    for(size_t i=0;i<dirs.dir_count;i++){
        Slot *b=slots+i;if(b->dirty<=0 || b->covered)continue;
        DsvmDirectory *d=&dirs.dirs[i].directory;
        DsvmTaskOptions opt=*r->options;opt.direct_only=b->dirty==1;opt.accept_root=NULL;
        DsvmAnalysis patch={0};const wchar_t *path=d->path;
        DsGuard pin={0};FILE_ID_INFO actual;
        if(ds_guard_open(path,0,true,&pin) || !GetFileInformationByHandleEx(pin.h,FileIdInfo,&actual,sizeof(actual)) ||
            memcmp(&d->identity,&actual,sizeof(actual))){
            ds_guard_close(&pin);why=IX_IDENTITY;goto done;
        }
        ULONGLONG read_start=ix_millis();
        dsvm_analyze(&path,1,&opt,&patch);ds_guard_close(&pin);r->info.examined+=patch.count;
        r->info.metadata_ms+=ix_millis()-read_start;
        if(!hist_complete(&patch) || patch.unknown_identity || !patch.dir_count ||
           memcmp(&patch.dirs[0].directory.identity,&d->identity,sizeof(d->identity)) ||
           _wcsicmp(patch.roots[0].volume.guid,r->volume.guid) || memcmp(patch.rule_digest,r->digest,32)){
            why=patch.progress.phase==DSVM_STOPPED?IX_CANCEL:IX_IDENTITY;
            dsvm_analysis_free(&patch);goto done;
        }
        ULONGLONG tick=ix_millis();
        rc=clear_rows(x,"DELETE FROM names WHERE d=?",b->n);
        if(!rc)rc=ix_write(r,&patch,b->n,b->hot);
        dsvm_analysis_free(&patch);if(rc)goto done;
        r->info.write_ms+=ix_millis()-tick;
    }
    erased=ix_millis();
    IX_TRY(clear_rows(x,"DELETE FROM objects WHERE s=? AND NOT EXISTS(SELECT 1 FROM names WHERE names.s=objects.s AND names.fid=objects.fid)",x->sid));
    r->info.write_ms+=ix_millis()-erased;
    why=IX_OK;
done:
    sqlite3_finalize(st);free(slots);dsvm_analysis_free(&dirs);
    return ix_stopped(x->cancel)?IX_CANCEL:why;
}
