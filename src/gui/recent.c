#include "hub.h"
/* Latest local results. A single writer transaction replaces a scope.
   Version 1 is a little-endian x64 stream of fields, never pointer images.
   The first part contains only media proofs and the compact drive previews. */
#include "cleanup_ui.h"
#include "history_ui.h"
#include "analysis_internal.h"
#include "sqlite3.h"
#include <string.h>
#define W(zh,en) ex_word(a,L##zh,L##en)
#define REQUIRE(x) do{if(!(x))return false;}while(0)
#define IO(x) REQUIRE(transfer(s,&(x),sizeof(x)))
#define STR(x) REQUIRE(string_io(s,&(x)))
enum { PREVIEW=1, LOAD, STORE, CLEAN_LOAD, CLEAN_STORE, CLEAR, BLOCK=262144 };
typedef struct Recent {
    int op,kind,error;
    bool any,offline,skipped,invalid;
    HANDLE thread,cancel;
    HWND window;
    wchar_t *path,*scope;
    Inventory *data;
    CleanupPage *clean;
    Summary cards[26];
    RcTop *top[26];wchar_t rankMedia[26][64];
    wchar_t media[26][64];
    uint64_t bytes;
} Recent;
typedef struct {
    sqlite3 *db;
    sqlite3_stmt *st;
    HANDLE cancel;
    int64_t id,part;
    size_t pos,limit;
    uint64_t left;
    bool reading,offline;
    BYTE data[BLOCK];
} Stream;
static bool stopped(const Stream *s){return WaitForSingleObject(s->cancel,0)==WAIT_OBJECT_0;}
static uint64_t checksum(const BYTE *src,size_t n,uint64_t part)
{
    uint64_t sum=14695981039346656037ULL^part;
    for(size_t i=0;i<n;i++)sum=(sum^src[i])*1099511628211ULL;
    return sum;
}
static bool block(Stream *s)
{
    REQUIRE(!stopped(s));
    sqlite3_stmt *p=s->st;
    REQUIRE(sqlite3_reset(p)==SQLITE_OK && sqlite3_bind_int64(p,1,s->id)==SQLITE_OK &&
            sqlite3_bind_int64(p,2,s->part)==SQLITE_OK);
    if(s->reading){
        REQUIRE(sqlite3_step(p)==SQLITE_ROW);
        int n=sqlite3_column_bytes(p,0);
        const void *v=sqlite3_column_blob(p,0);
        REQUIRE(n>0 && n<=BLOCK && v && checksum(v,(size_t)n,s->part)==(uint64_t)sqlite3_column_int64(p,1));
        memcpy(s->data,v,(size_t)n);s->limit=(size_t)n;
    }else{
        REQUIRE(sqlite3_bind_blob(p,3,s->data,(int)s->pos,SQLITE_STATIC)==SQLITE_OK &&
            sqlite3_bind_int64(p,4,(int64_t)checksum(s->data,s->pos,s->part))==SQLITE_OK &&
            sqlite3_step(p)==SQLITE_DONE);
        s->left+=s->pos;
        sqlite3_reset(p);sqlite3_clear_bindings(p);
    }
    s->part++;s->pos=0;return true;
}
static bool transfer(Stream *s,void *value,size_t bytes)
{
    BYTE *v=value;
    if(s->reading){REQUIRE(bytes<=s->left);s->left-=bytes;}
    while(bytes){
        if(s->pos==s->limit)REQUIRE(block(s));
        size_t n=s->limit-s->pos;if(n>bytes)n=bytes;
        if(s->reading)memcpy(v,s->data+s->pos,n);
        else memcpy(s->data+s->pos,v,n);
        s->pos+=n;bytes-=n;v+=n;
    }
    return true;
}
static bool string_io(Stream *s,wchar_t **value)
{
    uint64_t n=s->reading || !*value?0:wcslen(*value);
    IO(n);
    if(s->reading){
        REQUIRE(n<=s->left/2 && n<SIZE_MAX/2);
        *value=calloc((size_t)n+1,sizeof(wchar_t));REQUIRE(*value);
    }
    REQUIRE(transfer(s,*value,(size_t)n*2));
    return !s->reading || wcslen(*value)==n;
}
static bool array_io(Stream *s,void *ptr,size_t *count,size_t width,size_t least)
{
    size_t n=*count;IO(n);
    if(s->reading){
        REQUIRE(n<=s->left/least && n<=SIZE_MAX/width);
        void *p=n?calloc(n,width):NULL;REQUIRE(!n || p);
        memcpy(ptr,&p,sizeof(p));*count=n;
    }
    return true;
}
#define ARRAY(p,n,minSize) REQUIRE(array_io(s,&(p),&(n),sizeof(*(p)),minSize))
static bool categories(Stream *s,DsvmCategory **list,size_t *n)
{
    ARRAY(*list,*n,32);
    for(size_t i=0;i<*n;i++){
        DsvmCategory *v=*list+i;STR(v->name);IO(v->files);IO(v->logical);IO(v->charged);
    }
    return true;
}
static bool proof(Stream *s,const wchar_t *path,const wchar_t *guid,const FILE_ID_INFO *expected)
{
    const wchar_t *display=ex_path(path);
    REQUIRE(wcslen(display)>=3 && display[0]>=L'A' && display[0]<=L'Z' && display[1]==L':' && display[2]==L'\\');
    wchar_t root[]={display[0],L':',L'\\',0},current[64]={0};
    FILE_ID_INFO id={0},actual={0};
    DsGuard guard={0};wchar_t *extended=NULL;
    bool valid=GetVolumeNameForVolumeMountPointW(root,current,64) && (!guid || !_wcsicmp(current,guid)) &&
        !ds_path(display,&extended) && !ds_guard_open(extended,0,true,&guard) && guard.h && guard.h!=INVALID_HANDLE_VALUE &&
        GetFileInformationByHandleEx(guard.h,FileIdInfo,&actual,sizeof(actual));
    ds_guard_close(&guard);free(extended);
    if(!valid){s->offline=true;return false;}
    if(!s->reading)id=expected?*expected:actual;
    IO(id);
    if(memcmp(&actual,&id,sizeof(id))){s->offline=true;return false;}
    return true;
}
static bool preview(Stream *s,Inventory *inv,Recent *r,bool only)
{
    DsvmAnalysis *d=&inv->data;
    STR(inv->scope);IO(inv->verified);IO(inv->at);IO(d->started);IO(d->finished);
    IO(d->progress);IO(d->index);IO(d->deep);IO(d->duplicates);IO(d->scope_resolved);IO(d->rule_digest);IO(d->error);
    REQUIRE(d->progress.phase==DSVM_DONE || d->progress.phase==DSVM_INCOMPLETE);
    ARRAY(d->roots,d->root_count,128);REQUIRE(d->root_count);
    for(size_t i=0;i<d->root_count;i++){
        struct DsvmHistoryRoot *v=d->roots+i;
        STR(v->path);STR(v->key);IO(v->volume);
        REQUIRE(!v->volume.root[3] && !v->volume.guid[63] && !v->volume.label[MAX_PATH] &&
                !v->volume.filesystem[MAX_PATH] && *v->volume.guid);
        const FILE_ID_INFO *id=NULL;
        if(!s->reading){
            for(size_t j=0;j<d->dir_count;j++){
                DsvmDirectory *dir=&d->dirs[j].directory;
                if(dir->parent==SIZE_MAX && !_wcsicmp(dir->path,v->path) && dir->identified){id=&dir->identity;break;}
            }
            REQUIRE(id);
        }
        REQUIRE(proof(s,v->path,v->volume.guid,id));
    }
    if(s->reading){inv->cards=calloc(26,sizeof(Summary));REQUIRE(inv->cards);}
    REQUIRE(inv->cards);
    for(int k=0;k<26;k++){
        Summary *c=inv->cards+k;
        unsigned present=c->scope!=NULL;IO(present);if(!present)continue;
        STR(c->scope);IO(c->last.counts);IO(c->last.code);IO(c->allocated);IO(c->unknown);IO(c->elapsed);
        REQUIRE(categories(s,&c->usage,&c->usages) && categories(s,&c->format,&c->formats));
        if(s->reading){
            c->restored=true;c->at=inv->at;c->phase=d->progress.phase;c->index=d->index;c->verified=inv->verified;
            if(only && !r->cards[k].scope){
                const DsvmVolume *vol=NULL;
                for(size_t j=0;j<d->root_count;j++)
                    if(d->roots[j].volume.root[0]==L'A'+k)vol=&d->roots[j].volume;
                REQUIRE(vol && ex_path(c->scope)[0]==L'A'+k);
                gui_copy(r->media[k],vol->guid,64);r->cards[k]=*c;*c=(Summary){0};
            }
        }
    }
    return true;
}
/* previews are still part of the existing, local, opt-out results
   record. Only a root index plus ONE component is serialized, and only
   after the old media/file-ID checks. No new cache or background scan. */
