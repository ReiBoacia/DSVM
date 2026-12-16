/* Additional public layout sources. No claim is exported to the classifier.
 * All paths refer to rows in the authorized inventory. No shell, archive,
 * script, settings value, URL or path from a document is evaluated. */
#include "layout_profiles.h"
#include "version3.h"
#define ROOT(x) DKL_ROOT_##x
#define PROVE(x) dkl_add(g,DKL_GATE_##x)
enum { RED_TOOL_SET=1,RED_MOD_SET=2,COMFY_CONFIG=128 };
static bool file_ok(const SRun *s,uint32_t i)
{
    return b3_usable(s,i)&&(!s->review||s->review[i])&&
        !(s->out->rows[i].extra&SX_MISMATCH);
}
static bool present(const SRun *s,uint32_t d,const wchar_t *n)
{
    return file_ok(s,sem_find(s,d,n));
}
static bool inside(const SRun *s,uint32_t parent,uint32_t d)
{
    if(parent>=s->out->dir_count||d>=s->out->dir_count)return false;
    const SemDir *a=s->out->dirs+parent,*b=s->out->dirs+d;
    return (b->flags&SE_OWNER_CLASH)==0&&
        !(b->loc.attributes&(SD_PROTECTED|SD_EXCLUDE|SD_VENDOR|SD_SAVE))&&
        a->loc.scope==b->loc.scope&&a->loc.scope_root==b->loc.scope_root;
}
static uint32_t sub(const SRun *s,uint32_t p,const wchar_t *n)
{
    uint32_t d=sem_child(s,p,n);
    return inside(s,p,d)?d:SEM_NO;
}
static bool image(const SRun *s,uint32_t d,const wchar_t *name,unsigned flag,const wchar_t *product)
{
    uint32_t i=sem_find(s,d,name);
    if(!file_ok(s,i))return false;
    const SemFile *f=s->out->rows+i;
    if(f->format!=SF_PE||!(f->evidence&flag)||(f->extra&SX_SETUP))return false;
    if(!product)return true;
    return f->product&&f->versioned&&f->publisher&&(f->evidence&SE_LAYOUT)&&
        eq(sem_product_name(s->out,f->product),product);
}
/* Metadata is kept only for the duration of one bounded grammar check. */
typedef struct {char *data;size_t size;} SmallText;
static void forget(SmallText *text)
{
    if(text->data){SecureZeroMemory(text->data,text->size);free(text->data);}
    *text=(SmallText){0};
}
static bool get_text(SRun *s,uint32_t d,const wchar_t *file,DWORD limit,SmallText *t)
{
    uint32_t i=sem_find(s,d,file);
    DsvmSemantic *o=s->out;
    if(!file_ok(s,i)||sf(s,i)->logical_bytes>limit||o->layout_documents>=512||
       o->layout_bytes+sf(s,i)->logical_bytes>(8u<<20)||!sem_time(s))return false;
    o->layout_documents++;
    t->data=sem_metadata(s,i,limit,&t->size);
    if(!t->data)return false;
    o->layout_bytes+=t->size;
    if(!t->size||memchr(t->data,0,t->size)||strstr(t->data+1,"\xef\xbb\xbf")||
       !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,t->data,(int)t->size,NULL,0)){
        forget(t);return false;
    }
    return true;
}
static char *start(SmallText *text)
{
    return text->data+(text->size>=3&&!memcmp(text->data,"\xef\xbb\xbf",3)?3:0);
}
static char *line(char **position)
{
    char *p=*position;
    if(!p||!*p)return NULL;
    size_t n=strcspn(p,"\r\n");
    *position=p+n;
    if(p[n]){
        *position+=p[n]=='\r'&&p[n+1]=='\n'?2:1;
        p[n]=0;
    }
    return p;
}
static char *clean(char *p)
{
    p+=strspn(p," \t");
    size_t n=strlen(p);
    while(n&&(p[n-1]==' '||p[n-1]=='\t'))p[--n]=0;
    return p;
}
static char *unquote(char *v)
{
    size_t n=strlen(v);
    if(n<3||(*v!='\''&&*v!='"')||v[n-1]!=*v)return NULL;
    v[n-1]=0;
    return strpbrk(v+1,"'\"\\")?NULL:v+1;
}
static bool copy_value(char *to,size_t size,const char *p)
{
    if(!p||!*p||*to||strlen(p)>=size)return false;
    memcpy(to,p,strlen(p)+1);return true;
}
static bool version(const char *x)
{
    unsigned digits=0,pieces=0;
    for(;*x;x++){
        if(*x=='.'){if(!digits||++pieces>3)return false;digits=0;}
        else if(*x<'0'||*x>'9'||++digits>7||(*x=='0'&&digits==1&&x[1]>='0'&&x[1]<='9'))return false;
    }
    return pieces>0&&digits>0;
}
static bool equal_ascii(const wchar_t *w,const char *x)
{
    while(*w&&*x&&*w==(unsigned char)*x){w++;x++;}
    return !*w&&!*x;
}
static void pending(SBranch *tree,uint32_t d,BYTE type,BYTE levels)
{
    SBranch *b=tree+d;
    if(b->extra_family){b->extra_family=255;b->extra_depth=0;return;}
    b->extra_family=type;b->extra_depth=levels;
}
/* Two independent kinds must pass. The evidence is attached only to the
 * specific verified generation. Never infer an IDE or a file owner. */
