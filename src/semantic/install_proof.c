#include "private.h"
#include <shlwapi.h>
/* Installation scope is a location. Product / file ownership is resolved later.
   File counts are observed, but are never positive or negative evidence. */
bool sem_broad_location(const wchar_t *path)
{
    if(!path||!*path)return true;
    const wchar_t *n=leaf(path);
    size_t length=wcslen(path);
    if(!*n||(length>=2&&path[length-1]==L':')||wcschr(n,L':'))return true;
    static const wchar_t *const deny[]={
        L"Users",L"Documents and Settings",L"Program Files",L"Program Files (x86)",L"ProgramData",
        L"Windows",L"System32",L"SysWOW64",L"winsxs",L"AppData",L"Local",L"Roaming",
        L"Desktop",L"Documents",L"Downloads",L"Download",L"Videos",L"Pictures",L"Music",
        L"Temp",L"Backup",L"Backups",L"Archive",L"SteamLibrary",L"SteamApps",L"common",L"workshop",
        L"XboxGames",L"Epic Games",L"Games",L"Apps",L"Applications",L"Software",L"Tools",
        L"Mods",L"Plugins",L"vendor",L"shared",L"第三方",L"软件",L"游戏",L"下载",L"文档",L"桌面",
        L"下载目录",L"游戏库",L"游戏目录",L"安装包",L"游戏中心",L"工具",L"公共",L"程序"
    };
    for(size_t k=0;k<SEM_CAP(deny);k++)if(eq(n,deny[k]))return true;
    const wchar_t *p=wcsrchr(path,L'\\');
    if(p&&p-path>=6&&_wcsnicmp(p-6,L"\\Users",6)==0)return true;
    return false;
}
static bool pe_flag(const SRun *s,uint32_t i,uint32_t kind)
{
    if(i==SEM_NO)return false;
    const SemFile *r=s->out->rows+i;
    return r->format==SF_PE&&(r->evidence&kind)&&!sem_bad(r);
}
static bool direct_dll(const SRun *s,uint32_t d,const wchar_t *name)
{
    return pe_flag(s,sem_find(s,d,name),SE_BINARY_DLL);
}
static bool resources(const SRun *s,uint32_t d,unsigned kind)
{
    if(d==SEM_NO)return false;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        const SemFile *r=s->out->rows+s->order[k];
        if(sem_bad(r))continue;
        if(kind==SLY_UE&&(r->format==SF_PAK||((r->format==SF_UTOC||r->format==SF_UCAS)&&r->peer&&(r->evidence&SE_INDEX))))return true;
        if(kind==SLY_UNITY&&(r->format==SF_SERIALIZED||r->format==SF_UNITY))return true;
        if(kind==SLY_SOURCE&&r->format==SF_VPK)return true;
    }
    return false;
}
static bool matching_pe(const SRun *s,uint32_t d,uint32_t prod)
{
    if(d==SEM_NO)return false;
    for(uint32_t k=s->offset[d];k<s->offset[d+1];k++){
        uint32_t i=s->order[k];const SemFile *r=s->out->rows+i;
        if(pe_flag(s,i,SE_BINARY_EXE)&&r->product==prod&&r->versioned)return true;
    }
    return false;
}
static bool game_parent(const SRun *s,uint32_t d)
{
    uint32_t p=sem_parent(s,d);
    if(p!=SEM_NO)return eq(dname(s,p),L"Games")||eq(dname(s,p),L"XboxGames")||eq(dname(s,p),L"Epic Games");
    /* When only the title was selected, the parent is outside the inventory.
       Compare the supplied path's last parent segment without opening it. */
    const wchar_t *start=s->a->dirs[d].directory.path,*last=wcsrchr(start,L'\\');
    if(!last||last==start)return false;
    const wchar_t *first=last;
    while(first>start&&first[-1]!=L'\\')first--;
    size_t n=(size_t)(last-first);
    return (n==5&&!_wcsnicmp(first,L"Games",n))||(n==9&&!_wcsnicmp(first,L"XboxGames",n))||
        (n==10&&!_wcsnicmp(first,L"Epic Games",n));
}
static bool unity(const SRun *s,uint32_t d,uint32_t player)
{
    if(!direct_dll(s,d,L"UnityPlayer.dll"))return false;
    const wchar_t *n=sf(s,player)->name;size_t len=wcslen(n);
    if(!suffix(n,L".exe")||len<5||len>244)return false;
    wchar_t key[256];memcpy(key,n,(len-4)*sizeof(wchar_t));memcpy(key+len-4,L"_Data",sizeof(L"_Data"));
    uint32_t data=sem_child(s,d,key);
    uint32_t gm=sem_find(s,data,L"globalgamemanagers");
    if(gm==SEM_NO||sem_bad(s->out->rows+gm)||sf(s,gm)->logical_bytes<16)return false;
    if(sem_child(s,data,L"Managed")==SEM_NO&&!direct_dll(s,d,L"GameAssembly.dll"))return false;
    if(s->out->dirs[data].loc.scope_root||s->out->dirs[data].flags&SE_OWNER_CLASH)return false;
    return resources(s,data,SLY_UNITY)||resources(s,sem_child(s,data,L"StreamingAssets"),SLY_UNITY);
}
static bool unreal(const SRun *s,uint32_t d,uint32_t prod,bool manifest)
{
    if(sem_child(s,d,L"Engine")==SEM_NO)return false;
    unsigned matches=0;
    for(uint32_t j=s->child[d];j!=SEM_NO;j=s->next[j]){
        if(eq(dname(s,j),L"Engine")||s->out->dirs[j].loc.scope_root||s->out->dirs[j].flags&SE_OWNER_CLASH)continue;
        uint32_t bins=sem_child(s,j,L"Binaries");
        if(bins==SEM_NO||(!manifest&&!matching_pe(s,sem_child(s,bins,L"Win64"),prod)&&
            !matching_pe(s,sem_child(s,bins,L"Win32"),prod)))continue;
        uint32_t pak=sem_child(s,sem_child(s,j,L"Content"),L"Paks");
        if(resources(s,pak,SLY_UE)||resources(s,sem_child(s,pak,L"Windows"),SLY_UE))matches++;
    }
    return matches==1;
}
/* Recognise nested GameInfo / FileSystem / SearchPaths keys only. Values
   and declared paths are discarded and are never used to open a file. */
