#include "private.h"
#include <shlwapi.h>
/* The only out-of-tree disk lookups are catalogues in a known location
   or a selected Steam root's own steamapps parent. No general search. */
bool sem_meta_begin(SRun *s,const wchar_t *path,DsGuard *g,uint64_t *size)
{
    if(!s->kb||s->opt.metadata_only||!sem_time(s))return false;
    if(s->out->probes>=s->opt.max_probes){s->out->limited=true;return false;}
    s->out->probes++;s->out->scope_lookups++;
    if(ds_guard_open_share(path,GENERIC_READ,false,FILE_SHARE_READ,true,g))return false;
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(g->h,&info)||info.nNumberOfLinks!=1||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_ENCRYPTED|FILE_ATTRIBUTE_DIRECTORY))||
       ds_policy(info.dwFileAttributes)!=DSVM_IO){
        ds_guard_close(g);return false;
    }
    *size=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
    return true;
}
static bool take(SRun *s,HANDLE h,uint64_t size,uint64_t pos,BYTE *buf,DWORD len)
{
    if(!sem_time(s)||!len||pos>INT64_MAX||pos>size||len>size-pos)return false;
    if(len>s->opt.max_read_bytes-s->out->bytes_read){s->out->limited=true;return false;}
    LARGE_INTEGER at;at.QuadPart=(LONGLONG)pos;DWORD got=0;
    if(!SetFilePointerEx(h,at,NULL,FILE_BEGIN)||!ReadFile(h,buf,len,&got,NULL)||got!=len)return false;
    s->out->bytes_read+=len;return true;
}
char *sem_read_fixed_meta(SRun *s,const wchar_t *path,DWORD cap,size_t *len)
{
    DsGuard guard;uint64_t size;
    *len=0;if(!sem_meta_begin(s,path,&guard,&size))return NULL;
    char *out=NULL;
    if(size>0&&size<=cap&&size<=SEM_META_MAX){
        out=malloc((size_t)size+1);
        if(out){
            if(!take(s,guard.h,size,0,(BYTE *)out,(DWORD)size)||memchr(out,0,(size_t)size)){
                free(out);out=NULL;
            }else{out[size]=0;*len=(size_t)size;}
        }
    }
    ds_guard_close(&guard);return out;
}
static bool valid_disk_path(const wchar_t *p)
{
    return p&&*p&&p[1]==':'&&(p[2]=='/'||p[2]=='\\')&&!wcspbrk(p+2,L"*?<>|\":")&&
         !wcsstr(p,L"..")&&!wcsstr(p,L"/./")&&!wcsstr(p,L"\\.\\");
}
static void attach_record(SRun *s,uint32_t d,const wchar_t *name,const wchar_t *title,bool installed)
{
    SemDir *dir=s->out->dirs+d;
    uint32_t app=sem_product(s,name,SE_STEAM);
    if(!app)return;
    SemProduct *p=s->out->products+app-1;
    if(sem_clean_title(title)&&!p->ambiguous){
        if(*p->title&&!eq(p->title,title)){p->title[0]=0;p->ambiguous=true;}
        else memcpy(p->title,title,(wcslen(title)+1)*sizeof(wchar_t));
    }
    if(dir->context&&dir->context!=app){dir->context=0;dir->flags|=SE_OWNER_CLASH;return;}
    if(dir->flags&SE_OWNER_CLASH)return;
    dir->context=app;dir->flags|=SE_STEAM;
    if(installed)dir->loc.attributes|=SD_STEAM_LIVE;
}
static void manifests(SRun *s,const wchar_t *base)
{
    DsGuard parent;
    if(ds_guard_open_share(base,FILE_READ_ATTRIBUTES,true,FILE_SHARE_READ,true,&parent))return;
    wchar_t *pattern=ds_join(base,L"appmanifest_*.acf");
    WIN32_FIND_DATAW item;
    HANDLE list=pattern?FindFirstFileW(pattern,&item):INVALID_HANDLE_VALUE;
    free(pattern);
    if(list!=INVALID_HANDLE_VALUE){
        unsigned seen=0;
        do{
            if(!sem_time(s)||!sem_tick(s,SEM_MANIFESTS,seen,512))break;
            if(++seen>512){s->out->limited=true;break;}
            const wchar_t *file=item.cFileName;
            if(_wcsnicmp(file,L"appmanifest_",12)||wcslen(file)<17||
               wcslen(file)>26||!suffix(file,L".acf")||file[12]=='0'||
               wcsspn(file+12,L"0123456789")+16!=wcslen(file)||
               item.nFileSizeHigh||item.nFileSizeLow>131072||
               ds_policy(item.dwFileAttributes)!=DSVM_IO||item.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)continue;
            wchar_t path[4096];
            if(swprintf(path,SEM_CAP(path),L"%ls\\%ls",base,file)<0)continue;
            size_t length;char *buf=sem_read_fixed_meta(s,path,131072,&length);
            if(!buf)continue;
            char id[16]={0},folder[512]={0};wchar_t title[112]={0};
            bool installed=false,ok=sem_steam_fields(buf,id,folder,title,&installed);
            uint64_t versions=installed&&ok?sem_installed_releases(s,buf,id):0;
            SecureZeroMemory(buf,length);free(buf);
            if(!ok||!*id||*id=='0'||strlen(id)>10||strspn(id,"0123456789")!=strlen(id)||
               strtoull(id,NULL,10)>UINT32_MAX)continue;
            wchar_t root[256],wid[16],expected[48],label[48];
            if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,folder,-1,root,SEM_CAP(root))||
               !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,id,-1,wid,SEM_CAP(wid))||
               !*root||wcspbrk(root,L".") == root||wcspbrk(root,L"\\/:*?<>|\""))continue;
            swprintf(expected,SEM_CAP(expected),L"appmanifest_%ls.acf",wid);
            if(!eq(expected,file))continue;
            swprintf(label,SEM_CAP(label),L"Steam #%ls",wid);
            if(swprintf(path,SEM_CAP(path),L"%ls\\common\\%ls",base,root)<0)continue;
            for(size_t k=0;k<s->origins;k++){
                uint32_t d=sem_locate(s,s->roots[k],path);
                if(d!=SEM_NO){
                    attach_record(s,d,label,title,installed);
                    if(eq(s->a->dirs[d].directory.path,path))s->out->dirs[d].distributions=versions;
                }
            }
        }while(FindNextFileW(list,&item));
        FindClose(list);
    }
    ds_guard_close(&parent);
}
/* appinfo v41. Read only entry sizes and matching public common.type data.
   Skip the private part of each header by seeking directly from +8 to +68.
   Unsupported versions degrade to platform-only location. */
