#include "private.h"
#include <shlwapi.h>
/* This is deliberately limited to installed SDK / toolchain files. No
   document or personal project is opened by the declaration recognizer. */
static bool c_guard(const BYTE *h,unsigned n)
{
    unsigned directives=0;bool guarded=false,defined=false,include=false;
    for(unsigned k=0;k<n;){
        unsigned j=k;
        while(j<n&&(h[j]==' '||h[j]=='\t'))j++;
        if(j<n&&h[j]=='#'){
            j++;while(j<n&&(h[j]==' '||h[j]=='\t'))j++;
            unsigned end=j;while(end<n&&h[end]!='\r'&&h[end]!='\n')end++;
            unsigned m=end-j;
            if(m>7&&!memcmp(h+j,"ifndef",6)&&(h[j+6]==' '||h[j+6]=='\t'))guarded=true;
            else if(m>7&&!memcmp(h+j,"define",6)&&(h[j+6]==' '||h[j+6]=='\t'))defined=true;
            else if(m>=11&&!memcmp(h+j,"pragma once",11))guarded=true;
            else if(m>9&&!memcmp(h+j,"include",7)&&
                (memchr(h+j,'<',m)||memchr(h+j,'"',m)))include=true;
            else if(!(m>=2&&!memcmp(h+j,"if",2))&&!(m>=5&&!memcmp(h+j,"endif",5)))goto next;
            directives++;
        }
next:
        while(k<n&&h[k]!='\n'&&h[k]!='\r')k++;
        if(k<n)k++;
    }
    return directives>=2&&((guarded&&(defined||include))||(include&&defined));
}
void sem_compiler_header(SRun *s,uint32_t i)
{
    SemFile *r=s->out->rows+i;const DsvmFile *f=sf(s,i);
    if(f->logical_bytes<40)return;
    BYTE h[1536];SReader rd;
    if(!sem_open(s,i,&rd))return;
    DWORD n=(DWORD)(f->logical_bytes>sizeof(h)?sizeof(h):f->logical_bytes);
    bool read=sem_read(&rd,0,h,n);
    bool alien=read&&(!memcmp(h,"MZ",2)||!memcmp(h,"PK\003\004",4)||!memcmp(h,"%PDF",4)||
        !memcmp(h,"\211PNG",4)||memchr(h,0,n));
    bool verified=read&&!alien&&c_guard(h,n);
    SecureZeroMemory(h,sizeof(h));
    if(!sem_close(&rd)||!read)return;
    if(alien){r->evidence|=SE_CLASH;return;}
    if(verified)r->extra|=SX_SOURCE;
}
/* Public distribution evidence is versioned and only supports basic use.
   Never assert a data format, integrity or publisher from a size match. */
