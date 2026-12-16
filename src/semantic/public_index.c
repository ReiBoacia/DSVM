#include "private.h"
#include "public_hash.h"
/* A title is a check against local installation evidence, never a substitute.
   This module has no network, shell or catalogue discovery path. */
void sem_public_end(SRun *s)
{
    if(s->public_db)sqlite3_close(s->public_db);
    free(s->public_data);s->public_data=NULL;s->public_db=NULL;
}
void sem_public_begin(SRun *s)
{
    wchar_t *p=ds_join(s->base,L"packs\\knowledge\\public.sqlite");
    if(!p){s->out->public_error=ERROR_OUTOFMEMORY;return;}
    size_t n=0;
    s->out->public_error=sem_blob(p,16u<<20,public_sha,&s->public_data,&n);
    free(p);
    if(s->out->public_error)return;
    sqlite3_stmt *q=NULL;
    int ok=sqlite3_open_v2(":memory:",&s->public_db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_NOMUTEX,NULL);
    if(ok==SQLITE_OK){
        sqlite3_db_config(s->public_db,SQLITE_DBCONFIG_DEFENSIVE,1,NULL);
        sqlite3_db_config(s->public_db,SQLITE_DBCONFIG_TRUSTED_SCHEMA,0,NULL);
        ok=sqlite3_deserialize(s->public_db,"main",s->public_data,(sqlite3_int64)n,(sqlite3_int64)n,SQLITE_DESERIALIZE_READONLY);
    }
    if(ok==SQLITE_OK)ok=sqlite3_prepare_v2(s->public_db,"SELECT format FROM origin",-1,&q,NULL);
    bool valid=ok==SQLITE_OK&&sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==301&&sqlite3_step(q)==SQLITE_DONE;
    if(q)sqlite3_finalize(q);
    if(valid){s->out->public_loaded=true;return;}
    sem_public_end(s);s->out->public_error=ERROR_INVALID_DATA;
}
static bool folded(const wchar_t *a,const wchar_t *b)
{
    if(!a||!b||!*a||!*b)return false;
    if(eq(a,b))return true;
    wchar_t sa[190],sb[190];size_t x=0,y=0;
    const wchar_t *skip=L" -.:_™®：　’'";
    for(;*a;a++)if(!wcschr(skip,*a)){if(x>=SEM_CAP(sa)-1)return false;sa[x++]=*a;}
    for(;*b;b++)if(!wcschr(skip,*b)){if(y>=SEM_CAP(sb)-1)return false;sb[y++]=*b;}
    sa[x]=0;sb[y]=0;
    return x==y&&x>=4&&eq(sa,sb);
}
/* Curated non-game and supplementary types live in the hash-pinned
   offline data revision. Require both the installed identifier and its title. */
static unsigned store_match(SRun *s,sqlite3_int64 id,const wchar_t *title)
{
    sqlite3_stmt *st=NULL;
    if(public_revision<3||sqlite3_prepare_v2(s->public_db,
        "SELECT DISTINCT kind FROM subtype WHERE app=? AND label=? COLLATE NOCASE LIMIT 2",-1,&st,NULL)!=SQLITE_OK)return 0;
    sqlite3_bind_int64(st,1,id);sqlite3_bind_text16(st,2,title,-1,SQLITE_TRANSIENT);
    int kind=sqlite3_step(st)==SQLITE_ROW?sqlite3_column_int(st,0):0;
    int tail=kind>0&&kind<SPK_COUNT?sqlite3_step(st):SQLITE_ERROR;
    sqlite3_finalize(st);
    return tail==SQLITE_DONE?(unsigned)kind:tail==SQLITE_ROW?SPK_COUNT:0;
}
/* Wikidata P408 is advisory. Only ask for it after the locally installed
   title selected one unambiguous entity. Multiple engines abstain. */