static const wchar_t *short_child(const wchar_t *parent,const wchar_t *folder)
{
    size_t n=wcslen(parent);
    while(n>2&&parent[n-1]==L'\\')--n;
    if(_wcsnicmp(parent,folder,n))return NULL;
    if(!folder[n])return folder+n;
    if(folder[n]!=L'\\'||!folder[n+1]||wcspbrk(folder+n+1,L"\\/:"))return NULL;
    return folder+n+1;
}
static bool rank_item(Stream *s,const DsvmAnalysis *d,int k,RcFolder *f)
{
    unsigned root=0;wchar_t *leaf=NULL;
    if(!s->reading){
        for(root=0;root<d->root_count;root++){
            leaf=(wchar_t *)short_child(ex_path(d->roots[root].path),f->path);
            if(leaf)break;
        }
    }
    IO(root);REQUIRE(root<d->root_count);
    const wchar_t *base=ex_path(d->roots[root].path);
    REQUIRE(*base==L'A'+k&&d->roots[root].volume.root[0]==L'A'+k);
    IO(f->bytes);IO(f->logical);IO(f->files);IO(f->unknown);IO(f->index);
    uint32_t len=s->reading?0:(uint32_t)wcslen(leaf);IO(len);
    REQUIRE(len<=255);
    wchar_t name[256]={0};
    if(!s->reading)memcpy(name,leaf,len*sizeof(wchar_t));
    REQUIRE(transfer(s,name,len*sizeof(wchar_t)));
    REQUIRE(wcslen(name)==len&&!wcspbrk(name,L"\\/:")&&wcscmp(name,L".")&&wcscmp(name,L".."));
    if(s->reading){
        REQUIRE(wcslen(base)+len+2<=32768);
        f->path=len?ds_join(base,name):_wcsdup(base);
        REQUIRE(f->path);
        if(ds_protected_path(f->path)){free((void *)f->path);f->path=NULL;return false;}
        f->slot=k;
    }
    return true;
}
static bool ranks_one(Stream *s,const Inventory *inv,int k,RcTop *t)
{
    for(int m=0;m<2;m++){
        int n=t->count[m];IO(n);REQUIRE(n>=0&&n<=RC_RANKED);
        for(int i=0;i<n;i++){
            REQUIRE(rank_item(s,&inv->data,k,&t->items[m][i]));
            if(s->reading)++t->count[m];
        }
    }
    return true;
}
static bool ranks_io(Stream *s,Inventory *inv,Recent *r,bool take)
{
    for(int k=0;k<26;k++){
        uint8_t present=!s->reading&&inv->tops&&inv->tops[k].present?1:0;
        IO(present);REQUIRE(present<2);if(!present)continue;
        if(!s->reading){REQUIRE(ranks_one(s,inv,k,inv->tops+k));continue;}
        const DsvmVolume *vol=NULL;bool whole=false;
        for(size_t i=0;i<inv->data.root_count;i++){
            const struct DsvmHistoryRoot *root=inv->data.roots+i;
            if(root->volume.root[0]!=L'A'+k)continue;
            REQUIRE(!vol||!_wcsicmp(vol->guid,root->volume.guid));
            vol=&root->volume;whole|=wcslen(ex_path(root->path))==3;
        }
        REQUIRE(vol);
        RcTop *t=calloc(1,sizeof(*t));REQUIRE(t);
        t->present=true;t->at=inv->at;t->whole=whole;t->restored=true;
        t->partial=inv->data.progress.phase!=DSVM_DONE;
        if(!ranks_one(s,inv,k,t)){rc_top_destroy(t);return false;}
        if(take&&!r->top[k]){r->top[k]=t;gui_copy(r->rankMedia[k],vol->guid,64);}
        else rc_top_destroy(t);
    }
    return true;
}
static bool inventory_io(Stream *s,Inventory *inv)
{
    DsvmAnalysis *d=&inv->data;
    IO(inv->status.code);IO(inv->status.issuePath);
    REQUIRE(!inv->status.issuePath[1023]);
    if(s->reading){inv->status.counts=d->progress;inv->restored=true;}
    IO(d->path_allocated);IO(d->unique_logical);IO(d->unique_allocated);IO(d->unknown_identity);
    IO(d->unknown_allocation);IO(d->objects);
    ARRAY(d->volumes,d->volume_count,8);
    for(size_t i=0;i<d->volume_count;i++)STR(d->volumes[i]);
    REQUIRE(categories(s,&d->usage,&d->usage_count) && categories(s,&d->format,&d->format_count));
    ARRAY(d->dirs,d->dir_count,92);
    for(size_t i=0;i<d->dir_count;i++){
        DsvmAnalysisDir *v=d->dirs+i;DsvmDirectory *p=&v->directory;
        STR(p->path);IO(p->parent);IO(p->direct_bytes);IO(p->tree_bytes);IO(p->modified);IO(p->created);
        IO(p->attributes);IO(p->identity);IO(p->identified);IO(v->path_allocated);IO(v->unknown_allocation);
        IO(v->unique_logical);IO(v->unique_allocated);
        REQUIRE(p->parent==SIZE_MAX || p->parent<i);
    }
    ARRAY(d->entries,d->count,124);
    REQUIRE(d->progress.files==d->count);
    for(size_t i=0;i<d->count;i++){
        DsvmEntry *e=d->entries+i;DsvmFile *f=&e->file;
        IO(e->directory);IO(e->owner);IO(e->paths);IO(e->usage);IO(e->format);IO(e->consistent);
        REQUIRE(e->directory<d->dir_count && e->owner<=i && e->usage<d->usage_count && e->format<d->format_count &&
                e->paths<=d->count-i && (e->owner!=i || e->paths));
        IO(f->attributes);IO(f->created);IO(f->modified);IO(f->logical_bytes);IO(f->identity_known);
        IO(f->allocated_known);IO(f->volume_serial);IO(f->allocated_bytes);IO(f->file_id);IO(f->links);
        IO(f->change_known);IO(f->change_time);IO(f->directory_index);
        size_t vol=0;
        if(!s->reading)while(vol<d->volume_count && d->volumes[vol]!=f->volume_guid &&
                            wcscmp(d->volumes[vol],f->volume_guid))vol++;
        IO(vol);REQUIRE(vol<d->volume_count);
        wchar_t *leaf=(wchar_t *)f->name;
        if(!string_io(s,&leaf)){if(s->reading)free(leaf);return false;}
        if(s->reading){
            f->volume_guid=d->volumes[vol];f->directory=d->dirs[e->directory].directory.path;
            if(!*leaf || wcspbrk(leaf,L"\\/:") || !wcscmp(leaf,L"..") || !wcscmp(leaf,L".")){free(leaf);return false;}
            f->path=ds_join(f->directory,leaf);free(leaf);REQUIRE(f->path);
            f->name=wcsrchr(f->path,L'\\');REQUIRE(f->name);f->name++;
            const wchar_t *dot=wcsrchr(f->name,L'.');f->extension=dot && dot!=f->name?dot+1:L"";
        }
    }
    ARRAY(d->groups,d->group_count,72);
    for(size_t i=0;i<d->group_count;i++){
        DsvmGroup *g=d->groups+i;IO(g->sha256);IO(g->paths);IO(g->redundant_logical);
        IO(g->reclaim_known);IO(g->uncertain_objects);ARRAY(g->members,g->count,8);REQUIRE(g->count>=2);
        if(s->reading)g->capacity=g->count;
        for(size_t j=0;j<g->count;j++){IO(g->members[j]);REQUIRE(g->members[j]<d->count && d->entries[g->members[j]].paths);}
    }
    if(s->reading){
        for(size_t i=0;i<26;i++)summary_free(inv->cards+i);
        free(inv->cards);inv->cards=NULL;
        REQUIRE(!ex_index(inv));
    }
    return true;
}
#define RULE_WORDS(X) X(id) X(name) X(name_zh) X(purpose) X(purpose_zh) X(impact) X(impact_zh) X(target) X(match) X(exclude) X(process)
void recent_rules_free(CleanupPage *p)
{
    if(!p->restored)return;
    free(p->ruleText);p->ruleText=NULL;p->restored=false;
}
/* One owned buffer for immutable rule labels, independent of the detector. */
static bool rule_word(Stream *s,const wchar_t **value,wchar_t **next,uint64_t *room)
{
    if(!s->reading){
        wchar_t *text=(wchar_t *)*value;return string_io(s,&text);
    }
    uint64_t n=0;IO(n);REQUIRE(n<*room && n<=s->left/2);
    REQUIRE(transfer(s,*next,(size_t)n*2));
    (*next)[n]=0;REQUIRE(wcslen(*next)==n);
    *value=*next;*next+=n+1;*room-=n+1;return true;
}
static bool clean_io(Stream *s,CleanupPage *p)
{
    IO(p->scope);IO(p->at);IO(p->total);IO(p->groups);IO(p->result.partial);
    if(s->reading){p->restored=p->completed=true;p->expanded=CU_GROUPS;}
    ARRAY(p->result.items,p->result.count,85);
    uint64_t room=s->left/2;
    if(s->reading && room){p->ruleText=calloc((size_t)room,sizeof(wchar_t));REQUIRE(p->ruleText);}
    wchar_t *cursor=p->ruleText;
    bool seen[26]={0};
    for(size_t i=0;i<p->result.count;i++){
        CuCandidate *v=p->result.items+i;CuRule *rule=&v->rule;
        IO(v->id);STR(v->path);IO(v->totals);IO(v->status);IO(v->running);IO(v->error);IO(v->detected);
        IO(v->modified);IO(v->protected_entries);IO(v->unrecognized);IO(v->target_exists);
        IO(rule->version);IO(rule->category);IO(rule->risk);IO(rule->provider);IO(rule->kind);
        IO(rule->group);IO(rule->enabled);
        REQUIRE((unsigned)v->status<=CU_ERROR && (unsigned)rule->group<CU_GROUPS && (unsigned)v->running<=CU_UNCERTAIN);
#define WORD_IO(x) REQUIRE(rule_word(s,&rule->x,&cursor,&room));
        RULE_WORDS(WORD_IO)
#undef WORD_IO
        if(s->reading)p->group_count[rule->group]++;
        if(v->path && *v->path){
            const wchar_t *path=ex_path(v->path);
            int k=path[0]-L'A';
            if(k>=0 && k<26 && path[1]==L':' && !seen[k]){
                wchar_t root[]={path[0],L':',L'\\',0},guid[64]={0};
                if(!s->reading)REQUIRE(GetVolumeNameForVolumeMountPointW(root,guid,64));
                IO(guid);REQUIRE(!guid[63] && proof(s,root,guid,NULL));seen[k]=true;
            }
        }
    }
    return true;
}

