#include "private.h"
#include <wctype.h>

bool cu_sensitive(const wchar_t *name)
{
    static const wchar_t *const words[] = {
        L"WinSxS", L"System32", L"SysWOW64", L"System Volume Information", L"$Recycle.Bin",
        L"Cookies", L"Login Data", L"Web Data", L"Sessions", L"Session Storage", L"Bookmarks",
        L"Extensions", L"Extension State", L"Local Extension Settings", L"Sync Extension Settings",
        L"Preferences", L"Secure Preferences", L"Local State", L"Credentials", L"Vault",
        L"Network", L"Autofill", L"Passwords", L"History", L"places.sqlite", L"key4.db",
        L"logins.json",L"cookies.sqlite",L"sessionstore",L"formhistory.sqlite",L"bookmarks",
        L"prefs.js", L"user.js", L"extensions.json", L"permissions.sqlite", L"cert9.db", L"favicons.sqlite",
        L"autofill-profiles", L"sessionstore-backups", L"saved-telemetry-pings", L"Current Session", L"Current Tabs",
        L"Last Session", L"Last Tabs", L"IndexedDB", L"Local Storage", L"Sync Data", L"Service Worker",
        L"Documents", L"Desktop", L"Pictures", L"Videos", L"Music", L"Downloads", L"OneDrive", L"Dropbox", L"iCloudDrive", L"Saved Games",
        L"User Data", L"WeChat Files", L"FileStorage", L"userdata", L"config", L"chat", L"save", L"saves"
    };
    for(size_t i=0;i<ARRAYSIZE(words);i++){
        size_t n=wcslen(words[i]);
        if(!_wcsnicmp(name,words[i],n) && (!name[n] || wcschr(L".- ",name[n])))return true;
    }
    static const wchar_t *const protected_ext[]={L".doc",L".docx",L".xlsx",L".xls",L".pptx",L".pdf",L".pem",L".pfx",L".key",L".kdbx",L".pst",L".ost",L".wallet"};
    const wchar_t *ext=wcsrchr(name,L'.');
    if(ext)for(size_t i=0;i<ARRAYSIZE(protected_ext);i++)if(!_wcsicmp(ext,protected_ext[i]))return true;
    return false;
}
bool cu_safe_relative(const wchar_t *s)
{
    if(!s || !*s || wcslen(s)>32000 || wcspbrk(s,L":/*?<>|\"~%"))return false;
    for(const wchar_t *p=s;*p;){
        size_t n=wcscspn(p,L"\\");
        if(!n || n>255 || p[n-1]==L'.' || p[n-1]==L' ' || (p[n] && !p[n+1]))return false;
        wchar_t part[256];wmemcpy(part,p,n);part[n]=0;
        if(cu_sensitive(part))return false;
        for(size_t i=0;i<n;i++)if(part[i]<32)return false;
        wchar_t *dot=wcschr(part,L'.');if(dot)*dot=0;
        if(!_wcsicmp(part,L"CON")||!_wcsicmp(part,L"NUL")||!_wcsicmp(part,L"AUX")||!_wcsicmp(part,L"PRN")||
           ((wcslen(part)==4)&&(!_wcsnicmp(part,L"COM",3)||!_wcsnicmp(part,L"LPT",3))))return false;
        p+=n+(p[n]!=0);
    }
    return true;
}
const wchar_t *cu_category_name(unsigned cat)
{
    switch(cat){case CU_SYSTEM:return L"system";case CU_APPLICATIONS:return L"applications";
    default:return L"unknown";}
}
const wchar_t *cu_status_name(CuStatus s)
{
    static const wchar_t *const names[]={L"Found",L"NotFound",L"Empty",L"AppRunning",L"InUse",L"AccessDenied",
        L"PartiallyScanned",L"Unsupported",L"Unknown",L"Error"};
    return (unsigned)s<ARRAYSIZE(names)?names[s]:L"Error";
}
static DWORD parse(CuTask *t,wchar_t *line)
{
    /* id|enabled|category|name|target|pattern|excluded subtree|risk|description */
    wchar_t *v[9]={line};
    for(size_t i=1;i<ARRAYSIZE(v);i++){
        wchar_t *bar=wcschr(v[i-1],L'|');if(!bar)return ERROR_BAD_FORMAT;
        *bar=0;v[i]=bar+1;
    }
    if(wcschr(v[8],L'|') || wcsncmp(v[0],L"custom.",7) || !v[0][7] ||
       wcsspn(v[0],L"abcdefghijklmnopqrstuvwxyz0123456789.-")!=wcslen(v[0]) ||
       (wcscmp(v[1],L"0") && wcscmp(v[1],L"1")) || !*v[3] || !*v[4] || !*v[5] ||
       wcspbrk(v[5],L"\\/:<>\"|;") || (*v[6] && !cu_safe_relative(v[6])) ||
       wcslen(v[7])!=2 || v[7][0]!=L'R' || v[7][1]<L'1' || v[7][1]>L'4' || !*v[8])return ERROR_BAD_FORMAT;
    unsigned cat=0;
    for(unsigned c=1;c<=CU_APPLICATIONS;c*=2)if(!wcscmp(cu_category_name(c),v[2]))cat=c;
    if(!cat)return ERROR_INVALID_DATA;
    for(size_t i=0;i<t->custom_count;i++)if(!wcscmp(t->custom[i].id,v[0]))return ERROR_DUP_NAME;
    CuRule *r=ds_grow(t->custom,t->custom_count,&t->custom_cap,sizeof(*r));if(!r)return ERROR_OUTOFMEMORY;
    t->custom=r;
    unsigned risk=(unsigned)(v[7][1]-L'0');
    /* Custom rules can describe only cache files in the restricted roots. */
    if(risk!=4 && (_wcsicmp(v[5],L"*.cache") || cat!=CU_APPLICATIONS))return ERROR_INVALID_DATA;
    r[t->custom_count++]=(CuRule){v[0],v[3],v[3],L"User-defined cache pattern",L"用户定义的缓存模式",
        v[8],v[8],v[4],v[5],v[6],L"",2,cat,risk,CUSTOM,USER_CACHE,CU_USER_RULE,*v[1]==L'1'};
    return ERROR_SUCCESS;
}
DWORD cu_load(CuTask *t,const wchar_t *path,size_t *bad)
{
    if(!path)return 0;
    const wchar_t *ext=wcsrchr(path,L'.');
    if(!ext || _wcsicmp(ext,L".rules"))return ERROR_INVALID_NAME;
    wchar_t *full=NULL;DWORD e=ds_path(path,&full);if(e)return e;
    DsGuard g;e=ds_guard_open(full,GENERIC_READ,false,&g);free(full);if(e)return e;
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(g.h,&info) || info.nNumberOfLinks!=1){ds_guard_close(&g);return ERROR_ACCESS_DISABLED_BY_POLICY;}
    LARGE_INTEGER len;char *bytes=NULL;
    if(!GetFileSizeEx(g.h,&len))e=GetLastError();
    else if(len.QuadPart<=0 || len.QuadPart>1024*1024)e=ERROR_BAD_LENGTH;
    else if(!(bytes=malloc((size_t)len.QuadPart)))e=ERROR_OUTOFMEMORY;
    else{
        DWORD n=0;
        if(!ReadFile(g.h,bytes,len.LowPart,&n,NULL) || n!=len.LowPart)e=ERROR_READ_FAULT;
        else if(memchr(bytes,0,n))e=ERROR_BAD_FORMAT;
        else{
            int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,(int)n,NULL,0);
            if(!count)e=ERROR_NO_UNICODE_TRANSLATION;
            else if(!(t->config=calloc((size_t)count+1,sizeof(wchar_t))))e=ERROR_OUTOFMEMORY;
            else if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,(int)n,t->config,count))e=GetLastError();
        }
    }
    free(bytes);ds_guard_close(&g);if(e)return e;
    wchar_t *next=t->config+(*t->config==0xfeff);
    for(size_t number=1;next && *next;number++){
        wchar_t *s=next;next=wcschr(s,L'\n');if(next)*next++=0;
        size_t n=wcslen(s);if(n && s[n-1]==L'\r')s[n-1]=0;
        if(!*s || *s==L'#')continue;
        for(const wchar_t *p=s;*p;p++)if(*p<32){*bad=number;return ERROR_BAD_FORMAT;}
        e=parse(t,s);if(e){*bad=number;return e;}
    }
    return 0;
}