static uint64_t released_file(SRun *s,uint32_t i,unsigned which)
{
    const SemLocation *l=&s->out->dirs[sd(s,i)].loc;
    const DsvmFile *f=sf(s,i);const SemFile *r=s->out->rows+i;
    if(!l->scope_root||l->basis!=SB_STEAM||l->platform!=SP_STEAM||l->trust!=ST_CHECKED||
       (l->attributes&(SD_MOD|SD_SAVE|SD_VENDOR|SD_EXCLUDE))||!s->kb||sem_skip_row(s,i)||
       !f->identity_known||!f->change_known||f->links!=1||ds_policy(f->attributes)!=DSVM_IO||
       (r->evidence&(SE_DENIED|SE_ALIAS|SE_LIMIT|SE_OWNER_CLASH|SE_CLASH|SE_CHANGED|SE_WEAK_ID)))return 0;
    uint32_t root=l->scope_root-1;
    uint64_t known=s->out->dirs[root].distributions;
    if(!known)return 0;
    const wchar_t *base=s->a->dirs[root].directory.path;
    size_t n=wcslen(base);
    if(_wcsnicmp(base,f->path,n)||f->path[n]!='\\')return 0;
    const wchar_t *p=f->path+n+1;BYTE normalized[512],digest[32];
    n=wcslen(p);if(!n||n>=sizeof(normalized))return 0;
    for(size_t j=0;j<n;j++){
        wchar_t c=p[j];
        if(c>'~'||c<' ')return 0;
        normalized[j]=(BYTE)(c=='\\'?'/':c>='A'&&c<='Z'?c+'a'-'A':c);
    }
    if(!sem_digest(normalized,n,digest))return 0;
    uint64_t matches=0;
    for(unsigned j=0;j<s->kb->records;j++){
        SDistRule *a=s->kb->constraints+j;
        if(a->kind==which&&(known&(1ull<<a->build))&&a->low<=f->logical_bytes&&
            f->logical_bytes<=a->high&&!memcmp(digest,a->digest,32))matches|=1ull<<a->build;
    }
    return matches;
}
static void companion(SRun *s,uint32_t i)
{
    const DsvmFile *f=sf(s,i);size_t n=wcslen(f->name);
    if(n<5||n>=255)return;
    wchar_t name[260];memcpy(name,f->name,(n-4)*sizeof(wchar_t));memcpy(name+n-4,L".bhd",sizeof(L".bhd"));
    uint32_t j=sem_find(s,sd(s,i),name);
    if(j==SEM_NO||!sf(s,j)->logical_bytes||!f->logical_bytes)return;
    SemFile *r=s->out->rows+i,*peer=s->out->rows+j;
    if(peer->evidence&(SE_CLASH|SE_WEAK_ID|SE_ALIAS|SE_CHANGED|SE_DENIED))return;
    /* A matching BHD may itself be opaque. It is not proof of BDT format,
       membership or payload. Keep only a contextual association. */
    r->extra|=SX_INSTALLED;r->evidence|=SE_NEIGHBOR;s->out->peer_checks++;
    if(peer->format==SF_BHD&&!sem_bad(peer))r->peer=j+1;
    if(!(released_file(s,i,2)&released_file(s,j,3)))return;
    /* Recheck metadata on both objects, never inspect a BDT body. */
    SReader rd;
    if(!sem_open_attributes(s,j,&rd)||!sem_close(&rd)||!sem_open_attributes(s,i,&rd)||!sem_close(&rd))return;
    r->distribution=2;r->evidence|=SE_NEIGHBOR;
}
/* Unity publishes the relation of its Windows player to the numbered,
   extensionless scene files. Check the serialized header independently.
   Never generalize from that directory to arbitrary unnamed data. */
static bool numbered_scene(const wchar_t *p)
{
    if(_wcsnicmp(p,L"level",5)||!p[5])return false;
    for(unsigned j=5;p[j];j++)if(j>10||p[j]<'0'||p[j]>'9')return false;
    return true;
}
static bool player_root(SRun *s,uint32_t d)
{
    if(!suffix(dname(s,d),L"_Data"))return false;
    uint32_t dll=sem_find(s,sem_parent(s,d),L"UnityPlayer.dll"),app=sem_find(s,d,L"globalgamemanagers");
    if(dll==SEM_NO||app==SEM_NO||!sf(s,app)->logical_bytes)return false;
    const SemFile *player=s->out->rows+dll;
    return player->format==SF_PE&&(player->evidence&SE_BINARY_DLL)&&!sem_bad(player)&&
        !sem_bad(s->out->rows+app);
}
static void scene(SRun *s,uint32_t i)
{
    SemFile *row=s->out->rows+i;
    const DsvmFile *f=sf(s,i);
    if(row->hint||sem_bad(row)||f->logical_bytes<128)return;
    BYTE data[128];SReader rd;uint32_t flags=0;
    if(!sem_open(s,i,&rd))return;
    bool ok=sem_read(&rd,0,data,sizeof(data));
    bool alien=ok&&(!memcmp(data,"MZ",2)||!memcmp(data,"PK\003\004",4)||!memcmp(data,"%PDF",4)||
        !memcmp(data,"\211PNG",4));
    bool valid=ok&&!alien&&sem_unity(data,sizeof(data),f->logical_bytes,true,&flags);
    SecureZeroMemory(data,sizeof(data));
    if(!sem_close(&rd))return;
    if(alien){row->evidence|=SE_CLASH;return;}
    if(valid){
        row->format=SF_SERIALIZED;row->evidence|=SE_HEADER|SE_NEIGHBOR|flags;
    }
}
/* An IW header alone is reproducible in twelve bytes. Only keep this
   limited signature inside a verified game with a supporting file set.
   The header never names the game and does not verify the payload. */
