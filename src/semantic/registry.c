#include "layout_profiles.h"
#include <shlobj.h>
#include <shlwapi.h>
/* Only product name, publisher and installation path strings are used. No environment expansion,
   shell invocation, shortcuts, icon extraction, or installer execution. */
static bool value(HKEY key,const wchar_t *name,wchar_t *out,DWORD n)
{
    DWORD type=0,bytes=n*sizeof(*out);
    if(RegQueryValueExW(key,name,NULL,&type,(BYTE *)out,&bytes)!=ERROR_SUCCESS||
       type!=REG_SZ||bytes<4||bytes>n*sizeof(*out)||bytes%2||out[bytes/2-1])return false;
    return wcslen(out)==bytes/2-1;
}
bool sem_clean_title(const wchar_t *name)
{
    if(!name||!*name||wcslen(name)>110)return false;
    for(;*name;name++){
        if(*name<32||(*name>=127&&*name<=159)||(*name>=0x2028&&*name<=0x202e)||
           (*name>=0x2066&&*name<=0x2069)||*name=='\\'||*name=='/')return false;
    }
    return true;
}
static bool location(const wchar_t *path)
{
    if(!path||wcslen(path)<4||path[1]!=':'||path[2]!='\\'||wcspbrk(path+2,L"*?<>|\"/:"))return false;
    if(!((*path>='A'&&*path<='Z')||(*path>='a'&&*path<='z')))return false;
    for(const wchar_t *p=path+3;*p;){
        size_t n=wcscspn(p,L"\\");
        if(!n||p[n-1]=='.'||p[n-1]==' ')return false;
        p+=n;if(*p)p++;
    }
    return true;
}
/* Resolve against the observed directory tree, including an inventory
   whose root is already below a registered installation. Never re-scan it. */