static bool info_keys(const char *p,size_t len)
{
    size_t j=0;
    if(len>=3&&!memcmp(p,"\xef\xbb\xbf",3))j=3;
    int depth=0,fs=0,paths=0;
    bool root=false,got=false,pending=false;
    char key[32]={0};
    while(j<len){
        char ch=p[j++];
        if(ch=='\t'||ch==' '||ch=='\n'||ch=='\r')continue;
        if(ch=='/'&&j<len&&p[j]=='/'){while(j<len&&p[j]!='\n')j++;continue;}
        if(ch=='{'){
            if(!pending||depth>=32)return false;
            if(!depth){if(root||_stricmp(key,"GameInfo"))return false;root=true;}
            if(depth==1&&!_stricmp(key,"FileSystem"))fs=2;
            if(fs==depth&&depth==2&&!_stricmp(key,"SearchPaths"))paths=3;
            depth++;pending=false;continue;
        }
        if(ch=='}'){
            if(!depth||pending)return false;
            if(depth==paths)paths=0;
            if(depth==fs)fs=0;
            depth--;continue;
        }
        if(!depth&&root)return false;
        bool quoted=ch=='"';size_t first=quoted?j:j-1;
        if(quoted){
            while(j<len&&p[j]!='"'){
                if(!p[j])return false;
                if(p[j]=='\\'&&j+1<len)j++;
                j++;
            }
            if(j==len)return false;
        }else while(j<len&&p[j]!=' '&&p[j]!='\t'&&p[j]!='\r'&&p[j]!='\n'&&p[j]!='{'&&p[j]!='}')j++;
        size_t size=j-first;
        if(quoted)j++;
        if(!pending){
            key[0]=0;
            if(size&&size<sizeof(key)){memcpy(key,p+first,size);key[size]=0;}
        }else if(paths==depth&&depth==3&&size&&(!_stricmp(key,"Game")||!_stricmp(key,"Mod")))got=true;
        pending=!pending;
    }
    return root&&got&&!depth&&!pending;
}
static bool game_info(SRun *s,uint32_t d,const wchar_t *n)
{
    uint32_t i=sem_find(s,d,n);
    if(i==SEM_NO||sem_bad(s->out->rows+i)||(s->review&&!s->review[i]))return false;
    uint64_t len=sf(s,i)->logical_bytes;
    if(len<32||len>65536)return false;
    SReader rd;if(!sem_open(s,i,&rd))return false;
    char *buf=malloc((size_t)len);
    bool good=buf&&sem_read(&rd,0,buf,(DWORD)len)&&!memchr(buf,0,(size_t)len)&&info_keys(buf,(size_t)len);
    if(buf){SecureZeroMemory(buf,(size_t)len);free(buf);}
    return sem_close(&rd)&&good;
}
static uint32_t single_program(const SRun *s,uint32_t d)
{
    if(d==SEM_NO)return SEM_NO;
    uint32_t first=SEM_NO;
    for(uint32_t j=s->offset[d];j<s->offset[d+1];j++){
        uint32_t i=s->order[j];const SemFile *r=s->out->rows+i;
        if(!pe_flag(s,i,SE_BINARY_EXE)||!r->product||!r->versioned)continue;
        if(first!=SEM_NO&&s->out->rows[first].product!=r->product)return SEM_NO;
        first=i;
    }
    return first;
}
static uint32_t valve(SRun *s,uint32_t d)
{
    uint32_t runtime=sem_child(s,d,L"game");
    uint32_t bin=sem_child(s,sem_child(s,runtime,L"bin"),L"win64");
    bool modern=direct_dll(s,bin,L"engine2.dll");
    if(!modern){
        runtime=d;bin=sem_child(s,d,L"bin");
        if(!direct_dll(s,bin,L"engine.dll"))return SEM_NO;
    }
    uint32_t entry=single_program(s,modern?bin:d);
    if(entry==SEM_NO&&!s->out->dirs[d].loc.scope)return SEM_NO;
    unsigned modules=0;
    for(uint32_t j=s->child[runtime];j!=SEM_NO;j=s->next[j]){
        if(s->out->dirs[j].loc.scope_root||s->out->dirs[j].flags&SE_OWNER_CLASH||!resources(s,j,SLY_SOURCE))continue;
        if(game_info(s,j,modern?L"gameinfo.gi":L"gameinfo.txt")){
            s->out->dirs[j].local_source=modern?2:1;modules++;
        }
    }
    if(!modules)return SEM_NO;
    s->out->dirs[d].layout_kind=SLY_SOURCE;
    return entry;
}
void sem_install_proof(SRun *s,uint32_t d,uint32_t anchor,bool mixed)
{
    SemDir *dir=s->out->dirs+d;
    if(s->opt.legacy_layers||dir->flags&SE_OWNER_CLASH||dir->loc.attributes&(SD_PROTECTED|SD_EXCLUDE|SD_TOOL))return;
    if(dir->loc.group==SG_WINDOWS||dir->loc.group==SG_USER||dir->loc.group==SG_APPDATA)return;
    uint32_t entry=single_program(s,d);
    if(sem_broad_location(s->a->dirs[d].directory.path))return;
    bool game=false,manifested=false;
    const SemLocation *loc=&dir->loc;
    /* A named, live installation and a structural content pairing can
       corroborate an installation independently of the bootstrap program.
       This does not assign the program to that publisher or make it a launcher. */
    if(!mixed&&anchor&&loc->platform==SP_STEAM&&loc->trust==ST_CHECKED&&loc->scope){
        const SemProduct *m=s->out->products+loc->scope-1;
        size_t n=wcslen(m->title);
        if(n&&n<112&&m->catalog!=SCAT_MISMATCH&&m->catalog!=SCAT_EXTRA&&m->catalog!=SCAT_AMBIGUOUS&&
           eq(m->title,dname(s,d))){
            wchar_t file[128];memcpy(file,m->title,n*sizeof(wchar_t));memcpy(file+n,L".exe",sizeof(L".exe"));
            manifested=pe_flag(s,sem_find(s,d,file),SE_BINARY_EXE);
        }
    }
    if(!mixed&&anchor&&(entry!=SEM_NO||manifested)){
        if(entry!=SEM_NO&&unity(s,d,entry)){
            game=game_parent(s,d)&&
                (direct_dll(s,d,L"steam_api64.dll")||direct_dll(s,d,L"steam_api.dll"));
            dir->layout_kind=SLY_UNITY;
        }else if(unreal(s,d,anchor,manifested)){dir->layout_kind=SLY_UE;game=true;}
    }
    if(!dir->layout_kind&&s->opt.mode!=SEM_BASIC){
        uint32_t v=valve(s,d);
        if(v!=SEM_NO){entry=v;game=true;}
    }
    if(!dir->layout_kind||entry==SEM_NO||mixed)return;
    SemFile *exe=s->out->rows+entry;
    const wchar_t *label=sem_product_name(s->out,exe->product);
    if(!label||!sem_clean_title(label)||wcslen(label)<3)return;
    if(!dir->loc.scope){
        /* A signed-looking resource string is insufficient. Bind a portable
           title only if a second local name matches, plus the engine layout. */
        const wchar_t *fn=sf(s,entry)->name;
        size_t n=wcslen(label);
        if(!eq(label,dname(s,d))&&!(wcslen(fn)==n+4&&suffix(fn,L".exe")&&!_wcsnicmp(fn,label,n)))return;
        if(eq(label,L"Unity")||eq(label,L"Unreal Engine")||eq(label,L"Launcher")||eq(label,L"Setup")||eq(label,L"Game"))return;
        sem_attach(s,d,label,game?SG_GAME:SG_APP,SP_NONE,SB_APP_LAYOUT,ST_CHECKED,SD_PORTABLE|(game?SD_GAME:0));
    }
    if(dir->loc.scope&&dir->loc.trust==ST_CHECKED&&eq(label,sem_scope_title(s->out,dir->loc.scope)))exe->checks|=SV_CONFIRMED_ROOT;
}