static bool sql(sqlite3 *db,const char *statement)
{
    return sqlite3_exec(db,statement,NULL,NULL,NULL)==SQLITE_OK;
}
static int scalar(sqlite3 *db,const char *query)
{
    sqlite3_stmt *st=NULL;int n=-1;
    if(sqlite3_prepare_v2(db,query,-1,&st,NULL)==SQLITE_OK && sqlite3_step(st)==SQLITE_ROW)n=sqlite3_column_int(st,0);
    sqlite3_finalize(st);return n;
}
static bool setup(sqlite3 *db,bool create)
{
    sqlite3_busy_timeout(db,1800);
    REQUIRE(sql(db,"PRAGMA trusted_schema=OFF;PRAGMA foreign_keys=ON;PRAGMA synchronous=FULL;PRAGMA secure_delete=ON;"));
    if(create && !scalar(db,"PRAGMA application_id") && !scalar(db,"SELECT count(*) FROM sqlite_schema")){
        REQUIRE(sql(db,"BEGIN IMMEDIATE;"
            "CREATE TABLE results(id INTEGER PRIMARY KEY AUTOINCREMENT,scope TEXT NOT NULL,kind INTEGER NOT NULL,"
            "full INTEGER NOT NULL,bytes INTEGER NOT NULL,UNIQUE(scope,kind)) STRICT;"
            "CREATE TABLE blocks(id INTEGER REFERENCES results ON DELETE CASCADE,part INTEGER,data BLOB,sum INTEGER,"
            "PRIMARY KEY(id,part)) WITHOUT ROWID;"
            "PRAGMA application_id=1146312242;PRAGMA user_version=1;COMMIT;"));
    }
    return scalar(db,"PRAGMA application_id")==1146312242 && scalar(db,"PRAGMA user_version")==1;
}
static bool statement(sqlite3 *db,const char *query,sqlite3_stmt **out)
{
    sqlite3_finalize(*out);*out=NULL;return sqlite3_prepare_v2(db,query,-1,out,NULL)==SQLITE_OK;
}
static bool update(Recent *r,Stream *s)
{
    sqlite3 *db=s->db;
    bool clean=r->op==CLEAN_STORE;
    bool full=clean?!r->clean->result.partial:r->data->data.progress.phase==DSVM_DONE;
    REQUIRE(sql(db,"BEGIN IMMEDIATE"));
    REQUIRE(statement(db,"SELECT full FROM results WHERE full>=0 AND scope=? AND kind=?",&s->st));
    REQUIRE(!sqlite3_bind_text16(s->st,1,r->scope,-1,SQLITE_STATIC) && !sqlite3_bind_int(s->st,2,r->kind));
    int rc=sqlite3_step(s->st);
    if(rc==SQLITE_ROW && !full && sqlite3_column_int(s->st,0)){
        r->skipped=true;return sql(db,"ROLLBACK");
    }
    REQUIRE(rc==SQLITE_DONE || rc==SQLITE_ROW);
    REQUIRE(statement(db,"DELETE FROM results WHERE scope=? AND kind=?",&s->st));
    REQUIRE(!sqlite3_bind_text16(s->st,1,r->scope,-1,SQLITE_STATIC) && !sqlite3_bind_int(s->st,2,r->kind) &&
            sqlite3_step(s->st)==SQLITE_DONE);
    REQUIRE(statement(db,"INSERT INTO results(scope,kind,full,bytes) VALUES(?,?,?,0)",&s->st));
    REQUIRE(!sqlite3_bind_text16(s->st,1,r->scope,-1,SQLITE_STATIC) && !sqlite3_bind_int(s->st,2,r->kind) &&
            !sqlite3_bind_int(s->st,3,(int)full) && sqlite3_step(s->st)==SQLITE_DONE);
    s->id=sqlite3_last_insert_rowid(db);s->limit=BLOCK;
    REQUIRE(statement(db,"INSERT INTO blocks VALUES(?,?,?,?)",&s->st));
    unsigned format=clean?0x09200001u:0x09200002u;IO(format);IO(r->kind);
    if(clean)REQUIRE(clean_io(s,r->clean));
    else REQUIRE(preview(s,r->data,r,false) && ranks_io(s,r->data,r,false) && inventory_io(s,r->data));
    REQUIRE(block(s) && statement(db,"UPDATE results SET bytes=? WHERE id=?",&s->st));
    REQUIRE(!sqlite3_bind_int64(s->st,1,(int64_t)s->left) && !sqlite3_bind_int64(s->st,2,s->id) &&
            sqlite3_step(s->st)==SQLITE_DONE);
    REQUIRE(!stopped(s) && sql(db,"COMMIT"));r->any=true;return true;
}
static bool restore_one(Recent *r,Stream *s,int kind,const wchar_t *key)
{
    unsigned format=0;int type=0;IO(format);IO(type);
    REQUIRE((format==0x09200001||(kind!=4&&format==0x09200002)) && kind==type);
    if(kind==4){
        r->clean=calloc(1,sizeof(CleanupPage));REQUIRE(r->clean && clean_io(s,r->clean) && !s->left);
    }else{
        REQUIRE(kind==1 || kind==3);
        Inventory *inv=calloc(1,sizeof(*inv));REQUIRE(inv);
        bool ok=preview(s,inv,r,r->op==PREVIEW) && !wcscmp(key,inv->scope) && inv->verified==(kind==3);
        if(ok&&format==0x09200002)ok=ranks_io(s,inv,r,r->op==PREVIEW);
        if(ok && r->op!=PREVIEW)ok=inventory_io(s,inv) && !s->left;
        if(ok && r->op!=PREVIEW)r->data=inv;
        else {ex_inventory_free(inv);free(inv);}
        REQUIRE(ok);
    }
    return true;
}
static bool load_records(Recent *r,Stream *s,sqlite3_stmt *rows)
{
    s->reading=true;
    REQUIRE(statement(s->db,"SELECT data,sum FROM blocks WHERE id=? AND part=?",&s->st));
    int rc;
    while((rc=sqlite3_step(rows))==SQLITE_ROW){
        r->any=true;
        int kind=sqlite3_column_int(rows,1);
        const wchar_t *scope=sqlite3_column_text16(rows,3);
        REQUIRE(scope);
        if((kind==4)!=(r->op==CLEAN_LOAD) || (r->kind==3 && kind!=3) ||
           (r->scope && wcscmp(r->scope,scope)))continue;
        s->id=sqlite3_column_int64(rows,0);s->part=0;s->limit=s->pos=0;s->offline=false;
        s->left=(uint64_t)sqlite3_column_int64(rows,2);
        if(!restore_one(r,s,kind,scope)){
            if(!s->offline)return false;
            r->offline=true;
            if(kind==4)return true;
            continue;
        }
        if(r->op!=PREVIEW)return true;
    }
    return rc==SQLITE_DONE;
}
static int progress_sql(void *p){return stopped(p);}
static bool run_db(Recent *r,Stream *s)
{
    bool write=r->op==STORE || r->op==CLEAN_STORE;
    REQUIRE(setup(s->db,write));
    sqlite3_progress_handler(s->db,4000,progress_sql,s);
    if(write)return update(r,s);
    if(r->op==CLEAR){
        REQUIRE(sql(s->db,"BEGIN IMMEDIATE;DELETE FROM results;COMMIT;"));
        return sql(s->db,"VACUUM");
    }
    sqlite3_stmt *rows=NULL;
    REQUIRE(sql(s->db,"BEGIN") && statement(s->db,"SELECT id,kind,bytes,scope FROM results WHERE full>=0 ORDER BY id DESC",&rows));
    bool ok=load_records(r,s,rows);
    sqlite3_finalize(rows);return ok;
}
static uint64_t occupied(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA f;
    if(!GetFileAttributesExW(path,GetFileExInfoStandard,&f))return 0;
    return ((uint64_t)f.nFileSizeHigh<<32)|f.nFileSizeLow;
}
static DWORD WINAPI database_worker(void *ctx)
{
    Recent *r=ctx;
    Stream *s=calloc(1,sizeof(*s));
    DsGuard pin={0};wchar_t *wide=NULL;char *utf=NULL;
    bool write=r->op==STORE || r->op==CLEAN_STORE;
    int rc=s?ds_db_filename(r->path,write,&wide,&utf,&pin):SQLITE_NOMEM;
    if(!rc){
        s->cancel=r->cancel;
        rc=sqlite3_open_v2(utf,&s->db,SQLITE_OPEN_READWRITE|(write?SQLITE_OPEN_CREATE:0)|SQLITE_OPEN_NOMUTEX,NULL);
        if(!rc && !run_db(r,s)){
            rc=sqlite3_errcode(s->db);if(!rc || rc==SQLITE_ROW || rc==SQLITE_DONE)rc=SQLITE_CORRUPT;
            if(stopped(s))rc=SQLITE_INTERRUPT;
            r->offline|=s->offline;
        }
        sqlite3_finalize(s->st);
        if(s->db){sqlite3_progress_handler(s->db,0,NULL,NULL);sqlite3_close(s->db);}
    }
    free(s);free(wide);free(utf);ds_guard_close(&pin);
    r->bytes=occupied(r->path);r->error=rc;
    PostMessageW(r->window,WM_APP+43,0,0);
    return 0;
}
static void release(Recent *r)
{
    if(r->thread)CloseHandle(r->thread);
    if(r->cancel)CloseHandle(r->cancel);
    if(r->op==LOAD && r->data){ex_inventory_free(r->data);free(r->data);}
    if(r->op==CLEAN_LOAD && r->clean){recent_rules_free(r->clean);cu_dispose(&r->clean->result);free(r->clean);}
    for(int i=0;i<26;i++){summary_free(r->cards+i);rc_top_destroy(r->top[i]);}
    free(r->path);free(r->scope);free(r);
}
static wchar_t *filename(App *a)
{
    wchar_t *p=wcsrchr(a->settingsPath,L'\\');if(!p)return NULL;
    size_t n=(size_t)(p-a->settingsPath)+1;
    wchar_t *out=calloc(n+12,sizeof(wchar_t));if(!out)return NULL;
    memcpy(out,a->settingsPath,n*sizeof(wchar_t));memcpy(out+n,L"results.db",sizeof(L"results.db"));
    return out;
}
/* Invalidate before the first move. A crash may leave extra stale records,
 * never a live copy of a result invalidated by a completed move. */
