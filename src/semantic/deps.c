#include "private.h"
/* Verify only explicitly declared local assets for an active .NET target.
   The manifest cannot introduce a path. Do not follow search paths, resolve
   packages, load assemblies, or promote a directory to package ownership. */
typedef struct {SRun *s;unsigned tick;} GuardSql;
static int yielding(void *context)
{
    GuardSql *g=context;
    if(++g->tick>12000)return 1;
    if((g->tick&63u)!=0)return 0;
    SRun *s=g->s;
    return !sem_time(s)||!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1);
}
static const char *token(sqlite3_stmt *q,int col)
{
    if(sqlite3_column_type(q,col)!=SQLITE_TEXT)return NULL;
    const char *v=(const char *)sqlite3_column_text(q,col);
    return v&&(int)strlen(v)==sqlite3_column_bytes(q,col)?v:NULL;
}
static bool identifier(const char *p)
{
    return *p&&*p!='.'&&strlen(p)<=110&&!strstr(p,"..")&&
        strspn(p,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._")==strlen(p);
}
static bool digits(const char *s,unsigned parts)
{
    if(!*s)return false;
    for(unsigned i=0;i<parts;i++){
        size_t n=strspn(s,"0123456789");
        if(!n||n>5)return false;
        s+=n;
        if(i+1<parts&&*s++!='.')return false;
    }
    return !*s;
}
static int ascii(const wchar_t *name,char *out,int cap)
{
    return WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,name,-1,out,cap,NULL,NULL);
}
static char *document(SRun *s,uint32_t i,DWORD max,size_t *len,const char **json)
{
    char *buf=sem_metadata(s,i,max,len);
    if(!buf)return NULL;
    *json=*len>=3&&!memcmp(buf,"\357\273\277",3)?buf+3:buf;
    sqlite3_stmt *q=NULL;
    const char *guard="SELECT CASE WHEN json_valid(?1) THEN json_type(?1)='object' AND NOT EXISTS("
        "SELECT 1 FROM json_tree(?1) WHERE key IS NOT NULL GROUP BY parent,key COLLATE NOCASE HAVING count(*)>1) ELSE 0 END";
    bool ok=sqlite3_prepare_v2(s->json,guard,-1,&q,NULL)==SQLITE_OK&&
        sqlite3_bind_text(q,1,*json,-1,SQLITE_STATIC)==SQLITE_OK&&
        sqlite3_step(q)==SQLITE_ROW&&sqlite3_column_int(q,0)==1;
    sqlite3_finalize(q);
    if(!ok){SecureZeroMemory(buf,*len);free(buf);return NULL;}
    return buf;
}
static bool framework(SRun *s,uint32_t cfg,char prefix[80])
{
    size_t n=0;
    const char *doc=NULL;
    char *buf=document(s,cfg,16384,&n,&doc);
    if(!buf)return false;
    sqlite3_stmt *t=NULL;
    const char *tfm=NULL;
    if(sqlite3_prepare_v2(s->json,"SELECT json_extract(?1,'$.runtimeOptions.tfm')",-1,&t,NULL)==SQLITE_OK&&
       sqlite3_bind_text(t,1,doc,-1,SQLITE_STATIC)==SQLITE_OK&&sqlite3_step(t)==SQLITE_ROW)tfm=token(t,0);
    bool ok=tfm&&!strncmp(tfm,"net",3)&&digits(tfm+3,2);
    if(ok)snprintf(prefix,80,".NETCoreApp,Version=v%s",tfm+3);
    sqlite3_finalize(t);
    SecureZeroMemory(buf,n);free(buf);
    return ok;
}
static const wchar_t *shared_anchor(const wchar_t *stem)
{
    if(eq(stem,L"Microsoft.NETCore.App"))return L"System.Private.CoreLib.dll";
    if(eq(stem,L"Microsoft.AspNetCore.App"))return L"Microsoft.AspNetCore.dll";
    if(eq(stem,L"Microsoft.WindowsDesktop.App"))return L"PresentationCore.dll";
    return NULL;
}
static bool match_release(SRun *s,const char *doc,const char *prefix,char actual[128])
{
    sqlite3_stmt *t=NULL;
    const char *q="SELECT json_extract(?1,'$.runtimeTarget.name') WHERE "
        "json_type(?1,'$.targets')='object' AND json_type(?1,'$.libraries')='object'";
    bool ok=false;
    if(sqlite3_prepare_v2(s->json,q,-1,&t,NULL)==SQLITE_OK&&
       sqlite3_bind_text(t,1,doc,-1,SQLITE_STATIC)==SQLITE_OK&&sqlite3_step(t)==SQLITE_ROW){
        const char *v=token(t,0);
        size_t n=strlen(prefix);
        if(v&&!strncmp(v,prefix,n)&&(!v[n]||!strcmp(v+n,"/win-x64")||
           !strcmp(v+n,"/win-x86")||!strcmp(v+n,"/win-arm64"))){
            if(strlen(v)<128){memcpy(actual,v,strlen(v)+1);ok=true;}
        }
    }
    sqlite3_finalize(t);return ok;
}
typedef struct {uint32_t image;wchar_t owner[112];} Declared;
static bool match_version(const SemFile *f,const char *text)
{
    char version[32];
    if(!text||!f->versioned)return false;
    snprintf(version,sizeof(version),"%u.%u.%u.%u",(unsigned)(f->file_ms>>16),
        (unsigned)(f->file_ms&65535),(unsigned)(f->file_ls>>16),(unsigned)(f->file_ls&65535));
    return !strcmp(version,text);
}
static bool package_title(const char *k,const char *path,const char *expected,wchar_t out[112])
{
    if(!k||strlen(k)>200||(expected&&strcmp(k,expected))||(path&&_stricmp(k,path)))return false;
    const char *slash=strchr(k,'/');
    if(!slash||slash==k||slash-k>110||!identifier(slash+1)||slash[1]<'0'||slash[1]>'9')return false;
    char name[112];size_t len=(size_t)(slash-k);
    memcpy(name,k,len);name[len]=0;
    return identifier(name)&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,out,112)!=0;
}
static unsigned claims(SRun *s,uint32_t parent,const char *json,const char *active,const char *expected,Declared *list)
{
    /* Bind exactly one runtimeTarget. A second declaration for a local
       image invalidates this table, including case-insensitive collisions. */
    const char *query=
        "SELECT a.key,f.key,json_extract(f.value,'$.fileVersion'),c.key,"
        "json_extract(l.value,'$.type'),json_extract(l.value,'$.path') "
        "FROM json_each(?1,'$.targets') t, json_each(t.value) a, json_each(a.value) c,"
        "json_each(c.value) f,json_each(?1,'$.libraries') l "
        "WHERE t.key=?2 AND t.type='object' AND a.type='object' AND c.key IN ('runtime','native') "
        "AND c.type='object' AND f.type='object' AND l.type='object' AND l.key=a.key";
    sqlite3_stmt *t=NULL;
    if(sqlite3_prepare_v2(s->json,query,-1,&t,NULL)!=SQLITE_OK)return 0;
    if(sqlite3_bind_text(t,1,json,-1,SQLITE_STATIC)!=SQLITE_OK||
       sqlite3_bind_text(t,2,active,-1,SQLITE_STATIC)!=SQLITE_OK){sqlite3_finalize(t);return 0;}
    unsigned count=0,used=0;
    uint32_t seen[2048];
    int rc;
    while((rc=sqlite3_step(t))==SQLITE_ROW){
        const char *file=token(t,1);
        if(!file||!identifier(file))continue;
        wchar_t path[128];
        if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,file,-1,path,SEM_CAP(path))||!suffix(path,L".dll"))continue;
        uint32_t idx=sem_find(s,parent,path);
        if(idx==SEM_NO)continue;
        if(used>=SEM_CAP(seen))break;
        for(unsigned i=0;i<used;i++)if(seen[i]==idx){sqlite3_finalize(t);return 0;}
        seen[used++]=idx;
        const SemFile *m=s->out->rows+idx;
        const char *kind=token(t,3),*scope=token(t,4),*loc=token(t,5);
        if(!scope||strcmp(scope,"package")||!kind||!m->versioned||
           (sqlite3_column_type(t,5)!=SQLITE_NULL&&!loc)||sem_bad(m)||
           m->format!=SF_PE||!(m->evidence&SE_BINARY_DLL)||m->managed!=(!strcmp(kind,"runtime"))||
           !match_version(m,token(t,2)))continue;
        if(!package_title(token(t,0),loc,expected,list[count].owner))continue;
        list[count++].image=idx;
    }
    sqlite3_finalize(t);
    return rc==SQLITE_DONE?count:0;
}
static void deps_file(SRun *s,uint32_t i)
{
    uint32_t parent=sd(s,i);
    const wchar_t *leafname=sf(s,i)->name;
    size_t n=wcslen(leafname);
    const wchar_t ext[]=L".deps.json";
    if(n<=SEM_CAP(ext)-1||n>=200||!suffix(leafname,ext))return;
    n-=SEM_CAP(ext)-1;
    wchar_t stem[224];
    memcpy(stem,leafname,n*sizeof(wchar_t));
    memcpy(stem+n,L".runtimeconfig.json",sizeof(L".runtimeconfig.json"));
    uint32_t cfg=sem_find(s,parent,stem);
    if(cfg==SEM_NO||sem_bad(s->out->rows+cfg))return;
    stem[n]=0;
    const wchar_t *anchor=shared_anchor(stem);
    uint32_t image=SEM_NO;
    char version[32],name[128],expect[216];
    if(anchor){
        if(!ascii(dname(s,parent),version,sizeof(version))||!digits(version,3)||
           !ascii(stem,name,sizeof(name)))return;
        image=sem_find(s,parent,anchor);
    }else{
        SemFile *setting=s->out->rows+cfg;
        if(setting->format!=SF_RUNTIME_CONFIG||!setting->peer)return;
        image=setting->peer-1;
    }
    if(image==SEM_NO||image>=s->out->count)return;
    SemFile *pe=s->out->rows+image;
    if(!pe->managed||pe->format!=SF_PE||sem_bad(pe)||!pe->versioned)return;
    char prefix[80],active[128];
    if(!framework(s,cfg,prefix))return;
    const char *doc=NULL;size_t size=0;
    char *buf=document(s,i,524288,&size,&doc);
    if(!buf)return;
    Declared *list=NULL;
    if(!match_release(s,doc,prefix,active))goto end;
    if(anchor){
        const char *rid=strchr(active,'/');
        size_t major_minor=strlen(prefix)-strlen(".NETCoreApp,Version=v");
        if(!rid||strncmp(version,prefix+strlen(".NETCoreApp,Version=v"),major_minor)||version[major_minor]!='.')goto end;
        int len=snprintf(expect,sizeof(expect),"%s.Runtime.%s/%s",name,rid+1,version);
        if(len<=0||len>=(int)sizeof(expect))goto end;
    }
    list=calloc(2048,sizeof(*list));
    if(!list)goto end;
    unsigned count=claims(s,parent,doc,active,anchor?expect:NULL,list);
    if(!count||s->out->cancelled||!sem_time(s))goto end;
    if(anchor){
        unsigned k=0;while(k<count&&list[k].image!=image)k++;
        if(k==count)goto end;
    }
    for(unsigned j=0;j<count;j++){
        uint32_t id=sem_product(s,list[j].owner,SE_INDEX);
        if(!id)continue;
        SemFile *r=s->out->rows+list[j].image;
        sem_claim(r,id,SE_INDEX);
        r->dependency=r->member==id&&!(r->evidence&SE_OWNER_CLASH);
    }
    SemFile *m=s->out->rows+i;
    m->format=SF_DEPENDENCIES;m->evidence|=SE_HEADER|SE_LAYOUT|SE_INDEX;
    m->peer=image+1;
    if(anchor){
        SemFile *r=s->out->rows+cfg;
        r->format=SF_RUNTIME_CONFIG;r->peer=image+1;r->evidence|=SE_HEADER|SE_LAYOUT|SE_NEIGHBOR;
    }
end:
    if(list){SecureZeroMemory(list,2048*sizeof(*list));free(list);}
    SecureZeroMemory(buf,size);free(buf);
}
void sem_deps(SRun *s)
{
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%256)&&(!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1)||!sem_time(s)))break;
        SemFile *m=s->out->rows+i;
        if(m->format||!m->rule||sem_bad(m)||!eq(sf(s,i)->extension,L"json")||!suffix(sf(s,i)->name,L".deps.json"))continue;
        GuardSql guard={s,0};
        sqlite3_progress_handler(s->json,1000,yielding,&guard);
        deps_file(s,i);
        sqlite3_progress_handler(s->json,0,NULL,NULL);
    }
}