uint32_t sem_locate(const SRun *s,uint32_t root,const wchar_t *full)
{
    if(root>=s->out->dir_count||!full)return SEM_NO;
    const wchar_t *base=s->a->dirs[root].directory.path;
    if(ds_within(full,base,true))return root;
    if(!ds_within(base,full,true))return SEM_NO;
    const wchar_t *at=full+wcslen(base);if(*at=='\\')at++;
    while(*at){
        size_t n=wcscspn(at,L"\\");
        wchar_t part[256];if(!n||n>=SEM_CAP(part))return SEM_NO;
        memcpy(part,at,n*sizeof(wchar_t));part[n]=0;
        root=sem_child(s,root,part);
        if(root==SEM_NO)return SEM_NO;
        at+=n;if(*at)at++;
    }
    return root;
}
static bool generic_root(const wchar_t *folder)
{
    static const wchar_t *names[]={L"windows",L"users",L"program files",L"program files (x86)",L"programdata",
        L"common files",L"app",L"apps",L"games",L"steamapps",L"common",L"software",L"system32",L"documents",
        L"downloads",L"desktop",L"appdata",L"roaming",L"local",L"localLow",L"public",L"tools",L"programs",
        L"packages",L"temp",L"shared",L"xboxgames",L"windowsapps"};
    for(unsigned k=0;k<SEM_CAP(names);k++)if(eq(folder,names[k]))return true;
    return false;
}
static void install_location(SRun *s,const wchar_t *path,const wchar_t *title,unsigned kind,unsigned platform,
                             const KNOWNFOLDERID *known_folder,bool strong,unsigned detail)
{
    if(!location(path)||!sem_clean_title(title))return;
    wchar_t *full=NULL;
    if(ds_path(path,&full))return;
    if(known_folder==&FOLDERID_Profile||known_folder==&FOLDERID_LocalAppData)
        b3_profile_start(s,full,known_folder==&FOLDERID_LocalAppData);
    size_t len=wcslen(full);
    if(!known_folder&&(len<8||generic_root(leaf(full))||StrStrIW(full,L"\\steamapps\\common\\"))){
        free(full);return;
    }
    for(size_t i=0;i<s->origins;i++){
        uint32_t d=sem_locate(s,s->roots[i],full);if(d==SEM_NO)continue;
        SemLocation *l=&s->out->dirs[d].loc;
        uint32_t id;
        if(known_folder){
            id=sem_product(s,title,SB_KNOWN_FOLDER+0x10000u);
            if(!id)continue;
            if(kind==SG_USER||kind==SG_APPDATA)l->user=id;
            if(l->specificity>len)continue;
            if(l->scope&&l->basis!=SB_KNOWN_FOLDER)continue;
            l->known_folder=(BYTE)(kind==SG_USER&&detail<=SUF_SAVES?detail:0);
            l->group=(BYTE)kind;l->scope=id;l->trust=ST_CHECKED;l->basis=SB_KNOWN_FOLDER;
            l->attributes=kind==SG_APPDATA?SD_USERDATA:kind==SG_WINDOWS?SD_SYSTEM:0;
            l->specificity=(uint16_t)len;l->scope_root=d+1;
        }else{
            if(l->basis==SB_KNOWN_FOLDER&&(l->group==SG_WINDOWS||l->specificity>=len))continue;
            if(l->basis==SB_REGISTERED&&l->specificity>len)continue;
            if(l->basis==SB_REGISTERED&&l->specificity<len){
                uint32_t user=l->user;*l=(SemLocation){0};l->user=user;
            }
            sem_attach(s,d,title,kind,platform,SB_REGISTERED,ST_LIKELY,SD_INSTALL|(strong?SD_EXACT:0));
            if(l->basis==SB_REGISTERED){
                l->specificity=(uint16_t)len;
                if(detail&&l->scope&&eq(title,sem_scope_title(s->out,l->scope))){
                    SemProduct *product=s->out->products+l->scope-1;
                    if(!product->catalog&&detail==SCAT_ALTERNATE)s->out->application_hints++;
                    else if(!product->catalog&&detail!=SCAT_AMBIGUOUS){
                        s->out->winget_matches++;
                        if(detail==SCAT_CODE)s->out->winget_codes++;
                    }
                    product->catalog=(uint8_t)detail;
                }
            }
        }
    }
    free(full);
}
static void shell_folders(SRun *s)
{
    struct Entry { const KNOWNFOLDERID *id; unsigned group; };
    static const struct Entry folder[]={
        {&FOLDERID_Profile,SG_USER},{&FOLDERID_Documents,SG_USER},{&FOLDERID_Pictures,SG_USER},
        {&FOLDERID_Videos,SG_USER},{&FOLDERID_Music,SG_USER},{&FOLDERID_Desktop,SG_USER},
        {&FOLDERID_Downloads,SG_USER},{&FOLDERID_SavedGames,SG_USER},{&FOLDERID_RoamingAppData,SG_APPDATA},
        {&FOLDERID_LocalAppData,SG_APPDATA},{&FOLDERID_LocalAppDataLow,SG_APPDATA},{&FOLDERID_Windows,SG_WINDOWS}
    };
    const wchar_t *user=L"Current user";
    for(unsigned k=0;k<SEM_CAP(folder);k++){
        PWSTR path=NULL;
        if(SUCCEEDED(SHGetKnownFolderPath(folder[k].id,KF_FLAG_DONT_VERIFY,NULL,&path))){
            install_location(s,path,folder[k].group==SG_WINDOWS?L"Windows":user,folder[k].group,SP_NONE,folder[k].id,true,k+1);
            CoTaskMemFree(path);
        }
    }
}
static bool app_alias(const wchar_t *name,const wchar_t *path)
{
    /* Stable alias roots such as a versioned Office or Visual Studio Code.
       This check never creates membership and never reads a registry command. */
    wchar_t normalized[112];size_t n=0;
    for(const wchar_t *p=leaf(path);*p&&n<SEM_CAP(normalized)-1;p++)
        if(*p!=' '&&*p!='-'&&*p!='.')normalized[n++]=*p;
    normalized[n]=0;
    if(n>=4&&StrStrIW(name,normalized))return true;
    return wcslen(leaf(path))>=5&&StrStrIW(name,leaf(path))!=NULL;
}
static void programs(SRun *s,HKEY hive,REGSAM view,const wchar_t *branch,bool gog)
{
    HKEY base;
    if(RegOpenKeyExW(hive,branch,0,KEY_ENUMERATE_SUB_KEYS|view,&base)!=ERROR_SUCCESS)return;
    for(DWORD index=0;index<4096;index++){
        if(!(index%32)&&(!sem_tick(s,SEM_MANIFESTS,index,4096)||!sem_time(s)))break;
        wchar_t key[256];DWORD nk=SEM_CAP(key);
        LSTATUS status=RegEnumKeyExW(base,index,key,&nk,NULL,NULL,NULL,NULL);
        if(status==ERROR_NO_MORE_ITEMS)break;
        if(status!=ERROR_SUCCESS||!_wcsnicmp(key,L"Steam App ",10))continue;
        HKEY h;if(RegOpenKeyExW(base,key,0,KEY_QUERY_VALUE|view,&h)!=ERROR_SUCCESS)continue;
        wchar_t title[112],path[2048];
        if(value(h,gog?L"gameName":L"DisplayName",title,SEM_CAP(title))&&
           value(h,gog?L"path":L"InstallLocation",path,SEM_CAP(path))&&location(path)){
            size_t n=wcslen(path);while(n>3&&path[n-1]=='\\')path[--n]=0;
            unsigned platform=gog?SP_GOG:(StrStrIW(title,L"Rockstar")?SP_ROCKSTAR:SP_NONE);
            wchar_t vendor[190];unsigned link=0;
            if(!gog&&value(h,L"Publisher",vendor,SEM_CAP(vendor)))
                link=sem_public_program(s,key,title,vendor);
            install_location(s,path,title,gog?SG_GAME:SG_APP,platform,NULL,app_alias(title,path),link);
        }
        RegCloseKey(h);
    }
    RegCloseKey(base);
}
void sem_registry(SRun *s)
{
    shell_folders(s);
    static const wchar_t uninstall[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    for(unsigned n=0;n<2;n++){
        REGSAM view=n?KEY_WOW64_32KEY:KEY_WOW64_64KEY;
        programs(s,HKEY_LOCAL_MACHINE,view,uninstall,false);
        programs(s,HKEY_CURRENT_USER,view,uninstall,false);
        programs(s,HKEY_LOCAL_MACHINE,view,L"Software\\GOG.com\\Games",true);
    }
}