static void public_engine(SRun *s,SemProduct *p,sqlite3_int64 app,const wchar_t *key)
{
    if(public_revision<4||!*key)return;
    sqlite3_stmt *q=NULL;
    if(sqlite3_prepare_v2(s->public_db,"SELECT DISTINCT engine,tag FROM engine WHERE app=? AND q=? LIMIT 2",-1,&q,NULL)!=SQLITE_OK)return;
    sqlite3_bind_int64(q,1,app);sqlite3_bind_text16(q,2,key,-1,SQLITE_TRANSIENT);
    if(sqlite3_step(q)==SQLITE_ROW){
        int family=sqlite3_column_int(q,1),tail=sqlite3_step(q);
        if(tail==SQLITE_ROW)s->out->engine_multiple++;
        else if(tail==SQLITE_DONE&&family>=SLY_UNITY&&family<=SLY_SOURCE){
            p->public_engine=(BYTE)family;
            s->out->engine_proposals++;
        }
    }
    sqlite3_finalize(q);
}
void sem_public_steam(SRun *s,SemProduct *m,bool live)
{
    if(!live||!s->public_db||m->ambiguous||m->catalog||!*m->title||wcsncmp(m->label,L"Steam #",7))return;
    const wchar_t *num=m->label+7;
    if(!*num||wcsspn(num,L"0123456789")!=wcslen(num)||wcslen(num)>10)return;
    sqlite3_stmt *q=NULL;
    if(sqlite3_prepare_v2(s->public_db,"SELECT q,kind,label FROM steam WHERE app=? ORDER BY q",-1,&q,NULL)!=SQLITE_OK)return;
    sqlite3_int64 app=(sqlite3_int64)wcstoull(num,NULL,10);
    unsigned sp=store_match(s,app,m->title);
    sqlite3_bind_int64(q,1,app);
    int step;wchar_t first[32]={0};unsigned matches=0,kind=0;bool found=false;
    while((step=sqlite3_step(q))==SQLITE_ROW){
        const wchar_t *key=sqlite3_column_text16(q,0),*label=sqlite3_column_text16(q,2);
        if(!key||!label||wcslen(key)>=SEM_CAP(first))continue;
        found=true;
        if(folded(label,m->title)&&!eq(key,first)){
            memcpy(first,key,(wcslen(key)+1)*sizeof(*key));matches++;
            kind=(unsigned)sqlite3_column_int(q,1);
        }
    }
    sqlite3_finalize(q);
    if((!found&&!sp)||step!=SQLITE_DONE)return;
    s->out->public_ids++;
    if(sp&&!found)matches=1;
    if(!matches){m->catalog=SCAT_MISMATCH;s->out->public_disagree++;return;}
    if(matches>1||sp==SPK_COUNT){m->catalog=SCAT_AMBIGUOUS;s->out->public_ambiguous++;return;}
    if(sp){
        unsigned refined=sp==SPK_GAME?1u:(sp==SPK_TOOL||sp==SPK_APP||sp==SPK_LAUNCHER)?2u:3u;
        if(kind&&kind!=refined){m->catalog=SCAT_AMBIGUOUS;s->out->public_ambiguous++;return;}
        kind=refined;
    }
    m->catalog_kind=(BYTE)kind;
    /* A type conflict does not overwrite local metadata or create an owner. */
    unsigned group=kind==1?SG_GAME:kind==2?SG_APP:SG_PLATFORM;
    if(kind&&m->platform_type&&group!=m->platform_type){
        m->catalog=SCAT_MISMATCH;s->out->public_disagree++;return;
    }
    if(!m->store_kind)m->store_kind=(BYTE)(sp?sp:kind==1?SPK_GAME:kind==2?SPK_APP:kind==3?SPK_ADDON:SPK_NONE);
    if(kind==3){m->catalog=SCAT_EXTRA;return;}
    m->catalog=SCAT_TITLE;s->out->public_agree++;
    if(kind==1)public_engine(s,m,app,first);
}
unsigned sem_public_program(SRun *s,const wchar_t *key,const wchar_t *title,const wchar_t *publisher)
{
    if(!s->public_db||!key||!title||!publisher||!*publisher||!*title)return 0;
    sqlite3_stmt *q=NULL;
    const char *sql="SELECT DISTINCT a.package,a.publisher,EXISTS(SELECT 1 FROM code c WHERE c.code=? "
        "AND c.package=a.package AND c.version=a.version) FROM display d JOIN app a ON "
        "d.package=a.package AND d.version=a.version WHERE d.name=? LIMIT 8";
    if(sqlite3_prepare_v2(s->public_db,sql,-1,&q,NULL)!=SQLITE_OK)return 0;
    sqlite3_bind_text16(q,1,key,-1,SQLITE_TRANSIENT);sqlite3_bind_text16(q,2,title,-1,SQLITE_TRANSIENT);
    unsigned votes=0,guid=0;int step;
    while((step=sqlite3_step(q))==SQLITE_ROW){
        const wchar_t *pub=sqlite3_column_text16(q,1);
        if(pub&&folded(pub,publisher)){votes++;if(sqlite3_column_int(q,2))guid++;}
    }
    sqlite3_finalize(q);
    if(step!=SQLITE_DONE)return 0;
    /* Developer and publisher can be different. An exact public alias is
       a lead only. Never turn it into a verified registration or a file fact. */
    if(!votes){
        if(public_revision<3||sqlite3_prepare_v2(s->public_db,
            "SELECT DISTINCT package, developer FROM program WHERE name=? AND developer<>'' ORDER BY 1,2 LIMIT 9",
            -1,&q,NULL)!=SQLITE_OK)return 0;
        sqlite3_bind_text16(q,1,title,-1,SQLITE_TRANSIENT);
        unsigned rows=0;
        while((step=sqlite3_step(q))==SQLITE_ROW){
            rows++;
            const wchar_t *dev=sqlite3_column_text16(q,1);
            if(dev&&folded(dev,publisher))votes++;
        }
        sqlite3_finalize(q);
        return step==SQLITE_DONE&&rows<9&&votes==1?SCAT_ALTERNATE:0;
    }
    if(guid==1)return SCAT_CODE;
    return votes==1?SCAT_TITLE:SCAT_AMBIGUOUS;
}

