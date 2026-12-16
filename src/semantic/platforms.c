#define COBJMACROS
#include "private.h"
#include <shlwapi.h>
#include <shlobj.h>
#include <xmllite.h>

/* LaunchExecutable and Executable.Name are only matched against an existing
   immutable inventory. They are neither shell commands nor new scan roots. */
static bool relative_exe(const SRun *s,uint32_t d,const wchar_t *name)
{
    if(!name||!suffix(name,L".exe")||wcspbrk(name,L"*?\"<>|:"))return false;
    while(d!=SEM_NO&&*name){
        size_t n=wcscspn(name,L"/\\");
        if(!n||n>255||name[n-1]=='.'||name[n-1]==' ')return false;
        if(!name[n]){
            uint32_t i=sem_find(s,d,name);
            if(i==SEM_NO)return false;
            const SemFile *r=s->out->rows+i;
            return r->format==SF_PE&&(r->evidence&SE_BINARY_EXE)&&!sem_bad(r);
        }
        wchar_t leafname[256];memcpy(leafname,name,n*sizeof(wchar_t));leafname[n]=0;
        d=sem_child(s,d,leafname);name+=n+1;
    }
    return false;
}
static bool read_attr(IXmlReader *xml,const wchar_t *name,wchar_t *dest,size_t cap)
{
    if(IXmlReader_MoveToAttributeByName(xml,name,NULL)!=S_OK)return false;
    const wchar_t *v=NULL;UINT len=0;
    bool ok=IXmlReader_GetValue(xml,&v,&len)==S_OK&&v&&len&&len<cap;
    if(ok){memcpy(dest,v,len*sizeof(wchar_t));dest[len]=0;}
    return IXmlReader_MoveToElement(xml)==S_OK&&ok;
}
static void game_config(SRun *s,uint32_t i)
{
    uint32_t d=sd(s,i);
    /* MicrosoftGame.config is part of the GDK. Its presence in a Steam
       distribution is not evidence of a second installed copy. */
    for(uint32_t at=d;at!=SEM_NO;at=sem_parent(s,at)){
        const SemLocation *l=&s->out->dirs[at].loc;
        if(l->scope&&l->trust==ST_CHECKED&&l->platform!=SP_NONE&&l->platform!=SP_XBOX)return;
    }
    size_t n=0;char *p=sem_metadata(s,i,262144,&n);if(!p)return;
    HMODULE mod=LoadLibraryExW(L"xmllite.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    IStream *input=NULL;IXmlReader *xml=NULL;
    typedef HRESULT (WINAPI *XmlReaderFactory)(REFIID,void **,IMalloc *);
    XmlReaderFactory factory=NULL;
    const IID iid={0x7279fc81,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0x0d,0x90,0x30}};
    if(!mod)goto end;
    FARPROC api=GetProcAddress(mod,"CreateXmlReader");
    memcpy(&factory,&api,sizeof(factory));
    if(!factory||FAILED(factory(&iid,(void **)&xml,NULL)))goto end;
    input=SHCreateMemStream((const BYTE *)p,(UINT)n);
    if(!input||FAILED(IXmlReader_SetProperty(xml,XmlReaderProperty_DtdProcessing,DtdProcessing_Prohibit))||
       FAILED(IXmlReader_SetProperty(xml,XmlReaderProperty_MaxElementDepth,24))||
       FAILED(IXmlReader_SetInput(xml,(IUnknown *)input)))goto end;
    XmlNodeType type;HRESULT hr;
    wchar_t title[112]={0},name[112]={0},exe[520];
    bool game=false,launch=false,executables=false;
    unsigned nodes=0;
    while((hr=IXmlReader_Read(xml,&type))==S_OK){
        if(++nodes>4096)goto end;
        if(type!=XmlNodeType_Element)continue;
        UINT level=0,len=0;const wchar_t *key=NULL;
        if(IXmlReader_GetDepth(xml,&level)!=S_OK||IXmlReader_GetLocalName(xml,&key,&len)!=S_OK||!key)goto end;
        if(level==0){
            if(game||wcscmp(key,L"Game"))goto end;
            game=true;continue;
        }
        if(level==1){
            executables=wcscmp(key,L"ExecutableList")==0;
            if(!wcscmp(key,L"Identity")){
                if(*name||!read_attr(xml,L"Name",name,SEM_CAP(name)))goto end;
            }else if(!wcscmp(key,L"ShellVisuals")){
                if(*title)goto end;
                read_attr(xml,L"DefaultDisplayName",title,SEM_CAP(title));
            }
        }else if(level==2&&executables&&!wcscmp(key,L"Executable")){
            if(read_attr(xml,L"Name",exe,SEM_CAP(exe))&&relative_exe(s,d,exe))launch=true;
        }
    }
    if(hr==S_FALSE&&game&&launch&&sem_clean_title(name)){
        const wchar_t *label=sem_clean_title(title)&&!StrStrIW(title,L"ms-resource:")?title:name;
        /* MicrosoftGame.config can also describe a GDK application. Preserve
           the platform separately when no game-specific path is present. */
        bool xbox=StrStrIW(sf(s,i)->path,L"\\XboxGames\\")!=NULL;
        sem_attach(s,d,label,xbox?SG_GAME:SG_PLATFORM,xbox?SP_XBOX:SP_OTHER,SB_XBOX,xbox?ST_CHECKED:ST_LIKELY,SD_INSTALL|(xbox?SD_GAME:0));
    }
end:
    if(xml)IXmlReader_Release(xml);
    if(input)IStream_Release(input);
    if(mod)FreeLibrary(mod);
    SecureZeroMemory(p,n);free(p);
}
static bool item_text(sqlite3_stmt *stmt,wchar_t *dest,size_t cap)
{
    if(sqlite3_column_type(stmt,1)!=SQLITE_TEXT)return false;
    const char *v=(const char *)sqlite3_column_text(stmt,1);
    if(!v||!*v||(size_t)sqlite3_column_bytes(stmt,1)!=strlen(v))return false;
    return MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,v,-1,dest,(int)cap)>1;
}
static void item(SRun *s,const char *p,size_t n,bool system)
{
    if(n>262144||!p)return;
    if(n>=3&&!memcmp(p,"\xef\xbb\xbf",3)){p+=3;n-=3;}
    if(!n||memchr(p,0,n))return;
    sqlite3_stmt *stmt=NULL;
    if(sqlite3_prepare_v2(s->json,"SELECT key,value,type FROM json_each(?1) WHERE key IN "
        "('InstallLocation','DisplayName','LaunchExecutable','bIsIncompleteInstall','AppName','bIsApplication')",
        -1,&stmt,NULL)!=SQLITE_OK)return;
    wchar_t folder[1024]={0},title[112]={0},exe[520]={0},id[112]={0};
    unsigned seen=0;int rc;
    if(sqlite3_bind_text(stmt,1,p,(int)n,SQLITE_STATIC)!=SQLITE_OK)goto end;
    while((rc=sqlite3_step(stmt))==SQLITE_ROW){
        const char *k=(const char *)sqlite3_column_text(stmt,0);
        const char *t=(const char *)sqlite3_column_text(stmt,2);
        if(!k||!t)goto end;
        unsigned bit;
        if(!strcmp(k,"DisplayName")){bit=1;if(!item_text(stmt,title,SEM_CAP(title)))goto end;}
        else if(!strcmp(k,"InstallLocation")){bit=2;if(!item_text(stmt,folder,SEM_CAP(folder)))goto end;}
        else if(!strcmp(k,"LaunchExecutable")){bit=4;if(!item_text(stmt,exe,SEM_CAP(exe)))goto end;}
        else if(!strcmp(k,"bIsIncompleteInstall")){bit=8;if(strcmp(t,"false"))goto end;}
        else if(!strcmp(k,"AppName")){bit=16;if(!item_text(stmt,id,SEM_CAP(id)))goto end;}
        else{bit=32;if(strcmp(t,"true"))goto end;}
        if(seen&bit)goto end;
        seen|=bit;
    }
    if(rc!=SQLITE_DONE||(seen&31)!=31||!sem_clean_title(title)||!sem_clean_title(id))goto end;
    for(wchar_t *a=folder;*a;a++)if(*a=='/')*a='\\';
    if(wcslen(folder)<8||folder[1]!=':'||folder[2]!='\\'||wcspbrk(folder+2,L"*?<>|\":")||
       wcsstr(folder,L"\\.")||wcsstr(folder,L"\\\\"))goto end;
    wchar_t *abs=NULL;
    if(ds_path(folder,&abs))goto end;
    for(size_t k=0;k<s->origins;k++){
        uint32_t d=sem_locate(s,s->roots[k],abs);
        if(d==SEM_NO||!eq(abs,s->a->dirs[d].directory.path)||!relative_exe(s,d,exe))continue;
        bool unreal=sem_child(s,d,L"Engine")!=SEM_NO&&
            !StrStrIW(title,L"Unreal Engine")&&!StrStrIW(title,L"Editor")&&StrStrIW(exe,L"Shipping.exe");
        /* Epic also distributes applications. A retail game layout adds a
           category suggestion, never an assertion that every .item is a game. */
        sem_attach(s,d,title,SG_PLATFORM,SP_EPIC,SB_EPIC,system?ST_CHECKED:ST_LIKELY,SD_INSTALL|(unreal?SD_GAME:0));
    }
    free(abs);
end:
    sqlite3_finalize(stmt);
}
static void epic(SRun *s)
{
    PWSTR base=NULL;
    if(FAILED(SHGetKnownFolderPath(&FOLDERID_ProgramData,KF_FLAG_DONT_VERIFY,NULL,&base)))return;
    wchar_t *full=NULL;wchar_t *path=ds_join(base,L"Epic\\EpicGamesLauncher\\Data\\Manifests");
    CoTaskMemFree(base);
    if(!path||path[1]!=':'||ds_path(path,&full)){free(path);return;}
    free(path);
    DsGuard parent;
    if(ds_guard_open_share(full,FILE_READ_ATTRIBUTES,true,FILE_SHARE_READ,true,&parent)){free(full);return;}
    wchar_t *pattern=ds_join(full,L"*.item");WIN32_FIND_DATAW info={0};
    HANDLE search=pattern?FindFirstFileW(pattern,&info):INVALID_HANDLE_VALUE;free(pattern);
    if(search!=INVALID_HANDLE_VALUE){
        unsigned count=0;
        do{
            if(!sem_time(s)||!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1))break;
            if(++count>512){s->out->limited=true;break;}
            if((info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||ds_policy(info.dwFileAttributes)!=DSVM_IO||
                info.nFileSizeHigh||info.nFileSizeLow>262144||!suffix(info.cFileName,L".item"))continue;
            wchar_t file[4096];if(swprintf(file,SEM_CAP(file),L"%ls\\%ls",full,info.cFileName)<0)continue;
            size_t n=0;char *p=sem_read_fixed_meta(s,file,262144,&n);
            if(p){item(s,p,n,true);SecureZeroMemory(p,n);free(p);}
        }while(FindNextFileW(search,&info));
        FindClose(search);
    }
    ds_guard_close(&parent);free(full);
}
void sem_platforms(SRun *s)
{
    if(!sem_time(s)||s->opt.metadata_only)return;
    if(!s->opt.inventory_only)epic(s);
    unsigned parsed=0;
    for(uint32_t d=0;d<s->out->dir_count;d++){
        if(!(d%512)&&(!sem_tick(s,SEM_HEADERS,s->out->count,s->out->count+1)||!sem_time(s)))break;
        uint32_t id=sem_find(s,d,L"MicrosoftGame.config");
        if(id!=SEM_NO&&parsed++<512)game_config(s,id);
        if(!suffix(s->a->dirs[d].directory.path,L"\\Epic\\EpicGamesLauncher\\Data\\Manifests"))continue;
        for(uint32_t k=s->offset[d];k<s->offset[d+1]&&parsed<512;k++){
            uint32_t i=s->order[k];if(!eq(sf(s,i)->extension,L"item"))continue;
            size_t n=0;char *p=sem_metadata(s,i,262144,&n);parsed++;
            if(p){item(s,p,n,false);SecureZeroMemory(p,n);free(p);}
        }
    }
}