enum { A_PLATFORM,A_BUILD,A_CMD };
static bool revision(SRun *s,uint32_t d,unsigned kind)
{
    SmallText t={0};
    if(!get_text(s,d,L"source.properties",16384,&t))return false;
    char desc[96]={0},rev[40]={0},path[96]={0};bool ok=true;
    for(char *cur=start(&t),*p;ok&&(p=line(&cur))!=NULL;){
        p=clean(p);
        if(!*p||*p=='!'||*p=='#')continue;
        char *v=strchr(p,'=');
        if(!v||v==p||strchr(p,'\\')){ok=false;break;}
        *v++=0;p=clean(p);v=clean(v);
        if(!*p||p[strspn(p,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-")]){ok=false;break;}
        if(!_stricmp(p,"Pkg.Desc"))ok=!strcmp(p,"Pkg.Desc")&&copy_value(desc,sizeof(desc),v);
        else if(!_stricmp(p,"Pkg.Revision"))ok=!strcmp(p,"Pkg.Revision")&&copy_value(rev,sizeof(rev),v);
        else if(!_stricmp(p,"Pkg.Path"))ok=!strcmp(p,"Pkg.Path")&&copy_value(path,sizeof(path),v);
    }
    forget(&t);
    if(!ok||!version(rev))return false;
    const char *title=kind==A_PLATFORM?"Android SDK Platform-Tools":
        kind==A_BUILD?"Android SDK Build-Tools":"Android SDK Command-line Tools";
    size_t n=strlen(title);
    if(strncmp(desc,title,n)|| (desc[n]&&!(desc[n]==' '&&!strcmp(desc+n+1,rev))))return false;
    if(kind==A_PLATFORM)return !*path||!strcmp(path,"platform-tools");
    const wchar_t *dir=dname(s,d);
    bool latest=kind==A_CMD&&eq(dir,L"latest");
    if(!latest&&!equal_ascii(dir,rev))return false;
    const char *prefix=kind==A_BUILD?"build-tools;":"cmdline-tools;";
    return !*path||(!strncmp(path,prefix,strlen(prefix))&&
        (!strcmp(path+strlen(prefix),rev)||(latest&&!strcmp(path+strlen(prefix),"latest"))));
}
static void sdk(SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t platform=sub(s,d,L"platform-tools"),build=sub(s,d,L"build-tools"),cmd=sub(s,d,L"cmdline-tools");
    if((platform!=SEM_NO)+(build!=SEM_NO)+(cmd!=SEM_NO)<2)return;
    uint32_t verified[65];unsigned depths[65];size_t n=0;unsigned kinds=0;
    if(platform!=SEM_NO&&image(s,platform,L"adb.exe",SE_BINARY_EXE,NULL)&&
       image(s,platform,L"fastboot.exe",SE_BINARY_EXE,NULL)&&revision(s,platform,A_PLATFORM)){
        verified[n]=platform;depths[n++]=1;kinds++;
    }
    if(build!=SEM_NO){
        unsigned count=0;size_t first=n;
        for(uint32_t p=s->child[build];p!=SEM_NO;p=s->next[p]){
            if(++count>32||!sem_time(s))return;
            if(!inside(s,build,p)||sub(s,build,dname(s,p))!=p||
               !image(s,p,L"aapt2.exe",SE_BINARY_EXE,NULL)||!image(s,p,L"zipalign.exe",SE_BINARY_EXE,NULL)||
               !revision(s,p,A_BUILD))continue;
            verified[n]=p;depths[n++]=2;
        }
        if(n>first)kinds++;
    }
    if(cmd!=SEM_NO){
        unsigned count=0;size_t first=n;
        for(uint32_t p=s->child[cmd];p!=SEM_NO;p=s->next[p]){
            if(++count>32||!sem_time(s))return;
            if(!inside(s,cmd,p)||sub(s,cmd,dname(s,p))!=p)continue;
            uint32_t bin=sub(s,p,L"bin"),lib=sub(s,p,L"lib");
            uint32_t jar=sem_find(s,lib,L"sdkmanager-classpath.jar");
            if(!file_ok(s,jar)||s->out->rows[jar].format!=SF_ZIP||!present(s,bin,L"sdkmanager.bat")||
               !present(s,bin,L"avdmanager.bat")||!revision(s,p,A_CMD))continue;
            verified[n]=bin;depths[n++]=3;
        }
        if(n>first)kinds++;
    }
    if(kinds>=2)for(size_t i=0;i<n;i++)pending(tree,verified[i],ROOT(ANDROID_SDK),(BYTE)depths[i]);
}
/* Only confirm default search locations declared in a self-consistent local
 * project. Never evaluate Python code and never parse a YAML value. An
 * additional path configuration vetoes all default search hints. */
static bool project(SRun *s,uint32_t root,char ver[32])
{
    SmallText doc={0};bool seen=false,scope=false,ok=true;
    if(!get_text(s,root,L"pyproject.toml",65536,&doc))return false;
    char name[48]={0};
    for(char *cur=start(&doc),*p;ok&&(p=line(&cur))!=NULL;){
        p=clean(p);
        if(!*p||*p=='#')continue;
        if(strstr(p,"\"\"\"")||strstr(p,"'''")||p[strlen(p)-1]=='\\'){ok=false;break;}
        if(*p=='['){
            size_t len=strlen(p);
            if(len<3||p[len-1]!=']'||strpbrk(p," \t'\"")){ok=false;break;}
            scope=!strcmp(p,"[project]");
            if(scope&&seen)ok=false;
            seen|=scope;
            continue;
        }
        if(!seen){ok=false;break;}
        if(!scope)continue;
        char *value=strchr(p,'=');
        if(!value){ok=false;break;}
        *value++=0;p=clean(p);value=clean(value);
        if(!*p||p[strspn(p,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")]){ok=false;break;}
        if(!_stricmp(p,"name"))ok=!strcmp(p,"name")&&copy_value(name,sizeof(name),unquote(value));
        else if(!_stricmp(p,"version"))ok=!strcmp(p,"version")&&copy_value(ver,32,unquote(value));
    }
    forget(&doc);
    unsigned parts[3];
    if(!ok||_stricmp(name,"ComfyUI")||!sem_triplet(ver,strlen(ver),parts))return false;
    if(!get_text(s,root,L"comfyui_version.py",4096,&doc))return false;
    char value[32]={0};
    for(char *cur=start(&doc),*p;ok&&(p=line(&cur))!=NULL;){
        if(!*p||*p=='#')continue;
        char *v=strchr(p,'=');
        if(!v){ok=!*clean(p);continue;}
        *v++=0;
        ok=*p!=' '&&*p!='\t'&&!strcmp(clean(p),"__version__")&&copy_value(value,sizeof(value),unquote(clean(v)));
    }
    forget(&doc);
    return ok&&!strcmp(value,ver);
}
static const char *token(const char *q,const char *prefix)
{
    if(!q)return NULL;
    q+=strspn(q," \t");
    size_t n=strlen(prefix);
    return strncmp(q,prefix,n)?NULL:q+n;
}
static const char *quoted(const char *q,const char *literal)
{
    if(!q)return NULL;
    q+=strspn(q," \t");
    char quote=*q;
    if(quote!='\''&&quote!='"')return NULL;
    size_t n=strlen(literal);
    if(strncmp(q+1,literal,n)||q[n+1]!=quote)return NULL;
    return q+n+2;
}
static const char *join_term(const char *q,const char *value)
{
    q=token(q,"os.path.join");q=token(q,"(");q=token(q,"models_dir");
    q=token(q,",");q=quoted(q,value);return token(q,")");
}
static unsigned mappings(SRun *s,uint32_t root)
{
    static const char *const keys[]={"checkpoints","loras","vae","controlnet","text_encoders"};
    SmallText doc={0};
    if(!get_text(s,root,L"folder_paths.py",131072,&doc))return 0;
    unsigned seen=0,allow=0,deny=0;
    bool statements=true;
    for(char *cur=start(&doc),*p;(p=line(&cur))!=NULL;){
        if(!*p||*p=='#')continue;
        if(!strncmp(p,"def ",4)||!strncmp(p,"class ",6))statements=false;
        if(statements&&(strstr(p,"\"\"\"")||strstr(p,"'''")||p[strlen(p)-1]=='\\')){
            deny=UINT_MAX;break;
        }
        if(!strncmp(p,"del ",4)&&strstr(p,"folder_names_and_paths")){deny=UINT_MAX;break;}
        if(*p!='f'||strncmp(p,"folder_names_and_paths",22))continue;
        const char *index=token(p+22,"[");
        if(!statements||!index){
            if(statements&&!seen&&(token(p+22,":")||token(p+22,"=")))continue;
            deny=UINT_MAX;break;
        }
        for(unsigned k=0;k<SEM_CAP(keys);k++){
            const char *v=quoted(index,keys[k]);
            if(!v)continue;
            unsigned bit=1u<<k;
            if(seen&bit)deny|=bit;
            seen|=bit;
            v=token(v,"]");v=token(v,"=");v=token(v,"(");v=token(v,"[");
            v=join_term(v,keys[k]);
            if((k==3||k==4)&&token(v,","))v=join_term(token(v,","),k==3?"t2i_adapter":"clip");
            v=token(v,"]");v=token(v,",");v=token(v,"supported_pt_extensions");v=token(v,")");
            if(v){v+=strspn(v," \t");if(!*v||*v=='#')allow|=bit;}
        }
    }
    forget(&doc);
    return allow&~deny;
}
static void models(SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t top=sub(s,d,L"models");
    if(top==SEM_NO||!present(s,d,L"main.py")||!present(s,d,L"folder_paths.py")||
       !present(s,sub(s,d,L"comfy"),L"cli_args.py"))return;
    char ver[32]={0};
    if(!project(s,d,ver))return;
    unsigned supported=mappings(s,d);
    if(!(supported&(supported-1u)))return;
    uint32_t extra=sem_find(s,d,L"extra_model_paths.yaml");
    if(extra!=SEM_NO){
        if(file_ok(s,extra))pending(tree,d,ROOT(COMFY_APP),0);
        return;
    }
    static const wchar_t *const names[]={L"checkpoints",L"loras",L"vae",L"controlnet",L"text_encoders"};
    uint32_t match[5];unsigned count=0;
    for(unsigned j=0;j<SEM_CAP(names);j++)if(supported&(1u<<j)){
        uint32_t directory=sub(s,top,names[j]);
        if(directory!=SEM_NO)match[count++]=directory;
    }
    if(count>=2)for(unsigned j=0;j<count;j++)pending(tree,match[j],ROOT(COMFY_APP),2);
}
/* Ren'Py Windows: an executable with a companion script, the engine modules
 * and a nested Python runtime. No code or serialized archive index is loaded. */
static void engine(SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t lib=sub(s,sub(s,d,L"lib"),L"py3-windows-x86_64");
    uint32_t core=sub(s,d,L"renpy"),game=sub(s,d,L"game");
    if(lib==SEM_NO||core==SEM_NO||game==SEM_NO||!present(s,core,L"bootstrap.py")||!present(s,core,L"__init__.py")||
       !image(s,lib,L"pythonw.exe",SE_BINARY_EXE,NULL))return;
    unsigned runtimes=0,entries=0;
    if(s->offset[lib+1]-s->offset[lib]>1024||s->offset[d+1]-s->offset[d]>512)return;
    for(uint32_t j=s->offset[lib];j<s->offset[lib+1];j++){
        const wchar_t *n=sf(s,s->order[j])->name;
        if(!_wcsnicmp(n,L"python3",7)){
            size_t k=wcsspn(n+7,L"0123456789");
            if((k==1||k==2)&&eq(n+7+k,L".dll")&&image(s,lib,n,SE_BINARY_DLL,NULL))runtimes++;
        }
    }
    if(runtimes!=1)return;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        const wchar_t *n=sf(s,s->order[j])->name;size_t len=wcslen(n);
        if(len<5||len>252||!suffix(n,L".exe")||!image(s,d,n,SE_BINARY_EXE,NULL))continue;
        wchar_t sibling[256];wmemcpy(sibling,n,len-4);wmemcpy(sibling+len-4,L".py",4);
        if(present(s,d,sibling))entries++;
    }
    if(entries==1)pending(tree,game,ROOT(RENPY_GAME),1);
}
static bool packed(SRun *s,uint32_t i)
{
    const uint64_t size=sf(s,i)->logical_bytes;
    if(size<43||s->out->layout_documents>=512||s->out->layout_bytes+36>(8u<<20)||!sem_time(s))return false;
    SReader probe={0};BYTE h[34],z[2];uint64_t at=0;
    s->out->layout_documents++;
    if(!sem_open(s,i,&probe))return false;
    bool ok=sem_read(&probe,0,h,sizeof(h));
    if(ok){
        s->out->layout_bytes+=sizeof(h);
        ok=!memcmp(h,"RPA-3.0 ",8)&&h[24]==' '&&h[33]=='\n';
        for(size_t j=8;ok&&j<33;j++)if(j!=24){
            BYTE c=h[j];unsigned digit=16;
            if(c>='0'&&c<='9')digit=(unsigned)(c-'0');
            else if(c>='a'&&c<='f')digit=(unsigned)(c-'a')+10;
            else if(c>='A'&&c<='F')digit=(unsigned)(c-'A')+10;
            if(digit>15)ok=false;
            else if(j<24)at=at*16+digit;
        }
        ok=ok&&at>sizeof(h)&&at<=size-8&&sem_read(&probe,at,z,sizeof(z));
        if(ok){
            s->out->layout_bytes+=sizeof(z);
            ok=(z[0]&15u)==8u&&(z[0]>>4)<=7&&!(z[1]&32u)&&((unsigned)z[0]*256u+z[1])%31u==0;
        }
    }
    return sem_close(&probe)&&ok;
}
/* The publisher's two product names and relative files are public facts.
 * A title by itself, an arbitrary Mods folder or a product ID cannot bind a
 * game. Nothing here gives a mod its name or asserts that it is active. */
static void mods(SRun *s,SBranch *tree,uint32_t d)
{
    const SemDir *dir=s->out->dirs+d;
    if(!dir->library_checked||!dir->context||!dir->manifest_row||dir->loc.scope_root!=d+1||
       dir->loc.trust!=ST_CHECKED||dir->loc.platform!=SP_STEAM||!(dir->loc.attributes&SD_STEAM_LIVE))return;
    const SemProduct *entry=s->out->products+dir->context-1;
    if(entry->ambiguous||!eq(entry->title,L"Cyberpunk 2077"))return;
    uint32_t tools=sub(s,sub(s,d,L"tools"),L"redmod");
    if(tools==SEM_NO||!image(s,sub(s,tools,L"bin"),L"redmod.exe",SE_BINARY_EXE,L"REDmod")||
       !image(s,sub(s,sub(s,d,L"bin"),L"x64"),L"Cyberpunk2077.exe",SE_BINARY_EXE,L"Cyberpunk 2077"))return;
    pending(tree,tools,ROOT(REDMOD_GAME),2);
    uint32_t group=sub(s,d,L"mods");
    if(group==SEM_NO)return;
    uint32_t steps=0;
    for(uint32_t m=s->child[group];m!=SEM_NO;m=s->next[m]){
        if(++steps>128||!sem_time(s))break;
        if(!inside(s,group,m)||sub(s,group,dname(s,m))!=m||b3_layout_barrier(s,m))continue;
        if(sub(s,m,L"archives")==SEM_NO&&sub(s,m,L"scripts")==SEM_NO&&
           sub(s,m,L"tweaks")==SEM_NO&&sub(s,m,L"customSounds")==SEM_NO)continue;
        if(b3_mod_manifest(s,sem_find(s,m,L"info.json")))pending(tree,m,ROOT(REDMOD_GAME),2);
    }
}
/* User-home caches need an independently known root plus a live pair of
 * matching artifacts. Only location hints survive. No tool is launched and
 * no logs, credentials, account files, registry config or git URLs are parsed. */
static bool hex_tail(const wchar_t *s,unsigned len)
{
    size_t n=wcslen(s);
    return n>len+1u&&s[n-len-1u]=='-'&&wcsspn(s+n-len,L"0123456789abcdefABCDEF")==len;
}
static bool archive_pair(const SRun *s,uint32_t base,uint32_t code)
{
    unsigned steps=0;
    for(uint32_t i=s->child[code];i!=SEM_NO;i=s->next[i]){
        if(++steps>256)return false;
        const wchar_t *name=dname(s,i);size_t len=wcslen(name);
        if(!inside(s,code,i)||len<7||len>249)continue;
        const wchar_t *ver=wcsrchr(name,L'-');
        if(!ver||ver==name||wcsspn(ver+1,L"0123456789.")!=wcslen(ver+1)||wcslen(ver+1)<5)continue;
        char narrow[32];size_t vn=wcslen(ver+1);if(vn>=sizeof(narrow))continue;
        for(size_t j=0;j<=vn;j++)narrow[j]=(char)ver[1+j];
        unsigned parts[3];if(!sem_triplet(narrow,vn,parts))continue;
        wchar_t n[256];wmemcpy(n,name,len);wmemcpy(n+len,L".crate",7);
        uint32_t f=sem_find(s,base,n);
        if(file_ok(s,f)&&s->out->rows[f].format==SF_GZIP&&present(s,i,L"Cargo.toml"))return true;
    }
    return false;
}
static bool checkout(const SRun *s,uint32_t d)
{
    unsigned queries=0;
    for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
        if(++queries>128)return false;
        if(!inside(s,d,j)||!hex_tail(dname(s,j),16))continue;
        for(uint32_t k=s->child[j];k!=SEM_NO;k=s->next[k]){
            if(++queries>256)return false;
            const wchar_t *name=dname(s,k);size_t n=wcslen(name);
            if(!inside(s,j,k)||n<7||n>40||wcsspn(name,L"0123456789abcdefABCDEF")!=n)continue;
            if(present(s,k,L"Cargo.toml")&&sub(s,k,L".git")!=SEM_NO)return true;
        }
    }
    return false;
}
static void crates(const SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t reg=sub(s,d,L"registry"),idx=sub(s,reg,L"index"),cache=sub(s,reg,L"cache"),src=sub(s,reg,L"src");
    if(idx==SEM_NO||cache==SEM_NO||src==SEM_NO)return;
    unsigned queries=0;
    for(uint32_t h=s->child[cache];h!=SEM_NO;h=s->next[h]){
        if(++queries>24)return;
        const wchar_t *n=dname(s,h);
        if(!inside(s,cache,h)||!hex_tail(n,16)||sub(s,cache,n)!=h)continue;
        uint32_t meta=sub(s,idx,n),code=sub(s,src,n);
        if(!present(s,meta,L"config.json")||code==SEM_NO||!archive_pair(s,h,code))continue;
        pending(tree,idx,ROOT(CARGO_HOME),2);pending(tree,cache,ROOT(CARGO_HOME),2);
        pending(tree,src,ROOT(CARGO_HOME),2);
        uint32_t git=sub(s,sub(s,d,L"git"),L"checkouts");
        if(git!=SEM_NO&&checkout(s,git))pending(tree,git,ROOT(CARGO_HOME),2);
        return;
    }
}
static bool launcher(const SRun *s,uint32_t dist,const wchar_t *ver)
{
    wchar_t label[80],tool[80];
    if(swprintf(label,SEM_CAP(label),L"gradle-%ls",ver)<=0||
       swprintf(tool,SEM_CAP(tool),L"gradle-launcher-%ls.jar",ver)<=0)return false;
    unsigned queries=0;
    for(uint32_t j=s->child[dist];j!=SEM_NO;j=s->next[j]){
        if(++queries>24||!inside(s,dist,j))return false;
        const wchar_t *n=dname(s,j);size_t len=wcslen(n);
        if(len<16||len>40||wcsspn(n,L"0123456789abcdefghijklmnopqrstuvwxyz")!=len)continue;
        uint32_t root=sub(s,j,label),lib=sub(s,root,L"lib");
        uint32_t file=sem_find(s,lib,tool);
        if(file_ok(s,file)&&s->out->rows[file].format==SF_ZIP&&present(s,sub(s,root,L"bin"),L"gradle.bat"))
            return true;
    }
    return false;
}
static void gradle(const SRun *s,SBranch *tree,uint32_t d)
{
    uint32_t dist=sub(s,sub(s,d,L"wrapper"),L"dists"),cache=sub(s,d,L"caches");
    if(dist==SEM_NO||cache==SEM_NO||sub(s,cache,L"modules-2")==SEM_NO)return;
    uint32_t daemon=sub(s,d,L"daemon"),jdks=sub(s,d,L"jdks");
    unsigned queries=0;bool active=false,service=false;
    for(uint32_t t=s->child[dist];t!=SEM_NO;t=s->next[t]){
        if(++queries>64)return;
        const wchar_t *n=dname(s,t);size_t len=wcslen(n);
        if(!inside(s,dist,t)||len<14||len>36||_wcsnicmp(n,L"gradle-",7)||
           (!suffix(n,L"-bin")&&!suffix(n,L"-all")))continue;
        if(wcsspn(n+7,L"0123456789.")!=len-11)continue;
        wchar_t ver[40];char digits[40];
        wmemcpy(ver,n+7,len-11);ver[len-11]=0;
        for(size_t j=0;j<=len-11;j++)digits[j]=(char)ver[j];
        if(!version(digits)||sub(s,cache,ver)==SEM_NO||!launcher(s,t,ver))continue;
        active=true;
        if(present(s,sub(s,daemon,ver),L"registry.bin"))service=true;
    }
    if(!active)return;
    pending(tree,dist,ROOT(GRADLE_HOME_USER),2);pending(tree,cache,ROOT(GRADLE_HOME_USER),1);
    if(service)pending(tree,daemon,ROOT(GRADLE_HOME_USER),1);
    queries=0;
    if(jdks!=SEM_NO)for(uint32_t h=s->child[jdks];h!=SEM_NO;h=s->next[h]){
        if(++queries>32)return;
        if(inside(s,jdks,h)&&present(s,h,L"release")&&image(s,sub(s,h,L"bin"),L"java.exe",SE_BINARY_EXE,NULL)){
            pending(tree,jdks,ROOT(GRADLE_HOME_USER),1);return;
        }
    }
}
void b3_cache_prepass(SRun *s,SBranch *tree,uint32_t d)
{
    if(!s->profiles||s->opt.inventory_only||s->opt.metadata_only||s->opt.mode==SEM_BASIC||s->child[d]==SEM_NO)return;
    const wchar_t *path=s->a->dirs[d].directory.path;
    bool c=s->profiles->cargo&&eq(path,s->profiles->cargo);
    bool g=s->profiles->gradle&&eq(path,s->profiles->gradle);
    if(c==g)return;
    if(c)crates(s,tree,d);else gradle(s,tree,d);
}
/* The only inheritance permitted from these verified roots is location.
 * A recovery folder, nested project or new installation interrupts it. */
bool b3_public_extra(SRun *s,SBranch *tree,uint32_t d,bool other)
{
    SBranch *b=tree+d;
    if(s->opt.mode==SEM_BASIC||s->opt.metadata_only)return false;
    const SemDir *dir=s->out->dirs+d;
    if(dir->loc.attributes&(SD_EXCLUDE|SD_PROTECTED|SD_VENDOR|SD_SAVE)||dir->flags&SE_OWNER_CLASH||
       dir->loc.group==SG_WINDOWS)return false;
    if(!other&&s->child[d]!=SEM_NO&&!(dir->loc.attributes&SD_MOD)){
        if(!dir->loc.scope||dir->loc.group==SG_USER||dir->loc.group==SG_APPDATA){
            if(!b->dkl_root&&!b->extra_family)b3_cache_prepass(s,tree,d);
            if(sem_find(s,d,L"pyproject.toml")!=SEM_NO)models(s,tree,d);
            if(!b->dkl_root&&!b->extra_family){
                if(sem_child(s,d,L"renpy")!=SEM_NO)engine(s,tree,d);
                if(sem_child(s,d,L"build-tools")!=SEM_NO||sem_child(s,d,L"platform-tools")!=SEM_NO)sdk(s,tree,d);
            }
        }else if(dir->library_checked)mods(s,tree,d);
    }
    if(!b->extra_family)return false;
    if(b->extra_family==255||other||(b->dkl_root&&b->dkl_type!=ROOT(STEAM_LIBRARY))){
        s->out->layout_ties++;b->dkl_type=b->dkl_aux=0;b->dkl_root=0;return true;
    }
    uint32_t anchor=d;
    for(unsigned i=0;i<b->extra_depth;i++){
        if(b3_layout_barrier(s,anchor))return false;
        uint32_t p=sem_parent(s,anchor);
        if(!inside(s,p,anchor))return false;
        anchor=p;
    }
    b->dkl_type=b->extra_family;b->dkl_root=anchor+1;b->dkl_aux=0;
    if(b->dkl_type==ROOT(REDMOD_GAME))
        b->dkl_aux=eq(dname(s,sem_parent(s,d)),L"tools")?RED_TOOL_SET:RED_MOD_SET;
    if(b->dkl_type==ROOT(COMFY_APP)&&b->extra_depth==0)b->dkl_aux=COMFY_CONFIG;
    return true;
}
void b3_extra_proofs(const SBranch *b,DklMask *g)
{
    switch(b->dkl_type){
    case ROOT(CARGO_HOME):PROVE(CARGO_LAYOUT);break;
    case ROOT(GRADLE_HOME_USER):PROVE(GRADLE_LAYOUT);break;
    case ROOT(ANDROID_SDK):PROVE(SDK_LAYOUT);PROVE(TOOL_RECORD);break;
    case ROOT(RENPY_GAME):PROVE(RENPY_RUNTIME);break;
    case ROOT(COMFY_APP):
        PROVE(COMFY_LAYOUT);
        if(!(b->dkl_aux&COMFY_CONFIG))PROVE(MODEL_SEARCH);
        break;
    case ROOT(REDMOD_GAME):
        PROVE(RED_GAME);
        if(b->dkl_aux==RED_TOOL_SET)PROVE(RED_TOOL);
        if(b->dkl_aux==RED_MOD_SET)PROVE(MOD_RECORD);
        break;
    default:break;
    }
}
bool b3_extra_file(SRun *s,const SBranch *b,uint32_t i,DklMask *g)
{
    uint32_t d=sd(s,i),root=b->dkl_root-1;
    const wchar_t *n=sf(s,i)->name;
    if(b->dkl_type==ROOT(RENPY_GAME)&&sem_parent(s,d)==root&&eq(dname(s,d),L"game")&&suffix(n,L".rpa")){
        PROVE(RENPY_RUNTIME);
        if(packed(s,i)){PROVE(PACK_HEADER);PROVE(PACK_BINDING);}
        return true;
    }
    if(b->dkl_type==ROOT(COMFY_APP)&&(b->dkl_aux&COMFY_CONFIG)&&d==root&&eq(n,L"extra_model_paths.yaml")){
        PROVE(COMFY_LAYOUT);PROVE(CONFIG_BINDING);return true;
    }
    return false;
}
