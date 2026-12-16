#include "private.h"
#include "dkl/anchors.h"
#include "version3.h"

/* No installation query is launched and no program is loaded. Each name
   is bound to an already indexed direct child and a checked PE header. */
static bool family(const wchar_t *value,const wchar_t *prefix)
{
    if(!value)return false;
    size_t n=wcslen(prefix);
    if(_wcsnicmp(value,prefix,n))return false;
    if(!value[n])return true;
    if(value[n]!=' '||value[n+1]<'0'||value[n+1]>'9')return false;
    const wchar_t *p=value+n+1;
    while((*p>='0'&&*p<='9')||*p=='.')p++;
    return !*p||eq(p,L" (64-bit)")||eq(p,L" (32-bit)")||eq(p,L" (ARM64)")||eq(p,L" Pro");
}
static unsigned kind(const wchar_t *name)
{
    return family(name,L"VMware Workstation")||family(name,L"VMware Workstation Pro")?DK_WORKSTATION:
        family(name,L"Python")?DK_CPYTHON:DK_NO_APP;
}
/* A registration with an explicit version is not evidence for a different
   generation in a reused folder. Ignore build suffixes, compare major/minor. */
static bool version_agrees(const wchar_t *name,const SemFile *entry)
{
    if(!entry||!name)return false;
    while(*name&&(*name<'0'||*name>'9'))name++;
    if(!*name)return true;
    for(unsigned i=0;i<2;i++){
        unsigned part=0;
        if(*name<'0'||*name>'9')return false;
        do{
            part=part*10+(unsigned)(*name-'0');
            if(part>65535)return false;
            name++;
        }while(*name>='0'&&*name<='9');
        if(part!=(i?(entry->file_ms&65535u):(entry->file_ms>>16)))return false;
        if(*name!='.')return true;
        name++;
    }
    return true;
}
bool sem_family_member(const SRun *s,uint32_t i,unsigned expected)
{
    unsigned wanted=expected==DK_VIRTUAL_ENV?DK_CPYTHON:expected;
    if(wanted!=DK_CPYTHON&&wanted!=DK_WORKSTATION)return false;
    return kind(sem_product_name(s->out,s->out->rows[i].product))==wanted;
}
static const SemFile *primary(const SRun *s,uint32_t d,const wchar_t *n)
{
    uint32_t i=sem_find(s,d,n);if(i==SEM_NO)return NULL;
    const SemFile *r=s->out->rows+i;
    return !sem_bad(r)&&r->format==SF_PE&&r->product&&r->versioned&&
        (r->evidence&(SE_BINARY_EXE|SE_LAYOUT))==(SE_BINARY_EXE|SE_LAYOUT)&&
        !(r->extra&(SX_MISMATCH|SX_SETUP))?r:NULL;
}
static bool vendor_peer(const SRun *s,uint32_t d,const wchar_t *name,const SemFile *ref,bool vm)
{
    const SemFile *t=primary(s,d,name);
    if(!t||(ref->publisher&&t->publisher&&ref->publisher!=t->publisher))return false;
    const wchar_t *id=sem_product_name(s->out,t->product);
    if(!vm)return kind(id)==DK_CPYTHON && t->file_ms==ref->file_ms;
    return kind(id)==DK_WORKSTATION||
        (eq(name,L"vmplayer.exe")&&(family(id,L"VMware Player")||family(id,L"VMware Workstation Player")))||
        (eq(name,L"vmware-vdiskmanager.exe")&&family(id,L"VMware Virtual Disk Manager"));
}
static bool isolated(const SRun *s,uint32_t d)
{
    if(d==SEM_NO)return true;
    const SemDir *t=s->out->dirs+d;
    return t->loc.scope_root || (t->flags&SE_OWNER_CLASH) || (t->loc.attributes&(SD_PROTECTED|SD_EXCLUDE));
}
static bool cfg_shape(const char *text,size_t n,uint32_t interpreter)
{
    if(memchr(text,0,n))return false;
    const char *end=text+n,*p=text;
    bool home=false,policy=false,version=false;
    if(n>=3&&!memcmp(p,"\xef\xbb\xbf",3))p+=3;
    while(p<end){
        const char *e=memchr(p,'\n',(size_t)(end-p));
        if(!e)e=end;
        const char *line=p;
        p=e==end?e:e+1;
        if(line<e&&e[-1]=='\r')e--;
        while(line<e&&(*line==' '||*line=='\t'))line++;
        if(e==line||*line=='#')continue;
        const char *v=memchr(line,'=',(size_t)(e-line));
        if(!v)return false;
        const char *k=v++;
        while(k>line&&(k[-1]==' '||k[-1]=='\t'))k--;
        while(v<e&&(*v==' '||*v=='\t'))v++;
        while(v<e&&(e[-1]==' '||e[-1]=='\t'))e--;
        if(k==line||v==e)return false;
        if(k-line==4&&!_strnicmp(line,"home",4)){
            if(home)return false;
            home=true; /* value intentionally ignored, never used as a path */
        }else if(k-line==7&&!_strnicmp(line,"version",7)){
            /* CPython records major.minor.patch. Launcher patch revisions
               can differ after servicing. Do not use the configured path. */
            unsigned parts[3];
            if(version||!sem_triplet(v,(size_t)(e-v),parts)||
               parts[0]!=(interpreter>>16)||parts[1]!=(interpreter&65535u))return false;
            version=true;
        }else if(k-line==28&&!_strnicmp(line,"include-system-site-packages",28)){
            if(policy||!((e-v==5&&!_strnicmp(v,"false",5))||(e-v==4&&!_strnicmp(v,"true",4))))return false;
            policy=true;
        }
    }
    return home&&policy;
}
static bool env_shape(SRun *s,uint32_t i,uint32_t interpreter)
{
    if(i==SEM_NO||sem_bad(s->out->rows+i)||(s->review&&!s->review[i]))return false;
    uint64_t n=sf(s,i)->logical_bytes;
    if(n<32||n>4096)return false;
    char b[4096];SReader file;
    if(!sem_open(s,i,&file))return false;
    bool ok=sem_read(&file,0,b,(DWORD)n)&&cfg_shape(b,(size_t)n,interpreter);
    SecureZeroMemory(b,sizeof b);
    return sem_close(&file)&&ok;
}

