#include "private.h"
#include "dkb_hash.h"
#include <bcrypt.h>

bool sem_digest(const BYTE *p,size_t n,BYTE digest[32])
{
    BCRYPT_ALG_HANDLE alg=NULL;
    if(n>ULONG_MAX || BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0)return false;
    BCRYPT_HASH_HANDLE hash=NULL;
    NTSTATUS s=BCryptCreateHash(alg,&hash,NULL,0,NULL,0,0);
    if(s>=0)s=BCryptHashData(hash,(PUCHAR)p,(ULONG)n,0);
    if(s>=0)s=BCryptFinishHash(hash,digest,32,0);
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    return s>=0;
}

/* Pin every path component and consume a single verified copy. SQLite receives
   an in-memory read-only buffer, never a path or a journal file. */
DWORD sem_blob(const wchar_t *path,size_t max,const BYTE sha[32],BYTE **out,size_t *n)
{
    *out=NULL;*n=0;
    DsGuard g;
    DWORD error=ds_guard_open_share(path,GENERIC_READ,false,FILE_SHARE_READ,true,&g);
    if(error)return error;
    LARGE_INTEGER size;
    BYTE *p=NULL,digest[32];
    if(!GetFileSizeEx(g.h,&size))error=GetLastError();
    else if(size.QuadPart<=0||(uint64_t)size.QuadPart>max||size.QuadPart>INT_MAX)error=ERROR_BAD_LENGTH;
    else if(!(p=malloc((size_t)size.QuadPart)))error=ERROR_OUTOFMEMORY;
    else {
        DWORD got=0;
        if(!ReadFile(g.h,p,(DWORD)size.QuadPart,&got,NULL))error=GetLastError();
        else if(got!=(DWORD)size.QuadPart||!sem_digest(p,got,digest)||memcmp(sha,digest,32))error=ERROR_INVALID_DATA;
        else {*out=p;*n=got;p=NULL;}
    }
    free(p);ds_guard_close(&g);return error;
}
static unsigned hash_ext(const wchar_t *v)
{
    unsigned h=2166136261u;
    for(;*v;++v){
        unsigned c=*v;
        if(c>127)return 0;
        if(c>='A'&&c<='Z')c+=32;
        h=(h^c)*16777619u;
    }
    return h&1023;
}
unsigned sem_rule(const SKnowledge *k,const wchar_t *x)
{
    if(!k||!*x)return 0;
    unsigned p=hash_ext(x);
    while(k->table[p]){
        int i=k->table[p];
        if(eq(k->rules[i-1].suffix,x))return (unsigned)i;
        p=(p+1)&1023;
    }
    return 0;
}
const SPath *sem_path(const SKnowledge *k,const wchar_t *name)
{
    if(!k||!*name)return NULL;
    for(unsigned i=0;i<k->nd;++i)if(eq(k->paths[i].token,name))return &k->paths[i];
    return NULL;
}
static bool wide(sqlite3_stmt *st,wchar_t *s,size_t cap)
{
    const wchar_t *t=sqlite3_column_text16(st,0);
    if(!t||!*t||wcslen(t)>=cap)return false;
    memcpy(s,t,(wcslen(t)+1)*sizeof(*s));
    return true;
}
static bool import_rules(sqlite3 *db,SKnowledge *k)
{
    sqlite3_stmt *st=NULL;
    int code=sqlite3_prepare_v2(db,"SELECT ext,format,roles,kind,type_id,use_id FROM suffix ORDER BY ext",-1,&st,NULL);
    if(code!=SQLITE_OK)return false;
    while((code=sqlite3_step(st))==SQLITE_ROW){
        if(k->n>=SEM_CAP(k->rules))break;
        SRule *r=k->rules+k->n;
        int f=sqlite3_column_int(st,1),bits=sqlite3_column_int(st,2),kind=sqlite3_column_int(st,3);
        if(!wide(st,r->suffix,SEM_CAP(r->suffix))||f<0||f>=SF_COUNT||bits<0||
           bits>=(1<<SEM_ROLE_COUNT)||kind<0||kind>SK_ASSET)break;
        int t=sqlite3_column_int(st,4),u=sqlite3_column_int(st,5);
        if(t<0||t>=STY_COUNT||u<0||u>=SU_COUNT)break;
        r->type=(uint8_t)t;r->basic=(uint8_t)u;
        r->mask=(uint16_t)bits;r->fmt=(uint8_t)f;r->kind=(uint8_t)kind;
        unsigned p=hash_ext(r->suffix);
        while(k->table[p])p=(p+1)&1023;
        k->table[p]=(int)++k->n;
    }
    sqlite3_finalize(st);
    if(code!=SQLITE_DONE||!k->n)return false;
    code=sqlite3_prepare_v2(db,"SELECT name,role,scene,stop FROM context ORDER BY name",-1,&st,NULL);
    if(code!=SQLITE_OK)return false;
    while((code=sqlite3_step(st))==SQLITE_ROW){
        if(k->nd>=SEM_CAP(k->paths))break;
        SPath *t=k->paths+k->nd;
        int role=sqlite3_column_int(st,1),scene=sqlite3_column_int(st,2),stop=sqlite3_column_int(st,3);
        if(!wide(st,t->token,SEM_CAP(t->token))||(role!=SEM_UNKNOWN&&(role<0||role>=SEM_ROLE_COUNT))||
           scene<0||scene>SC_MEDIA||stop<0||stop>2)break;
        t->role=(uint8_t)role;t->scene=(uint8_t)scene;t->stop=(uint8_t)stop;k->nd++;
    }
    sqlite3_finalize(st);
    if(code!=SQLITE_DONE||!k->nd)return false;
    code=sqlite3_prepare_v2(db,"SELECT app,depot,revision,shape,low,high,kind FROM distribution ORDER BY app,depot,revision,shape",-1,&st,NULL);
    if(code!=SQLITE_OK)return false;
    while((code=sqlite3_step(st))==SQLITE_ROW){
        SRelease desc={0};char *p[3]={desc.app,desc.depot,desc.revision};
        bool valid=true;
        for(unsigned j=0;j<3;j++){
            const char *num=(const char *)sqlite3_column_text(st,(int)j);
            if(!num||!*num||strlen(num)>(j==2?20u:10u)||strspn(num,"0123456789")!=strlen(num)){valid=false;break;}
            memcpy(p[j],num,strlen(num)+1);
        }
        if(!valid||k->records>=SEM_CAP(k->constraints))break;
        if(!k->versions||memcmp(k->releases+k->versions-1,&desc,sizeof(desc))){
            if(k->versions>=SEM_CAP(k->releases))break;
            k->releases[k->versions++]=desc;
        }
        const void *digest=sqlite3_column_blob(st,3);
        int kind=sqlite3_column_int(st,6);
        sqlite3_int64 low=sqlite3_column_int64(st,4),high=sqlite3_column_int64(st,5);
        if(!digest||sqlite3_column_bytes(st,3)!=32||low<=0||high<low||kind<1||kind>3)break;
        SDistRule *item=k->constraints+k->records++;
        item->low=(uint64_t)low;item->high=(uint64_t)high;item->kind=(BYTE)kind;
        item->build=(BYTE)(k->versions-1);memcpy(item->digest,digest,32);
    }
    sqlite3_finalize(st);
    return code==SQLITE_DONE;
}
DWORD sem_kb(SRun *s)
{
    wchar_t *path=ds_join(s->base,L"packs\\knowledge\\semantics.sqlite");
    if(!path)return ERROR_OUTOFMEMORY;
    BYTE *p=NULL;size_t n=0;
    DWORD e=sem_blob(path,1024*1024,sem_dkb_sha,&p,&n);free(path);
    if(e)return e;
    sqlite3 *db=NULL;
    SKnowledge *k=calloc(1,sizeof(*k));
    if(!k){free(p);return ERROR_OUTOFMEMORY;}
    if(sqlite3_open_v2(":memory:",&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_NOMUTEX,NULL)!=SQLITE_OK||
       sqlite3_deserialize(db,"main",p,(sqlite3_int64)n,(sqlite3_int64)n,SQLITE_DESERIALIZE_READONLY)!=SQLITE_OK||
       !import_rules(db,k))e=ERROR_INVALID_DATA;
    if(db)sqlite3_close(db);
    free(p);
    if(e)free(k);else s->kb=k;
    return e;
}