/* Untrusted suffixes only retrieve a bounded category. They never supply a
   fact, a product, a model input, or an inherited directory label. */
typedef struct { wchar_t ext[32];unsigned char type; } SuffixSlot;
/* Only common words from the authored vocabulary may suggest a scene.
   Do not display names from an untrusted lookup. Do not propagate the hint. */
static void directory_hints(SRun *s)
{
    sqlite3_stmt *q=NULL;
    if(sqlite3_prepare_v2(s->public_db,"SELECT family FROM directory WHERE term=? AND subject='authored' LIMIT 2",
        -1,&q,NULL)!=SQLITE_OK)return;
    for(uint32_t d=0;d<s->out->dir_count;d++){
        if(!(d%2048)&&(!sem_tick(s,SEM_HEADERS,d,s->out->dir_count)||!sem_time(s)))break;
        const SemDir *t=s->out->dirs+d;
        if(!t->direct||(t->flags&SE_OWNER_CLASH)||(t->loc.attributes&(SD_PROTECTED|SD_EXCLUDE)))continue;
        const wchar_t *word=dname(s,d);
        size_t n=wcslen(word);if(n<2||n>92)continue;
        wchar_t key[93];
        for(size_t j=0;j<n;j++){
            wchar_t c=word[j];
            key[j]=(c>='A'&&c<='Z')?(wchar_t)(c+32):c;
        }
        key[n]=0;
        unsigned type=0;
        if(sqlite3_bind_text16(q,1,key,(int)(n*2),SQLITE_TRANSIENT)==SQLITE_OK&&sqlite3_step(q)==SQLITE_ROW){
            static const char *const families[]={"engine","games","art","project","location","ai","science"};
            const char *v=(const char *)sqlite3_column_text(q,0);
            if(v)for(unsigned j=0;j<SEM_CAP(families);j++)if(!strcmp(v,families[j]))type=j+1;
            if(sqlite3_step(q)!=SQLITE_DONE)type=0;
        }
        sqlite3_reset(q);sqlite3_clear_bindings(q);SecureZeroMemory(key,sizeof(key));
        if(!type)continue;
        s->out->directory_public++;
        for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
            uint32_t i=s->order[j];SemFile *r=s->out->rows+i;
            if((s->review&&!s->review[i])||sem_bad(r)||sem_skip_row(s,i))continue;
            r->directory_hint=(BYTE)type;s->out->directory_hints++;
        }
    }
    sqlite3_finalize(q);
}
void sem_public_hints(SRun *s)
{
    if(!s->public_db||public_revision<2)return;
    directory_hints(s);
    sqlite3_stmt *q=NULL;
    if(sqlite3_prepare_v2(s->public_db,"SELECT category FROM suffix WHERE ext=?",-1,&q,NULL)!=SQLITE_OK)return;
    SuffixSlot *cache=calloc(4096,sizeof(*cache));
    if(!cache){sqlite3_finalize(q);return;}
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%4096)&&(!sem_tick(s,SEM_HEADERS,i,s->out->count)||!sem_time(s)))break;
        SemFile *r=s->out->rows+i;
        if((s->review&&!s->review[i])||r->format||r->rule||sem_bad(r))continue;
        const wchar_t *ext=sf(s,i)->extension;if(!ext||!*ext)continue;
        wchar_t key[32];unsigned n=0,hash=0;
        while(n<31&&ext[n]){
            wchar_t ch=ext[n];
            if(ch>='A'&&ch<='Z')ch=(wchar_t)(ch+32);
            if(!((ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch=='_'||ch=='-'||ch=='+'))break;
            hash=hash*31u+ch;key[n++]=ch;
        }
        if(!n||ext[n])continue;
        key[n]=0;
        SuffixSlot *slot=cache+(hash&4095u);
        if(wcscmp(key,slot->ext)!=0){
            slot->type=0;
            memcpy(slot->ext,key,(n+1)*sizeof(wchar_t));
            if(sqlite3_bind_text16(q,1,key,(int)(n*sizeof(wchar_t)),SQLITE_TRANSIENT)==SQLITE_OK&&sqlite3_step(q)==SQLITE_ROW){
                int tag=sqlite3_column_int(q,0);
                if(tag>0&&tag<=10)slot->type=(BYTE)tag;
            }
            sqlite3_reset(q);sqlite3_clear_bindings(q);
        }
        r->public_hint=slot->type;
        if(slot->type)s->out->suffix_public++;
        if(slot->type==10)s->out->suffix_ambiguous++;
    }
    SecureZeroMemory(cache,4096*sizeof(*cache));free(cache);sqlite3_finalize(q);
}
