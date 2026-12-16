/* Offline subset of the documented Electron ASAR pickle/JSON index. No
   extraction, script loading, filesystem lookups or archive payload reads.
   Unknown schemes, links and malformed trees keep the format unresolved. */
#include "private.h"
#define AS_LIMIT (512u*1024u)
#define AS_RECORDS 8192u
#define AS_LEVELS 48u
enum Element { AA_INDEX_ROOT=1, AA_CHILDREN, AA_ITEM, AA_METADATA };
enum Field { AA_CHILD=1, AA_OFFSET=2, AA_SIZE=4, AA_EXE=8, AA_OUTSIDE=16, AA_INTEGRITY=32 };
typedef struct { uint64_t start,end; } Range;
typedef struct {
    unsigned kind,bits;
    int id;
    uint64_t pos,size;
    bool manifest;
} Node;
typedef struct {
    SRun *run;
    uint64_t payload;
    unsigned depth,entries,ranges,steps,nodes;
    bool package;
    Node stack[AS_LEVELS];
    Range spans[AS_RECORDS];
} Book;
static int yielding(void *p)
{
    Book *b=p;
    return ++b->steps>5500||!sem_time(b->run)||b->run->out->cancelled;
}
static int order(const void *a,const void *b)
{
    const Range *p=a,*q=b;
    if(p->start!=q->start)return p->start<q->start?-1:1;
    return p->end<q->end?-1:p->end>q->end;
}
static bool complete(Book *b)
{
    Node v=b->stack[--b->depth];
    if(v.kind==AA_INDEX_ROOT)return v.bits==AA_CHILD;
    if(v.kind!=AA_ITEM)return true;
    if(v.bits&AA_CHILD)return v.bits==AA_CHILD;
    if(!(v.bits&AA_SIZE))return false;
    if(v.bits&AA_OUTSIDE)return !(v.bits&AA_OFFSET); /* external metadata is never followed */
    if(!(v.bits&AA_OFFSET)||v.pos>b->payload||v.size>b->payload-v.pos)return false;
    if(!v.size)return true;
    if(b->ranges==AS_RECORDS)return false;
    b->spans[b->ranges++]=(Range){v.pos,v.pos+v.size};
    if(v.manifest&&v.size>=2)b->package=true;
    return true;
}
static bool push(Book *b,unsigned kind,int id,bool manifest)
{
    if(b->depth>=AS_LEVELS)return false;
    Node *q=b->stack+b->depth++;
    *q=(Node){0};q->kind=kind;q->id=id;q->manifest=manifest;
    return true;
}
static bool safe_member(const char *key,size_t count)
{
    if(!count||count>1020||key[count-1]=='.'||key[count-1]==' '||
       strpbrk(key,"\\/:*?\"<>|")||strlen(key)!=count)return false;
    for(size_t i=0;i<count;i++)if((unsigned char)key[i]<32||(unsigned char)key[i]==127)return false;
    int units=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,key,(int)count,NULL,0);
    return units>0&&units<=255;
}
static bool offset_value(sqlite3_stmt *q,uint64_t *target)
{
    const char *s=(const char *)sqlite3_column_text(q,4);
    int n=sqlite3_column_bytes(q,4);
    if(!s||n<=0||n>16||(n>1&&*s=='0'))return false;
    uint64_t pos=0;
    for(int j=0;j<n;j++){
        if(s[j]<'0'||s[j]>'9')return false;
        pos=pos*10+(unsigned)(s[j]-'0');
    }
    if(pos>UINT64_C(9007199254740991))return false;
    *target=pos;return true;
}
static bool consume(Book *b,sqlite3_stmt *q)
{
    const char *type=(const char *)sqlite3_column_text(q,3);
    if(!type||++b->nodes>90000)return false;
    int id=sqlite3_column_int(q,0);
    bool object=!strcmp(type,"object");
    if(!b->depth)return b->nodes==1&&object&&sqlite3_column_type(q,1)==SQLITE_NULL&&push(b,AA_INDEX_ROOT,id,false);
    int parent=sqlite3_column_int(q,1);
    while(b->depth&&b->stack[b->depth-1].id!=parent)if(!complete(b))return false;
    if(!b->depth)return false;
    Node *cur=b->stack+b->depth-1;
    /* Integrity records are untrusted metadata. No digest is treated as a
       verification, and no field in one can claim archive membership. */
    if(cur->kind==AA_METADATA){
        if(object||!strcmp(type,"array"))return push(b,AA_METADATA,id,false);
        return true;
    }
    if(sqlite3_column_type(q,2)!=SQLITE_TEXT)return false;
    const char *key=(const char *)sqlite3_column_text(q,2);
    if(!key||!safe_member(key,(size_t)sqlite3_column_bytes(q,2)))return false;
    if(cur->kind==AA_CHILDREN){
        if(++b->entries>AS_RECORDS||!object)return false;
        return push(b,AA_ITEM,id,b->depth==2&&!strcmp(key,"package.json"));
    }
    if(!strcmp(key,"files")){
        if(!object||cur->bits)return false;
        cur->bits=AA_CHILD;
        return push(b,AA_CHILDREN,id,false);
    }
    if(cur->kind!=AA_ITEM||(cur->bits&AA_CHILD))return false;
    if(!strcmp(key,"integrity")){
        cur->bits|=AA_INTEGRITY;
        return object&&push(b,AA_METADATA,id,false);
    }
    if(!strcmp(key,"offset")){
        cur->bits|=AA_OFFSET;
        return !strcmp(type,"text")&&offset_value(q,&cur->pos);
    }
    if(!strcmp(key,"size")){
        if(strcmp(type,"integer")||sqlite3_column_type(q,4)!=SQLITE_INTEGER)return false;
        sqlite3_int64 size=sqlite3_column_int64(q,4);
        if(size<0||size>INT64_C(9007199254740991))return false;
        cur->bits|=AA_SIZE;cur->size=(uint64_t)size;return true;
    }
    if(!strcmp(key,"unpacked")){cur->bits|=AA_OUTSIDE;return !strcmp(type,"true");}
    if(!strcmp(key,"executable")){cur->bits|=AA_EXE;return !strcmp(type,"true")||!strcmp(type,"false");}
    return false;
}
static bool parse(Book *b,const char *json,unsigned n)
{
    sqlite3 *db=b->run->json;sqlite3_stmt *q=NULL;
    if(!db||memchr(json,0,n)||strstr(json,"\\u0000")||
        !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,json,(int)n,NULL,0))return false;
    const char *guard="SELECT CASE WHEN json_valid(?1) THEN NOT EXISTS("
        "SELECT 1 FROM json_tree(?1) WHERE key IS NOT NULL GROUP BY parent,key COLLATE NOCASE HAVING count(*)>1) ELSE 0 END";
    sqlite3_progress_handler(db,1000,yielding,b);
    bool ok=sqlite3_prepare_v2(db,guard,-1,&q,NULL)==SQLITE_OK&&
        sqlite3_bind_text(q,1,json,(int)n,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==1;
    sqlite3_finalize(q);q=NULL;
    const char *sql="SELECT id,parent,key,type,atom FROM json_tree(?1)";
    if(ok)ok=sqlite3_prepare_v2(db,sql,-1,&q,NULL)==SQLITE_OK&&sqlite3_bind_text(q,1,json,(int)n,SQLITE_STATIC)==SQLITE_OK;
    int rc=0;
    while(ok&&(rc=sqlite3_step(q))==SQLITE_ROW)ok=consume(b,q);
    sqlite3_finalize(q);sqlite3_progress_handler(db,0,NULL,NULL);
    if(!ok||rc!=SQLITE_DONE)return false;
    while(b->depth)if(!complete(b))return false;
    if(!b->ranges)return false;
    qsort(b->spans,b->ranges,sizeof(Range),order);
    uint64_t pos=0;
    for(unsigned k=0;k<b->ranges;k++){
        const Range *d=b->spans+k;
        /* Current packers can deduplicate an exact span. Partial overlap and
           unexplained gaps are not supported. */
        if(k&&d->start==b->spans[k-1].start&&d->end==b->spans[k-1].end)continue;
        if(d->start!=pos)return false;
        pos=d->end;
    }
    return pos==b->payload;
}
static bool extract_index(SReader *rd,bool *manifest)
{
    BYTE h[16];
    if(!sem_read(rd,0,h,sizeof(h)))return false;
    uint32_t bytes=le32(h+4),text=le32(h+12);
    uint64_t size=rd->source->logical_bytes;
    if(le32(h)!=4||text<12||text>AS_LIMIT||bytes!=8+((text+3u)&~3u)||le32(h+8)!=bytes-4||8ull+bytes>=size)return false;
    Book *book=calloc(1,sizeof(*book));
    char *data=malloc(bytes-8+1);
    bool ok=book&&data&&sem_read(rd,16,data,bytes-8);
    if(ok){
        for(unsigned i=text;i<bytes-8;i++)if(data[i])ok=false;
        data[text]=0;book->run=rd->run;book->payload=size-8-bytes;
        if(ok)ok=parse(book,data,text);
        if(ok)*manifest=book->package;
    }
    if(data){SecureZeroMemory(data,bytes-8+1);free(data);}
    if(book){SecureZeroMemory(book,sizeof(*book));free(book);}
    return ok;
}
void sem_asar(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;
    if(!s->json||r->format||sem_bad(r)||sf(s,i)->logical_bytes<32)return;
    SReader rd;
    if(!sem_open(s,i,&rd))return;
    bool app=false,ok=extract_index(&rd,&app);
    if(!sem_close(&rd)||!ok)return;
    r->format=SF_ASAR;r->evidence|=SE_HEADER;
    if(app)r->checks|=SV_ASAR_MANIFEST;
}