static void qualify_fastfiles(SRun *s,SemDir *dir,uint32_t d,bool game)
{
    unsigned supported=0;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        uint32_t i=s->order[k];
        SemFile *r=s->out->rows+i;
        if((r->format==SF_FASTFILE||r->format==SF_KAPI)&&!sem_bad(r)&&(r->evidence&SE_HEADER))
            supported++;
    }
    if(!supported)return;
    bool accept=game&&supported>=3&&!(dir->loc.attributes&(SD_EXCLUDE|SD_MOD|SD_VENDOR|SD_SAVE));
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        SemFile *r=s->out->rows+s->order[k];
        if(r->format!=SF_FASTFILE)continue;
        if(accept)r->evidence|=SE_NEIGHBOR;
        else{
            r->format=0;r->evidence&=~(uint32_t)SE_HEADER;
            r->evidence|=SE_OPAQUE|SE_REVIEW;
        }
    }
}
/* Only the header length and block directory bounds are checked.
   A bundle is not evidence for a game title, even in a player tree. */
static bool player_folder(SRun *s,uint32_t d)
{
    const uint32_t owner=s->out->dirs[d].loc.scope;
    for(unsigned n=0;d!=SEM_NO&&n<32;n++,d=sem_parent(s,d)){
        if(s->out->dirs[d].loc.scope!=owner)break;
        if(player_root(s,d))return true;
    }
    return false;
}
static void unnamed_bundle(SRun *s,uint32_t i)
{
    SemFile *row=s->out->rows+i;const DsvmFile *f=sf(s,i);
    if(row->hint||sem_bad(row)||f->logical_bytes<128)return;
    SReader rd;
    BYTE data[128];uint32_t flags=0;
    if(!sem_open(s,i,&rd))return;
    bool magic=sem_read(&rd,0,data,8)&&!memcmp(data,"UnityFS\0",8);
    bool valid=magic&&sem_read(&rd,8,data+8,120)&&sem_unity(data,sizeof(data),f->logical_bytes,false,&flags);
    SecureZeroMemory(data,sizeof(data));
    if(!sem_close(&rd))return;
    if(valid){
        row->format=SF_UNITY;row->evidence|=SE_HEADER|SE_NEIGHBOR|flags;
    }else if(magic)row->evidence|=SE_REVIEW|flags;
}
static bool components(const wchar_t *path)
{
    return StrStrIW(path,L"\\node_modules\\")||StrStrIW(path,L"\\Office16\\")||
        StrStrIW(path,L"\\resources\\app\\")||StrStrIW(path,L"\\site-packages\\");
}
static bool shipped_help(const wchar_t *path)
{
    return StrStrIW(path,L"\\Doc\\html\\")||StrStrIW(path,L"\\Docs\\html\\")||StrStrIW(path,L"\\Help\\");
}
/* A graphics plugin can be stored under a vendor-specific suffix. Require
   actual DLL code layout and version evidence in an installed environment.
   Do not infer the publishing party or game from this check. */