/* Called bottom-up before rejecting multiple PE products. A stale registration
   of an ancestor never authenticates a descendant or all of its siblings. */
bool sem_vendor_resolve(SRun *s,uint32_t d)
{
    SemDir *t=s->out->dirs+d;SemLocation *loc=&t->loc;
    if(s->opt.legacy_layers||t->flags&SE_OWNER_CLASH||loc->attributes&(SD_EXCLUDE|SD_PROTECTED|SD_TOOL)||
       loc->platform||loc->group==SG_WINDOWS||loc->group==SG_USER||loc->group==SG_APPDATA||
       (loc->scope&&loc->basis!=SB_REGISTERED))return false;
    const wchar_t *old=loc->basis==SB_REGISTERED&&loc->scope?sem_scope_title(s->out,loc->scope):NULL;
    unsigned declared=kind(old);
    bool vendor=old&&eq(old,L"VMware");
    if(old&&!declared&&!vendor)return false;
    uint32_t cfg=sem_find(s,d,L"pyvenv.cfg");
    if(!declared&&!vendor&&!t->verified_pe&&cfg==SEM_NO)return false;
    const wchar_t *path=s->a->dirs[d].directory.path;
    DklInstallProof f={0};
    f.trusted=!sem_broad_location(path);
    f.registration=declared && loc->specificity==wcslen(path)?declared:DK_NO_APP;
    if(f.trusted){
        const SemFile *work=primary(s,d,L"vmware.exe");
        if(work&&kind(sem_product_name(s->out,work->product))==DK_WORKSTATION){
            if(f.registration==DK_WORKSTATION&&!version_agrees(old,work))f.registration=DK_NO_APP;
            f.work_entry=true;
            f.work_peer=vendor_peer(s,d,L"vmplayer.exe",work,true)||vendor_peer(s,d,L"vmware-vdiskmanager.exe",work,true);
        }
        const SemFile *py=primary(s,d,L"python.exe");
        if(py&&kind(sem_product_name(s->out,py->product))==DK_CPYTHON){
            if(f.registration==DK_CPYTHON&&!version_agrees(old,py))f.registration=DK_NO_APP;
            f.py_entry=true;f.py_peer=vendor_peer(s,d,L"pythonw.exe",py,false);
            uint32_t lib=sem_child(s,d,L"Lib"),abc=sem_find(s,lib,L"abc.py");
            f.py_stdlib=!isolated(s,lib)&&abc!=SEM_NO&&sf(s,abc)->logical_bytes&&
                !sem_bad(s->out->rows+abc)&&!(s->out->rows[abc].extra&SX_MISMATCH);
        }
        if(cfg!=SEM_NO){
            uint32_t bin=sem_child(s,d,L"Scripts"),lib=sem_child(s,d,L"Lib");
            uint32_t site=sem_child(s,lib,L"site-packages");
            const SemFile *e=primary(s,bin,L"python.exe");
            f.env_entry=!isolated(s,bin)&&e&&kind(sem_product_name(s->out,e->product))==DK_CPYTHON;
            f.env_site=!isolated(s,lib)&&!isolated(s,site);
            f.env_config=f.env_entry&&f.env_site&&env_shape(s,cfg,e->file_ms);
        }
    }
    unsigned result=dkl_install(f);
    if(declared&&result&&declared!=result)result=DK_AMBIGUOUS;
    if(declared||vendor){
        if(declared&&declared==result&&f.registration==declared){
            loc->trust=ST_CHECKED;
            if(result==DK_CPYTHON)loc->attributes|=SD_DEV;
            t->app_layout=(BYTE)result;s->out->registry_matches++;
            return true;
        }
        uint32_t user=loc->user;*loc=(SemLocation){0};loc->user=user;
        if(s->out->root_matches)s->out->root_matches--;
        s->out->layout_weak_rejected++;
    }
    if(result==DK_AMBIGUOUS){
        t->flags|=SE_OWNER_CLASH;
        loc->attributes|=SD_EXCLUDE;
        s->out->scope_conflicts++;return true;
    }
    if(!result)return false;
    bool python=result!=DK_WORKSTATION;
    const wchar_t *label=python?(result==DK_CPYTHON?L"Python":L"Python venv"):L"VMware Workstation";
    sem_attach(s,d,label,SG_APP,SP_NONE,SB_APP_LAYOUT,ST_CHECKED,SD_PORTABLE|(python?SD_DEV:0));
    if(loc->scope&&loc->trust==ST_CHECKED&&loc->scope_root==d+1)t->app_layout=(BYTE)result;
    return true;
}