bool recent_retire(const wchar_t *path,const wchar_t *drive,bool index)
{
    DWORD attr=GetFileAttributesW(path);
    if(attr==INVALID_FILE_ATTRIBUTES){
        DWORD e=GetLastError();return e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND;
    }
    if(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))return false;
    sqlite3 *db=NULL;sqlite3_stmt *st=NULL;
    DsGuard guard={0};char *utf=NULL;wchar_t *wide=NULL;
    bool ok=!ds_db_filename(path,false,&wide,&utf,&guard) &&
        !sqlite3_open_v2(utf,&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_NOMUTEX,NULL);
    if(ok){
        sqlite3_busy_timeout(db,1000);
        ok=sql(db,"PRAGMA trusted_schema=OFF;PRAGMA synchronous=FULL;BEGIN IMMEDIATE") &&
           scalar(db,"PRAGMA application_id")== (index?1146308952:1146312242) &&
           scalar(db,"PRAGMA user_version")== (index?2:1) &&
           statement(db,index?"UPDATE scopes SET state=?2 WHERE instr(upper(path),upper(?1))>0":
             "UPDATE results SET full=-1 WHERE kind=4 OR instr(upper(scope),upper(?1))>0",&st) &&
           !sqlite3_bind_text16(st,1,drive,-1,SQLITE_STATIC) &&
           (!index || !sqlite3_bind_int(st,2,IX_STALE)) && sqlite3_step(st)==SQLITE_DONE &&
           sql(db,"COMMIT");
    }
    sqlite3_finalize(st);if(db)sqlite3_close(db);
    ds_guard_close(&guard);free(wide);free(utf);return ok;
}
static void warn(App *a,const wchar_t *text)
{
    a->banner=T_saveError;gui_copy(a->notice,text,1024);gui_redraw(a);
}
static void begin(App *a,int op,const wchar_t *scope)
{
    if(a->recent)return;
    Recent *r=calloc(1,sizeof(*r));
    if(r){
        r->op=op;r->window=a->hwnd;r->path=filename(a);
        if(op==STORE)r->data=&a->browser->cache;
        if(op==CLEAN_STORE)r->clean=a->cleanup;
        r->kind=op==CLEAN_STORE || op==CLEAN_LOAD?4:
            (op==STORE?a->browser->cache.verified:(op==LOAD && a->page==3))?3:1;
        if(scope)r->scope=_wcsdup(scope);
        r->cancel=CreateEventW(NULL,TRUE,FALSE,NULL);
        if(r->cancel && r->path && (!scope || r->scope))r->thread=CreateThread(NULL,0,database_worker,r,0,NULL);
        if(r->thread){a->recent=r;a->resultError=0;return;}
        release(r);
    }
    a->resultError=ERROR_OUTOFMEMORY;
    warn(a,W("无法启动本地结果任务","Could not start the local results task"));
}
bool recent_busy(const App *a){return a->recent!=NULL;}
const wchar_t *recent_state(const App *a)
{
    if(!a->recent)return L"";
    if(a->recent->op==CLEAR)return W("正在清除已保存的结果…","Clearing saved results…");
    if(a->recent->op==STORE || a->recent->op==CLEAN_STORE)return W("正在本机保存分析结果…","Saving results on this PC…");
    return W("正在打开上次分析…","Opening previous results…");
}
void recent_init(App *a)
{
    wchar_t *p=filename(a);
    if(!p)return;
    a->resultBytes=occupied(p);free(p);
    if(!a->prefs.noResults && a->resultBytes){a->catalogRead=false;begin(a,PREVIEW,NULL);}
    else a->catalogRead=true;
}
void recent_visit(App *a,bool explicitScope)
{
    Browser *b=a->browser;
    if(!a->catalogRead || a->closing || !a->hasResults || a->prefs.noResults || recent_busy(a) ||
       !b || a->scanGate || a->job.thread || ex_busy(a) || a->report || hu_saving(a))return;
    if(a->page==4 && (!a->cleanup || !a->cleanup->completed))begin(a,CLEAN_LOAD,NULL);
    if(a->page<1 || a->page>3)return;
    if(explicitScope && b->scope && (!b->cache.scope || wcscmp(b->cache.scope,b->scope)))begin(a,LOAD,b->scope);
    else if(!b->scope)begin(a,LOAD,NULL);
    else if(a->page==3 && !b->cache.verified && b->cache.restored)begin(a,LOAD,NULL);
}
void recent_save(App *a,bool clean)
{
    if(a->prefs.noResults)return;
    if(clean){
        CleanupPage *p=a->cleanup;if(!p || p->result.error || p->result.cancelled)return;
        wchar_t scope[32];swprintf(scope,32,L"cleanup/%u",p->scope);
        begin(a,CLEAN_STORE,scope);
    }else{
        Inventory *v=&a->browser->cache;
        if(v->restored || v->stale || !v->scope || (v->data.progress.phase!=DSVM_DONE && v->data.progress.phase!=DSVM_INCOMPLETE))return;
        begin(a,STORE,v->scope);
    }
    if(a->closing)recent_close(a);
}
void recent_clear(App *a)
{
    if(!recent_busy(a) && !a->scanGate && a->resultBytes)begin(a,CLEAR,NULL);
}
void recent_invalidate(App *a)
{
    if(a->recent && a->recent->op!=STORE && a->recent->op!=CLEAN_STORE)a->recent->invalid=true;
}
void recent_close(App *a)
{
    if(!a->recent)return;
    if(!a->resultClosing){a->resultClosing=true;a->resultDeadline=GetTickCount64()+30000;}
    if(a->recent->op!=STORE && a->recent->op!=CLEAN_STORE)SetEvent(a->recent->cancel);
}
bool recent_poll(App *a)
{
    Recent *r=a->recent;if(!r)return false;
    if(WaitForSingleObject(r->thread,0)!=WAIT_OBJECT_0){
        if(a->resultClosing && GetTickCount64()>a->resultDeadline){
            a->closing=a->resultClosing=false;
            SetEvent(r->cancel);
            warn(a,W("保存时间过长，已请求中止。窗口将保持打开。","Saving timed out. Cancellation requested. This window will stay open."));
            return true;
        }
        return false;
    }
    if(r->op==PREVIEW && a->enumeration.thread && !a->closing)return false;
    DWORD exitCode=0;
    if(!GetExitCodeThread(r->thread,&exitCode)||exitCode)r->error=SQLITE_ABORT;
    a->recent=NULL;a->resultClosing=false;a->resultBytes=r->bytes;a->resultError=(DWORD)r->error;
    if(r->op==PREVIEW)a->catalogRead=true;
    if(r->error){
        if(r->op==STORE || r->op==CLEAN_STORE){
            a->closing=false;
            warn(a,W("未能保存这次分析，请检查本机空间和写入权限。","Could not save this analysis. Check free space and write access."));
        }else if(!a->closing)warn(a,r->op==CLEAR?W("清除失败，请检查本机存储","Could not clear saved results"):W("无法打开已保存结果，请重新分析","Saved data is unavailable. Run a new analysis."));
    }else if(r->op==CLEAR){
        a->hasResults=a->resultOffline=false;
        for(int k=0;k<26;k++)if(a->hub.top[k]&&a->hub.top[k]->restored)rc_top_clear(a,k);
    }
    else if(r->op==STORE || r->op==CLEAN_STORE){
        a->hasResults=true;
        if(r->skipped)warn(a,W("本次分析不完整，已保留此前的完整结果","Incomplete analysis. The previous complete result was kept."));
    }else if(!a->closing && !r->invalid){
        if(r->op==PREVIEW){
            a->hasResults=r->any;
            for(int k=0;k<26;k++)if(r->top[k]&&a->present[k]&&!_wcsicmp(a->volumes[k].guid,r->rankMedia[k])&&
                (!a->hub.top[k]||a->hub.top[k]->restored)){
                rc_top_clear(a,k);a->hub.top[k]=r->top[k];r->top[k]=NULL;
            }
            for(int i=0;i<26;i++)if(r->cards[i].scope && a->present[i] && !_wcsicmp(a->volumes[i].guid,r->media[i])){
                summary_free(a->results+i);a->results[i]=r->cards[i];r->cards[i]=(Summary){0};
            }
        }else if(r->op==LOAD && r->data && !hu_saving(a) && !a->report && !a->browser->modal){
            rc_top_observe(a,r->data);ex_take_overview(a,r->data);r->data=NULL;
        }else if(r->op==CLEAN_LOAD && r->clean && !r->offline){
            cu_ui_release(a);a->cleanup=r->clean;r->clean=NULL;
        }
        if(r->offline){a->resultOffline=true;warn(a,W("部分上次结果所属磁盘未连接或目录已更换","A previous drive is offline or the folder has changed"));}
    }
    bool visit=r->op==PREVIEW && !r->error;
    release(r);
    if(visit)recent_visit(a,false);
    return true;
}
void recent_release(App *a)
{
    if(!a->recent)return;
    recent_close(a);WaitForSingleObject(a->recent->thread,INFINITE);release(a->recent);a->recent=NULL;
}
