#include "private.h"
/* Format metadata only. No tensor payload, prompt, model graph or text body
   is ever given to SO or LRM. */
static unsigned element_width(const char *type)
{
    static const struct {const char *type;unsigned n;} table[]={
        {"F64",8},{"I64",8},{"U64",8},{"F32",4},{"I32",4},{"U32",4},
        {"F16",2},{"BF16",2},{"U16",2},{"I16",2},{"U8",1},{"I8",1},{"BOOL",1},
        {"F8_E4M3",1},{"F8_E5M2",1},{"F8_E4M3FN",1},{"F8_E8M0",1}};
    if(type)for(unsigned i=0;i<SEM_CAP(table);i++)if(!strcmp(table[i].type,type))return table[i].n;
    return 0;
}
static bool tensor_table(sqlite3 *db,const char *data,int n,uint64_t payload)
{
    sqlite3_stmt *t=NULL,*dims=NULL;
    const char *sql=
        "SELECT key,json_extract(value,'$.dtype'),json_extract(value,'$.shape'),"
        "json_extract(value,'$.data_offsets[0]'),json_extract(value,'$.data_offsets[1]'),"
        "json_type(value,'$.shape'),json_array_length(value,'$.data_offsets'),type "
        "FROM json_each(?1) WHERE key<>'__metadata__' ORDER BY 4,5 LIMIT 8193";
    bool ok=sqlite3_prepare_v2(db,sql,-1,&t,NULL)==SQLITE_OK&&
        sqlite3_bind_text(t,1,data,n,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_prepare_v2(db,"SELECT value,type FROM json_each(?1)",-1,&dims,NULL)==SQLITE_OK;
    uint64_t offset=0;unsigned count=0;
    while(ok){
        int rc=sqlite3_step(t);
        if(rc==SQLITE_DONE)break;
        if(rc!=SQLITE_ROW||++count>8192||sqlite3_column_type(t,0)!=SQLITE_TEXT||sqlite3_column_bytes(t,0)<1||
           sqlite3_column_type(t,3)!=SQLITE_INTEGER||sqlite3_column_type(t,4)!=SQLITE_INTEGER||
           sqlite3_column_type(t,5)!=SQLITE_TEXT||strcmp((const char *)sqlite3_column_text(t,5),"array")||
           sqlite3_column_int(t,6)!=2||strcmp((const char *)sqlite3_column_text(t,7),"object")){ok=false;break;}
        sqlite3_int64 start=sqlite3_column_int64(t,3),end=sqlite3_column_int64(t,4);
        uint64_t bytes=element_width((const char *)sqlite3_column_text(t,1));
        if(!bytes||start<0||(uint64_t)start!=offset||end<start||(uint64_t)end>payload){ok=false;break;}
        sqlite3_reset(dims);
        if(sqlite3_bind_text(dims,1,(const char *)sqlite3_column_text(t,2),-1,SQLITE_TRANSIENT)!=SQLITE_OK){ok=false;break;}
        int rank=0;
        while((rc=sqlite3_step(dims))==SQLITE_ROW){
            sqlite3_int64 d=sqlite3_column_int64(dims,0);
            if(++rank>16||sqlite3_column_type(dims,0)!=SQLITE_INTEGER||
               strcmp((const char *)sqlite3_column_text(dims,1),"integer")||
               d<0||!ds_mul(bytes,(uint64_t)d,&bytes)){ok=false;break;}
        }
        if(rc!=SQLITE_DONE||bytes!=(uint64_t)(end-start)){ok=false;break;}
        offset=(uint64_t)end;
    }
    sqlite3_finalize(t);sqlite3_finalize(dims);
    return ok&&count&&payload&&offset==payload;
}
static bool index_agrees(sqlite3 *db,uint32_t id,const char *json,int n)
{
    /* Equality of the two sets, including multiplicity of real tensor keys. */
    sqlite3_stmt *st=NULL;
    const char *sql="WITH t AS (SELECT key FROM json_each(?1) WHERE key<>'__metadata__') "
        "SELECT (SELECT count(*) FROM t)=(SELECT count(*) FROM coordinates WHERE i=?2) "
        "AND (SELECT count(DISTINCT key) FROM t)=(SELECT count(*) FROM t) "
        "AND NOT EXISTS(SELECT key FROM t EXCEPT SELECT k FROM coordinates WHERE i=?2)";
    bool ok=sqlite3_prepare_v2(db,sql,-1,&st,NULL)==SQLITE_OK&&
        sqlite3_bind_text(st,1,json,n,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_bind_int64(st,2,id)==SQLITE_OK&&sqlite3_step(st)==SQLITE_ROW&&sqlite3_column_int(st,0)==1;
    sqlite3_finalize(st);return ok;
}
bool sem_tensor(SReader *r,const BYTE *prefix,uint32_t *flags)
{
    uint64_t n=le64(prefix);
    if(n<16||prefix[8]!='{'||n>r->source->logical_bytes-8)return false;
    if(n>524288){*flags|=SE_OPAQUE;return false;}
    char *p=malloc((size_t)n+1);if(!p)return false;
    bool ok=sem_read(r,8,p,(DWORD)n);
    p[n]=0;
    if(ok)ok=!memchr(p,0,(size_t)n)&&tensor_table(r->run->json,p,(int)n,r->source->logical_bytes-8-n);
    if(ok&&(r->run->out->rows[r->id].evidence&SE_INDEX)&&!index_agrees(r->run->json,r->id,p,(int)n))*flags|=SE_CLASH;
    free(p);return ok;
}
/* GGUF v2/v3, little-endian. A magic value and architecture metadata alone
   cannot establish what follows. Read bounded metadata, validate every tensor
   descriptor and compute the full range. Never load or interpret tensor data.
   Only transient name fingerprints are used to reject duplicate declarations. */
typedef struct {
    SReader *r;
    uint64_t pos, end;
    uint32_t *flags;
    DWORD alignment;
    bool arch, blocks, embedding;
} GgScan;

typedef struct {
    uint64_t offset, bytes;
} GgSpan;

static bool gg_unsupported(GgScan *g)
{
    *g->flags |= SE_OPAQUE;
    return false;
}
static bool gg_advance(GgScan *g,uint64_t length)
{
    if(length>g->end-g->pos)return false;
    g->pos+=length;
    return true;
}
static bool gg_get(GgScan *g,BYTE *out,DWORD length)
{
    if(length>g->end-g->pos || !sem_read(g->r,g->pos,out,length))return false;
    g->pos+=length;
    return true;
}
static uint64_t gg_fingerprint(const BYTE *p,size_t length)
{
    uint64_t value=UINT64_C(14695981039346656037);
    for(size_t i=0;i<length;i++)value=(value^p[i])*UINT64_C(1099511628211);
    return value;
}
static int gg_by_name(const void *a,const void *b)
{
    uint64_t u=*(const uint64_t *)a,v=*(const uint64_t *)b;
    return (u>v)-(u<v);
}
static int gg_by_offset(const void *a,const void *b)
{
    uint64_t u=((const GgSpan *)a)->offset,v=((const GgSpan *)b)->offset;
    return (u>v)-(u<v);
}
static bool gg_unique(uint64_t *hashes,size_t n)
{
    qsort(hashes,n,sizeof(*hashes),gg_by_name);
    for(size_t j=1;j<n;j++)if(hashes[j]==hashes[j-1])return false;
    return true;
}
/* Large tokenizer tables contain variable-length strings. Bound a window by
   the *minimum* framing still owed by the array. Do not decode the strings,
   store a vocabulary, or read ahead into the following tensor data. */
static bool gg_strings(GgScan *g,uint64_t count)
{
    if(count>1048576)return gg_unsupported(g);
    if(count>(g->end-g->pos)/8)return false;
    BYTE window[8192];
    uint64_t start=0,limit=0,read_bytes=0;
    bool ok=true;
    for(;count;count--){
        if(g->pos>limit||limit-g->pos<8){
            uint64_t needed=count*8;
            DWORD take=(DWORD)(needed<sizeof(window)?needed:sizeof(window));
            if(take>g->end-g->pos){ok=false;break;}
            read_bytes+=take;
            if(read_bytes>16777216u){ok=gg_unsupported(g);break;}
            start=g->pos;limit=start+take;
            if(!sem_read(g->r,start,window,take)){ok=false;break;}
        }
        uint64_t length=le64(window+(size_t)(g->pos-start));
        if(!gg_advance(g,8)||!gg_advance(g,length)){ok=false;break;}
    }
    SecureZeroMemory(window,sizeof(window));
    return ok;
}
static bool gg_value(GgScan *g,uint64_t *hash)
{
    static const unsigned char unit[]={1,1,2,2,4,4,4,1,0,0,8,8,8};
    BYTE x[516];
    if(!gg_get(g,x,8))return false;
    uint64_t k=le64(x);
    if(!k||k>512||!gg_get(g,x,(DWORD)k+4))return false;
    for(size_t i=0;i<(size_t)k;i++)if(x[i]<33||x[i]>126)return false;
    *hash=gg_fingerprint(x,(size_t)k);
    unsigned type=le32(x+k);
    if(type>=SEM_CAP(unit))return gg_unsupported(g);
    x[k]=0;
    const char *key=(const char *)x;
    bool architecture=!strcmp(key,"general.architecture");
    bool alignment=!strcmp(key,"general.alignment");
    bool block=k>12&&!strcmp(key+k-12,".block_count");
    bool width=k>17&&!strcmp(key+k-17,".embedding_length");
    if(architecture&&type!=8)return false;
    if(alignment||((block||width)&&type==4)){
        if(type!=4||!gg_get(g,x,4))return false;
        DWORD value=le32(x);
        if(alignment){
            if(value<8||value>65536||value%8)return false;
            g->alignment=value;
        }else{
            if(!value||value>1000000u)return false;
            g->blocks|=block;g->embedding|=width;
        }
        return true;
    }
    if(type==8){
        if(!gg_get(g,x,8))return false;
        uint64_t length=le64(x);
        if(!architecture)return gg_advance(g,length);
        if(!length||length>80||!gg_get(g,x,(DWORD)length))return false;
        for(uint64_t j=0;j<length;j++)if(x[j]<33||x[j]>126)return false;
        g->arch=true;
        return true;
    }
    if(type==9){
        if(!gg_get(g,x,12))return false;
        unsigned id=le32(x);
        uint64_t n=le64(x+4),total=0;
        if(id>=SEM_CAP(unit)||id==9)return gg_unsupported(g);
        if(id==8)return gg_strings(g,n);
        return ds_mul(n,unit[id],&total)&&gg_advance(g,total);
    }
    return gg_advance(g,unit[type]);
}

/* Widths are file-layout constants for the supported GGML storage types,
   in elements per block and bytes per block. Unknown codecs stay unconfirmed. */
static bool gg_descriptor(GgScan *g,GgSpan *s,uint64_t *name)
{
    static const struct {unsigned short units,bytes;} widths[]={
        {1,4},{1,2},{32,18},{32,20},{0,0},{0,0},{32,22},{32,24},
        {32,34},{32,36},{256,84},{256,110},{256,144},{256,176},{256,210},{256,292},
        {256,66},{256,74},{256,98},{256,50},{32,18},{256,110},{256,82},{256,136},
        {1,1},{1,2},{1,4},{1,8},{1,8},{256,56},{1,2},{0,0},{0,0},{0,0},
        {256,54},{256,66}
    };
    BYTE field[68];
    if(!gg_get(g,field,8))return false;
    uint64_t n=le64(field);
    if(!n||n>64||!gg_get(g,field,(DWORD)n+4))return false;
    for(size_t i=0;i<(size_t)n;i++)if(field[i]<32||field[i]>126)return false;
    *name=gg_fingerprint(field,(size_t)n);
    unsigned rank=le32(field+n);
    if(!rank||rank>4||!gg_get(g,field,rank*8+12))return false;
    unsigned type=le32(field+8*rank);
    if(type>=SEM_CAP(widths)||!widths[type].units)return gg_unsupported(g);
    uint64_t first=le64(field);
    if(!first||first%widths[type].units)return false;
    uint64_t bytes;
    if(!ds_mul(first/widths[type].units,widths[type].bytes,&bytes))return false;
    for(unsigned j=1;j<rank;j++){
        uint64_t dim=le64(field+8*j);
        if(!dim||!ds_mul(bytes,dim,&bytes))return false;
    }
    s->offset=le64(field+rank*8+4);
    s->bytes=bytes;
    return bytes&&s->offset%g->alignment==0;
}
static uint64_t gg_pad(uint64_t n,DWORD align)
{
    return (align-n%align)%align;
}
static bool gg_catalog(GgScan *g,size_t metadata,size_t tensors,uint64_t *keys,GgSpan *spans)
{
    for(size_t i=0;i<metadata;i++)if(!gg_value(g,keys+i))return false;
    if(!g->arch||!gg_unique(keys,metadata))return false;
    for(size_t j=0;j<tensors;j++)if(!gg_descriptor(g,spans+j,keys+j))return false;
    if(!gg_unique(keys,tensors)||!gg_advance(g,gg_pad(g->pos,g->alignment)))return false;
    /* Compare implicit tensor widths with declared offsets regardless of
       descriptor order. Permit the final alignment padding to be absent. */
    qsort(spans,tensors,sizeof(*spans),gg_by_offset);
    uint64_t data=g->end-g->pos,used=0;
    for(size_t j=0;j<tensors;j++){
        uint64_t start=spans[j].offset;
        if(start!=used+gg_pad(used,g->alignment)||start>data||spans[j].bytes>data-start)return false;
        used=start+spans[j].bytes;
    }
    return data==used||data-used==gg_pad(used,g->alignment);
}
bool sem_gguf(SReader *r,const BYTE *p,uint32_t *flags)
{
    uint64_t m=le64(p+16),n=le64(p+8),total=r->source->logical_bytes;
    if(le32(p+4)<2||le32(p+4)>3||!m||!n||total>INT64_MAX)return false;
    GgScan g={r,24,total,flags,32,false,false,false};
    if(m>4096||n>32768)return gg_unsupported(&g);
    if(24+14*m+33*n>=total)return false;
    size_t cap=(size_t)(m>n?m:n);
    uint64_t *keys=malloc(cap*sizeof(*keys));
    GgSpan *spans=malloc((size_t)n*sizeof(*spans));
    bool ok=keys&&spans&&gg_catalog(&g,(size_t)m,(size_t)n,keys,spans);
    if(keys)SecureZeroMemory(keys,cap*sizeof(*keys));
    free(spans);free(keys);
    if(ok&&g.blocks&&g.embedding)*flags|=SE_LAYOUT;
    return ok;
}
