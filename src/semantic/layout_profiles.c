/* Windows-local package and profile binding. No derived name or path is
 * recorded in the catalog, added to model input, or sent to another process. */
#include "layout_profiles.h"
#define R(x) DKL_ROOT_##x
#define G(x) DKL_GATE_##x

/* A user-selected local root has already passed the enumerator's checks.
 * Override strings are compared against that inventory only. Do not resolve
 * variables or relative paths. An unreadable override suppresses the default. */
static wchar_t *home(const wchar_t *base,const wchar_t *variable,const wchar_t *sub)
{
    wchar_t path[2048];
    SetLastError(ERROR_SUCCESS);
    DWORD len=GetEnvironmentVariableW(variable,path,SEM_CAP(path));
    if(!len)return GetLastError()==ERROR_ENVVAR_NOT_FOUND?ds_join(base,sub):NULL;
    if(len<4||len>=SEM_CAP(path)||!wcschr(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz",path[0])||
       path[1]!=':'||path[2]!='\\'||wcspbrk(path+3,L"/:*?<>\"|%")||wcsstr(path+3,L".."))return NULL;
    while(len>3&&path[len-1]=='\\')path[--len]=0;
    if(len<=3)return NULL;
    wchar_t *p=calloc((size_t)len+5,sizeof(wchar_t));
    if(p){wmemcpy(p,L"\\\\?\\",4);wmemcpy(p+4,path,len);}
    SecureZeroMemory(path,sizeof(path));
    return p;
}
void b3_profile_start(SRun *s,const wchar_t *full,bool local)
{
    if(!s->out->layout_index||s->opt.inventory_only||s->opt.metadata_only||
       s->opt.mode==SEM_BASIC||!full||!*full)return;
    if(!s->profiles)s->profiles=calloc(1,sizeof(B3Profiles));
    B3Profiles *p=s->profiles;
    if(!p)return;
    if(!local){
        if(!p->cargo)p->cargo=home(full,L"CARGO_HOME",L".cargo");
        if(!p->gradle)p->gradle=home(full,L"GRADLE_USER_HOME",L".gradle");
        return;
    }
    if(p->local)return;
    p->local=ds_join(full,L"");
    /* Resolve optional APIs from the loaded Windows kernel module. There is
     * no DLL search and absence simply disables this source of hints. */
    HMODULE k=GetModuleHandleW(L"kernel32.dll");
    FARPROC list=k?GetProcAddress(k,"GetPackagesByPackageFamily"):NULL;
    FARPROC family=k?GetProcAddress(k,"PackageFamilyNameFromFullName"):NULL;
    if(list&&family&&sizeof(list)==sizeof(p->list)&&sizeof(family)==sizeof(p->family)){
        memcpy(&p->list,&list,sizeof(list));memcpy(&p->family,&family,sizeof(family));
    }
}
void b3_profile_stop(SRun *s)
{
    B3Profiles *p=s->profiles;if(!p)return;
    wchar_t *items[]={p->local,p->cargo,p->gradle};
    for(unsigned i=0;i<SEM_CAP(items);i++)if(items[i]){
        SecureZeroMemory(items[i],wcslen(items[i])*sizeof(wchar_t));free(items[i]);
    }
    SecureZeroMemory(p,sizeof(*p));free(p);s->profiles=NULL;
}
static bool package_name(const wchar_t *s,size_t n)
{
    if(n<17||n>64||s[n-14]!='_'||s[0]=='.'||s[n-15]=='.')return false;
    for(size_t i=0;i<n;i++){
        wchar_t x=s[i];
        if(i==n-14)continue;
        if((x>='a'&&x<='z')||(x>='A'&&x<='Z')||(x>='0'&&x<='9'))continue;
        if(i<n-14&&(x=='-'||(x=='.'&&s[i+1]!='.')))continue;
        return false;
    }
    return true;
}
static bool registered(B3Profiles *p,const wchar_t *name)
{
    if(!p->list||!p->family)return false;
    for(unsigned j=0;j<p->seen;j++)if(eq(name,p->records[j].name))return p->records[j].live;
    if(p->seen>=SEM_CAP(p->records))return false;
    unsigned j=p->seen++;
    wmemcpy(p->records[j].name,name,wcslen(name)+1);
    /* Accept exactly one current-user registration. More packages than
     * our bound, ambiguous names or stale registration cannot add a gate. */
    WCHAR data[256]={0},back[70]={0};PWSTR found[1]={0};
    UINT32 count=1,n=SEM_CAP(data),capacity=SEM_CAP(back);
    bool ok=p->list(name,&count,found,&n,data)==ERROR_SUCCESS&&count==1&&found[0]==data&&
        n>1&&n<=SEM_CAP(data)&&data[n-1]==0&&wcslen(data)==n-1&&
        p->family(data,&capacity,back)==ERROR_SUCCESS&&capacity>1&&capacity<=SEM_CAP(back)&&
        back[capacity-1]==0&&wcslen(back)==capacity-1&&eq(name,back);
    SecureZeroMemory(data,sizeof(data));SecureZeroMemory(back,sizeof(back));
    p->records[j].live=ok;return ok;
}
static bool package_branch(const wchar_t *tail)
{
    static const wchar_t *const kinds[]={L"LocalCache",L"LocalState",L"RoamingState",L"TempState"};
    bool recognized=false;
    for(unsigned i=0;i<SEM_CAP(kinds);i++){
        size_t n=wcslen(kinds[i]);
        if(!_wcsnicmp(tail,kinds[i],n)&&(!tail[n]||tail[n]=='\\')){recognized=true;break;}
    }
    if(!recognized)return false;
    /* Never resume inheritance on the other side of a profile boundary. */
    static const wchar_t *const stop[]={L"LocalState",L"LocalCache",L"RoamingState",L"TempState",L"Users",
        L"Documents",L"Desktop",L"Downloads",L"Backup",L"Backups",L"Personal",L"Profiles",L"User Data",
        L"UserData",L"Home",L"Saved Games",L"Projects",L"Packages",L"文档",L"桌面",L"下载",L"备份",L"个人",L"用户",L"项目"};
    const wchar_t *next=wcschr(tail,L'\\');
    for(unsigned depth=0;next;depth++){
        if(depth>=32)return false;
        const wchar_t *s=next+1;size_t len=wcscspn(s,L"\\");
        if(!len||len>255||s[len-1]=='.'||s[len-1]==' ')return false;
        for(unsigned i=0;i<SEM_CAP(stop);i++)if(wcslen(stop[i])==len&&!_wcsnicmp(s,stop[i],len))return false;
        next=s[len]?s+len:NULL;
    }
    return true;
}
bool b3_package_request(B3Profiles *p,const wchar_t *full,DklRequest *out)
{
    if(!out)return false;
    *out=(DklRequest){0};
    if(!p||!p->local||!full)return false;
    const wchar_t *rel=sem_layout_relative(p->local,full);
    if(!rel||_wcsnicmp(rel,L"Packages\\",9)||wcspbrk(rel,L":/*?\"<>|"))return false;
    const wchar_t *family=rel+9,*end=wcschr(family,L'\\');
    if(!end||!package_name(family,(size_t)(end-family))||!package_branch(end+1))return false;
    wchar_t name[70]={0};wmemcpy(name,family,(size_t)(end-family));
    if(!registered(p,name))return false;
    DklMask mask={{0,0}};dkl_add(&mask,G(PACKAGE_IDENTITY));
    if(eq(name,L"MSTeams_8wekyb3d8bbwe"))dkl_add(&mask,G(TEAMS_PACKAGE));
    *out=(DklRequest){rel,wcslen(rel),mask,R(LOCAL),DKL_ROOT_BOUND|DKL_AUTHORIZED|DKL_IS_DIR};
    return true;
}