typedef struct {uint32_t app,common,type,name;} VKeys;
static bool type_table(SRun *s,HANDLE h,uint64_t n,uint64_t at,VKeys *keys)
{
    if(at>n||n-at<16)return false;
    DWORD bytes=(DWORD)(n-at<65536?n-at:65536);BYTE *b=malloc(bytes);
    if(!b)return false;
    memset(keys,255,sizeof(*keys));
    if(take(s,h,n,at,b,bytes)){
        DWORD pos=4,entries=le32(b);
        for(uint32_t k=0;k<entries&&pos<bytes;k++){
            char *str=(char *)b+pos;
            const char *end=memchr(str,0,bytes-pos);
            if(!end)break;
            if(!strcmp(str,"appinfo"))keys->app=k;
            if(!strcmp(str,"common"))keys->common=k;
            if(!strcmp(str,"type"))keys->type=k;
            if(!strcmp(str,"name"))keys->name=k;
            pos+=(DWORD)(end-str)+1;
        }
    }
    SecureZeroMemory(b,bytes);free(b);
    return keys->app!=SEM_NO&&keys->common!=SEM_NO&&keys->type!=SEM_NO&&keys->name!=SEM_NO;
}
unsigned sem_store_code(const char *value)
{
    static const struct {const char *word;unsigned code;} names[]={
        {"Game",SPK_GAME},{"Application",SPK_APP},{"Software",SPK_APP},
        {"Tool",SPK_TOOL},{"Demo",SPK_DEMO},{"Playtest",SPK_DEMO},{"DLC",SPK_DLC},
        {"SharedDepots",SPK_SHARED},{"SharedDepot",SPK_SHARED},{"Redistributable",SPK_SHARED},
        {"Launcher",SPK_LAUNCHER},{"Music",SPK_ADDON},{"Config",SPK_ADDON},{"Bundle",SPK_BUNDLE}
    };
    if(value)for(size_t j=0;j<SEM_CAP(names);j++)if(!_stricmp(value,names[j].word))return names[j].code;
    return SPK_NONE;
}
static unsigned read_type(const BYTE *b,size_t n,const VKeys *keys,const wchar_t *title)
{
    unsigned depth=0,common=0,kind=0;bool matches=false;
    for(size_t at=0;at<n;){
        BYTE code=b[at++];
        if(code==8){
            if(!depth||depth==common)break;
            depth--;continue;
        }
        if(n-at<4)return 0;
        uint32_t key=le32(b+at);at+=4;
        if(code==0){
            if(!depth&&key!=keys->app)return 0;
            if(depth==1&&key==keys->common)common=2;
            if(++depth>12)return 0;
        }else if(code==1){
            const char *value=(const char *)b+at;
            const char *end=memchr(value,0,n-at);if(!end)break;
            if(common&&depth==common&&key==keys->type){
                if(kind)return 0;
                kind=sem_store_code(value);
            }
            if(common&&depth==common&&key==keys->name){
                wchar_t name[112];
                matches=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value,-1,name,112)>0&&eq(name,title);
            }
            if(kind&&matches)return kind;
            at+=(size_t)(end-value)+1;
        }else if(code==2||code==3||code==6)at+=4;
        else if(code==7||code==10)at+=8;
        else break;
    }
    return 0;
}
static void steam_types(SRun *s)
{
    size_t count=0;
    for(size_t k=0;k<s->out->product_count;k++)if(s->out->products[k].source==SE_STEAM)count++;
    if(!count||!sem_time(s))return;
    wchar_t folder[2048],file[2140];DWORD bytes=sizeof(folder);
    if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamPath",RRF_RT_REG_SZ,NULL,folder,&bytes)||
       !valid_disk_path(folder)||swprintf(file,SEM_CAP(file),L"%ls\\appcache\\appinfo.vdf",folder)<0)return;
    wchar_t *full=NULL;
    if(ds_path(file,&full))return;
    DsGuard g;uint64_t size;
    bool ok=sem_meta_begin(s,full,&g,&size);free(full);
    if(!ok)return;
    BYTE b[2048];
    if(take(s,g.h,size,0,b,16)&&le32(b)==0x07564429&&le32(b+4)==1){
        uint64_t table=le64(b+8),at=16;
        VKeys keys;
        if(table>16&&type_table(s,g.h,size,table,&keys))for(unsigned k=0;k<16384&&count;k++){
            if(!(k%128)&&!sem_tick(s,SEM_MANIFESTS,k,16384))break;
            if(at>table||table-at<8||!take(s,g.h,size,at,b,8))break;
            uint32_t id=le32(b),len=le32(b+4);
            if(!id||len<60||len>table-at-8)break;
            wchar_t label[48];swprintf(label,48,L"Steam #%u",id);
            for(size_t j=0;j<s->out->product_count;j++){
                SemProduct *p=&s->out->products[j];
                if(p->source!=SE_STEAM||!eq(p->label,label)||p->ambiguous||!*p->title)continue;
                DWORD want=len-60>sizeof(b)?sizeof(b):len-60;
                if(take(s,g.h,size,at+68,b,want)){
                    p->store_kind=(BYTE)read_type(b,want,&keys,p->title);
                    unsigned kind=p->store_kind;
                    if(kind){
                        p->platform_type=kind==SPK_GAME?SG_GAME:
                            (kind==SPK_APP||kind==SPK_TOOL||kind==SPK_LAUNCHER)?SG_APP:SG_PLATFORM;
                        count--;
                    }
                }
                break;
            }
            at+=8ull+len;
        }
    }
    SecureZeroMemory(b,sizeof(b));ds_guard_close(&g);
}
void sem_external_steam(SRun *s)
{
    wchar_t previous[4096]={0};
    for(size_t k=0;k<s->origins&&sem_time(s);k++){
        const wchar_t *start=s->a->dirs[s->roots[k]].directory.path;
        const wchar_t *common=StrStrIW(start,L"\\steamapps\\common");
        if(!common||(common[17]&&common[17]!=L'\\'))continue;
        size_t length=(size_t)(common-start)+10;
        if(length>=SEM_CAP(previous)||length<17)continue;
        wchar_t base[4096];
        memcpy(base,start,length*sizeof(wchar_t));base[length]=0;
        if(eq(base,previous))continue;
        memcpy(previous,base,(length+1)*sizeof(wchar_t));manifests(s,base);
    }
    steam_types(s);
    bool needed=false;
    for(size_t d=0;d<s->out->dir_count;d++)if(s->out->dirs[d].distributions||
        (s->out->layout_index&&(s->out->dirs[d].loc.attributes&SD_STEAM_LIVE))){needed=true;break;}
    if(!needed)return;
    char *list=NULL;
    wchar_t folder[2048],file[2140];DWORD bytes=sizeof(folder);size_t length=0;
    if(!RegGetValueW(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamPath",RRF_RT_REG_SZ,NULL,folder,&bytes)&&
       valid_disk_path(folder)&&swprintf(file,SEM_CAP(file),L"%ls\\steamapps\\libraryfolders.vdf",folder)>0){
        wchar_t *full=NULL;
        if(!ds_path(file,&full)){list=sem_read_fixed_meta(s,full,1048576,&length);free(full);}
    }
    for(size_t d=0;d<s->out->dir_count;d++){
        SemDir *dir=s->out->dirs+d;
        if(!dir->distributions&&(!s->out->layout_index||!(dir->loc.attributes&SD_STEAM_LIVE)))continue;
        if(!list||!dir->context||!(dir->flags&SE_STEAM)||dir->flags&SE_OWNER_CLASH||
           !sem_library_member(list,s->a->dirs[d].directory.path,s->out->products[dir->context-1].label))
            dir->distributions=0;
        else dir->library_checked=true;
    }
    if(list){SecureZeroMemory(list,length);free(list);}
}
