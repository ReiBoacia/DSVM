#include "private.h"

/* This pass can only prove source structure. A package-shaped path never
   creates an installation, owner, project name, language version or author.
   No include/import target is opened. No token is copied into any result. */
enum { DEV_HEADER=1,DEV_PY=2,DEV_JS=4 };
static bool word(BYTE c)
{
    return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_';
}
static bool namechar(BYTE c){return word(c)||(c>='0'&&c<='9');}
static unsigned spaces(const BYTE *t,unsigned at,unsigned n)
{
    while(at<n&&(t[at]==' '||t[at]=='\t'||t[at]=='\r'))at++;
    return at;
}
static bool token(const BYTE *s,unsigned n,const char *v)
{
    size_t m=strlen(v);
    return n>=m&&!memcmp(s,v,m)&&(n==m||!namechar(s[m]));
}
static bool header_shape(const BYTE *s,unsigned n,bool whole)
{
    unsigned mark=0,len=0,directives=0,include=0,decl=0,lines=0;
    bool once=false,matched=false,block=false,ended=false;
    if(n<22||!memcmp(s,"MZ",2)||!memcmp(s,"PK\3\4",4)||!memcmp(s,"%PDF",4))return false;
    for(unsigned i=0;i<n;i++)if((s[i]<32&&s[i]!='\r'&&s[i]!='\n'&&s[i]!='\t'&&s[i]!=12)||s[i]==96)return false;
    for(unsigned i=!memcmp(s,"\357\273\277",3)?3:0;i<n;){
        unsigned a=i;while(i<n&&s[i]!='\n')i++;
        if(!whole&&i==n)break;
        unsigned end=i;if(i<n)i++;
        /* Skip prologues without counting directives inside comments. */
        while(a<end){
            if(block){
                while(a+1<end&&(s[a]!='*'||s[a+1]!='/'))a++;
                if(a+1>=end){a=end;break;}
                block=false;a+=2;
            }
            a=spaces(s,a,end);
            if(end-a<2||s[a]!='/')break;
            if(s[a+1]=='/'){a=end;break;}
            if(s[a+1]!='*')break;
            a+=2;block=true;
        }
        if(a>=end)continue;
        if(!lines++&&s[a]!='#')return false;
        for(unsigned c=a;c+1<end;c++){
            if(s[c]=='/'&&s[c+1]=='/')break;
            if(s[c]=='/'&&s[c+1]=='*'){
                end=c; /* Deliberately conservative for trailing comments. */
                unsigned k=c+2;
                while(k+1<i&&(s[k]!='*'||s[k+1]!='/'))k++;
                if(k+1>=i)block=true;
                break;
            }
        }
        if(s[a]!='#'){
            if(token(s+a,end-a,"typedef")||token(s+a,end-a,"struct")||
               token(s+a,end-a,"class")||token(s+a,end-a,"enum")||token(s+a,end-a,"namespace")||
               token(s+a,end-a,"template")||token(s+a,end-a,"extern")||token(s+a,end-a,"inline")||
               token(s+a,end-a,"static")){
                if(memchr(s+a,';',end-a)||memchr(s+a,'{',end-a))decl++;
            }
            continue;
        }
        unsigned b=spaces(s,a+1,end),p=b;
        while(p<end&&namechar(s[p]))p++;
        unsigned t=spaces(s,p,end),u=t;
        while(u<end&&namechar(s[u]))u++;
        if(token(s+b,p-b,"pragma")&&token(s+t,end-t,"once"))once=true;
        else if(token(s+b,p-b,"ifndef")&&u>t&&word(s[t])&&!len){mark=t;len=u-t;}
        else if(token(s+b,p-b,"define")&&u>t&&word(s[t])){
            if(len==u-t&&!memcmp(s+mark,s+t,len))matched=true;
            directives++;
        }else if(token(s+b,p-b,"include")&&t+2<end&&(s[t]=='"'||s[t]=='<')&&
            memchr(s+t+2,s[t]=='"'?'"':'>',end-t-2))include++;
        else if(token(s+b,p-b,"endif"))ended=true;
    }
    return (matched&&(ended||!whole)&&(directives>1||include||decl))||
        (once&&(include||decl||directives>=2))||(include>=2&&decl);
}
static void header_file(SRun *s,uint32_t i)
{
    SReader f;BYTE b[4096];SemFile *r=s->out->rows+i;
    if(!sem_open(s,i,&f))return;
    uint64_t n=sf(s,i)->logical_bytes;DWORD take=(DWORD)(n>sizeof(b)?sizeof(b):n);
    bool ok=sem_read(&f,0,b,take)&&header_shape(b,take,n==take);
    SecureZeroMemory(b,sizeof(b));
    if(!sem_close(&f)||!ok)return;
    r->format=SF_C_HEADER;r->evidence|=SE_HEADER|SE_LAYOUT;r->extra|=SX_SOURCE;
}
static unsigned language(const wchar_t *x)
{
    if(eq(x,L"h")||eq(x,L"hpp")||eq(x,L"hxx")||eq(x,L"cuh"))return DEV_HEADER;
    if(eq(x,L"js")||eq(x,L"cjs")||eq(x,L"mjs"))return DEV_JS;
    if(eq(x,L"py")||eq(x,L"pyi"))return DEV_PY;
    return 0;
}
static bool candidate(const SRun *s,uint32_t i)
{
    const SemFile *r=s->out->rows+i;
    return !r->format&&!r->artifact&&!(r->evidence&SE_REVIEW)&&!sem_bad(r)&&
           !(r->extra&(SX_SOURCE|SX_TYPED|SX_MISMATCH))&&sf(s,i)->logical_bytes>=16&&
           (!s->review||s->review[i]);
}
static bool nearby(const SRun *s,uint32_t d,const wchar_t *name)
{
    uint32_t i=sem_find(s,d,name);
    if(i==SEM_NO||sem_bad(s->out->rows+i))return false;
    const DsvmFile *f=sf(s,i);
    return f->logical_bytes>=8&&f->logical_bytes<=SEM_META_MAX&&!sem_skip_row(s,i);
}
static unsigned neighborhood(const SRun *s,uint32_t d,unsigned kinds,unsigned hc,unsigned py,unsigned js)
{
    unsigned selected=0;
    bool package=sem_find(s,d,L"__init__.py")!=SEM_NO||sem_find(s,d,L"__init__.pyi")!=SEM_NO;
    for(unsigned hop=0;hop<6&&d!=SEM_NO;hop++,d=sem_parent(s,d)){
        const SemDir *t=s->out->dirs+d;
        if(t->loc.attributes&(SD_EXCLUDE|SD_MOD|SD_SAVE|SD_VENDOR))break;
        const wchar_t *leafname=dname(s,d);
        if((kinds&DEV_HEADER)&&hc>=2&&(eq(leafname,L"include")||eq(leafname,L"headers")||
            eq(leafname,L"inc")||eq(leafname,L"src")||eq(leafname,L"include-fixed")||
            nearby(s,d,L"CMakeLists.txt")))selected|=DEV_HEADER;
        if((kinds&DEV_PY)&&py>=2&&(package||!hop)&&(nearby(s,d,L"pyproject.toml")||
            (package&&nearby(s,d,L"pyvenv.cfg"))))selected|=DEV_PY;
        if((kinds&DEV_JS)&&js>=2&&nearby(s,d,L"package.json"))selected|=DEV_JS;
        /* Never borrow a manifest across another declared installation or
           across nested dependency/environment boundaries. */
        if(selected==kinds||eq(leafname,L"node_modules")||eq(leafname,L".git")||
           t->loc.scope_root==d+1||nearby(s,d,L"pyvenv.cfg"))break;
    }
    return selected;
}
void sem_development_files(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!(d%256)&&(!sem_time(s)||!sem_tick(s,SEM_HEADERS,o->count,o->count+1)))return;
        if(o->dirs[d].loc.attributes&(SD_EXCLUDE|SD_MOD|SD_SAVE|SD_VENDOR))continue;
        uint32_t begin=s->offset[d],end=s->offset[d+1];
        if(end-begin<2)continue;
        unsigned kinds=0,hc=0,py=0,js=0;
        for(uint32_t k=begin;k<end;k++){
            if(!(k%1024)&&!sem_tick(s,SEM_HEADERS,o->count,o->count+1))return;
            uint32_t i=s->order[k];unsigned type=language(sf(s,i)->extension);
            if(!type||sem_bad(o->rows+i))continue;
            if(type==DEV_HEADER)hc++;
            if(type==DEV_PY)py++;
            if(type==DEV_JS)js++;
            if(candidate(s,i))kinds|=type;
        }
        if(!kinds)continue;
        kinds=neighborhood(s,d,kinds,hc,py,js);
        if(!kinds)continue;
        for(uint32_t k=begin;k<end;k++){
            if(!(k%128)&&(!sem_time(s)||!sem_tick(s,SEM_HEADERS,o->count,o->count+1)))return;
            uint32_t i=s->order[k];SemFile *r=o->rows+i;
            if(!candidate(s,i))continue;
            unsigned type=language(sf(s,i)->extension);
            if(!(type&kinds))continue;
            if(type==DEV_HEADER)header_file(s,i);
            if(type==DEV_PY)sem_source_evidence(s,i);
            if(type==DEV_JS){
                sem_script_header(s,i);
                if((r->extra&SX_TYPED)&&!sem_bad(r)){
                    r->format=SF_JS_SOURCE;r->evidence|=SE_HEADER;
                }
            }
        }
    }
}