static void plugin_module(SRun *s,uint32_t i)
{
    if(sf(s,i)->logical_bytes<65536)return;
    SemFile *r=s->out->rows+i;
    BYTE h[64];SReader reader;
    if(!sem_open(s,i,&reader))return;
    wchar_t product[112]={0};uint32_t flags=0;
    bool pe=sem_read(&reader,0,h,sizeof(h))&&!memcmp(h,"MZ",2)&&sem_pe(&reader,h,&flags,product);
    SecureZeroMemory(h,sizeof(h));
    if(!sem_close(&reader)||!pe)return;
    r->format=SF_PE;r->evidence|=SE_HEADER|flags;
    if(!(flags&SE_BINARY_DLL)||!(flags&SE_LAYOUT)||
       (!StrStrIW(sem_product_name(s->out,r->publisher),L"NVIDIA")&&
        !StrStrIW(product,L"NVIDIA")&&!StrStrIW(product,L"DLSS"))){
        r->evidence|=SE_CLASH|SE_REVIEW;r->candidates=0;return;
    }
    if(*product){
        uint32_t id=sem_product(s,product,SE_PE_PRODUCT);
        if(id){r->product=id;r->evidence|=SE_PE_PRODUCT;}
    }
    r->evidence|=SE_VENDOR;
}
void sem_probe_extra(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t d=0;d<o->dir_count;d++){
        if(!(d%256)&&!sem_tick(s,SEM_HEADERS,o->count,o->count+1))return;
        SemDir *dir=o->dirs+d;
        const SemLocation *l=&dir->loc;
        bool installation=l->scope&&l->trust==ST_CHECKED&&
            (l->group==SG_GAME||l->group==SG_APP||l->group==SG_PLATFORM);
        uint32_t a=l->attributes;
        bool plain=installation&&!(a&(SD_MOD|SD_SAVE|SD_EXCLUDE|SD_VENDOR));
        qualify_fastfiles(s,dir,d,plain&&l->group==SG_GAME);
        bool player=plain&&player_root(s,d);
        bool bundles=plain&&s->opt.mode!=SEM_BASIC&&(a&SD_ASSETS)&&player_folder(s,d);
        bool engineering=installation&&((a&SD_DEV)||dir->python_level||
            StrStrIW(sem_scope_title(o,l->scope),L"Python")||StrStrIW(sem_scope_title(o,l->scope),L"Blender"));
        for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
            if(!(k%128)&&(!sem_time(s)||!sem_tick(s,SEM_HEADERS,o->count,o->count+1)))return;
            uint32_t i=s->order[k];SemFile *r=o->rows+i;const DsvmFile *f=sf(s,i);
            if(r->format||!f->logical_bytes||r->evidence&(SE_CHANGED|SE_DENIED|SE_LIMIT|SE_ALIAS|SE_WEAK_ID|SE_CLASH))continue;
            const wchar_t *x=f->extension;
            if(!s->opt.legacy_layers&&s->opt.mode!=SEM_BASIC&&eq(x,L"asar")&&
               !(a&(SD_SAVE|SD_PROTECTED|SD_EXCLUDE))&&!(r->evidence&(SE_INVALID|SE_OPAQUE))){
                sem_asar(s,i);
            }else if(plain&&s->opt.mode!=SEM_BASIC&&(eq(x,L"js")||eq(x,L"cjs")||eq(x,L"mjs"))&&
               components(f->path)&&!(r->evidence&(SE_WHEEL|SE_REVIEW|SE_INVALID))){
                sem_script_header(s,i);
            }else if(plain&&s->opt.mode!=SEM_BASIC&&(eq(x,L"htm")||eq(x,L"html"))&&shipped_help(f->path)){
                sem_help_header(s,i);
            }else if(plain&&eq(x,L"dlsss")){
                plugin_module(s,i);
            }else if(player&&!*x&&(numbered_scene(f->name)||eq(f->name,L"globalgamemanagers"))){
                scene(s,i);
            }else if(bundles&&!*x&&f->logical_bytes>=128){
                unnamed_bundle(s,i);
            }else if(plain&&s->opt.mode!=SEM_BASIC&&(eq(x,L"glsl")||eq(x,L"osl"))&&
                (StrStrIW(f->path,L"\\shaders\\")||StrStrIW(f->path,L"\\osl\\")||
                 StrStrIW(f->path,L"\\materialx\\")||StrStrIW(f->path,L"\\glsl\\"))){
                sem_shader_header(s,i,eq(x,L"osl"));
            }else if(plain&&s->opt.mode!=SEM_BASIC&&eq(x,L"bytes")){
                sem_generic_header(s,i);
            }else if(eq(x,L"dat")||eq(x,L"bin")||eq(x,L"db3")||eq(x,L"obj")){
                if(eq(x,L"dat"))dir->cohorts++;
                if((installation&&!(a&(SD_MOD|SD_SAVE)))||eq(x,L"obj")||eq(x,L"db3")||
                    (s->opt.mode==SEM_DEEP&&(s->opt.focus_dir||s->opt.focus_file)&&sem_focused(s,i)))
                    sem_generic_header(s,i);
                else if(!s->opt.legacy_layers&&!(a&(SD_MOD|SD_SAVE|SD_PROTECTED|SD_EXCLUDE|SD_VENDOR))&&eq(f->name,L"icudtl.dat"))
                    sem_named_icu(s,i);
                if(installation&&eq(x,L"dat")&&(a&SD_DLC)&&(r->extra&SX_GENERIC)&&
                   !r->format&&!sem_bad(r)&&released_file(s,i,1))r->distribution=1;
            }else if(eq(x,L"bdt")&&installation&&l->group==SG_GAME)companion(s,i);
            else if(s->opt.mode!=SEM_BASIC&&engineering&&!(a&(SD_MOD|SD_VENDOR))&&
                (!eq(dname(s,d),L"site-packages")||r->member||r->peer)&&
                (eq(x,L"py")||eq(x,L"pyi"))&&!(r->evidence&(SE_REVIEW|SE_INVALID))){
                sem_source_evidence(s,i);
            }else if(s->opt.mode!=SEM_BASIC&&engineering&&(a&SD_SOURCE)&&
                (eq(x,L"h")||eq(x,L"hxx")||eq(x,L"hpp")||eq(x,L"cuh")))sem_compiler_header(s,i);
        }
    }
}
