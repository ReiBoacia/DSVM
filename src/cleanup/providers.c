#include "private.h"
#include <shlobj.h>
#include <tlhelp32.h>

static wchar_t *known(REFKNOWNFOLDERID folder)
{
    PWSTR path=NULL;wchar_t *copy=NULL;
    if(SUCCEEDED(SHGetKnownFolderPath(folder,KF_FLAG_DONT_VERIFY,NULL,&path)))copy=_wcsdup(path);
    CoTaskMemFree(path);return copy;
}
static void trim_root(wchar_t *path)
{
    if(!path)return;
    size_t n=wcslen(path);
    while(n>3 && path[n-1]==L'\\')path[--n]=0;
}
DWORD cu_roots(CuTask *t)
{
    wchar_t *buf=calloc(32768,sizeof(*buf));if(!buf)return ERROR_OUTOFMEMORY;
    typedef DWORD (WINAPI *TempFn)(DWORD,LPWSTR);
    HMODULE kernel=GetModuleHandleW(L"kernel32.dll");
    FARPROC raw=kernel?GetProcAddress(kernel,"GetTempPath2W"):NULL;
    TempFn temp=NULL;memcpy(&temp,&raw,sizeof(temp));
    DWORD n=temp?temp(32768,buf):GetTempPathW(32768,buf);
    if(n && n<32768)t->roots[USER_TEMP]=_wcsdup(buf);
    n=GetWindowsDirectoryW(buf,32768);if(n && n<32768)t->roots[WINDOWS_DIR]=_wcsdup(buf);
    free(buf);
    t->roots[LOCAL_DATA]=known(&FOLDERID_LocalAppData);
    for(size_t i=0;i<ARRAYSIZE(t->roots);i++)trim_root(t->roots[i]);
    return 0;
}
static const wchar_t *const exe_names[]={L"msedge.exe",L"chrome.exe",L"firefox.exe",L"explorer.exe"};
void cu_processes(CuTask *t)
{
    for(size_t i=0;i<ARRAYSIZE(exe_names);i++)t->apps[i]=CU_UNCERTAIN;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return;
    bool seen[4]={false};PROCESSENTRY32W pe={0};pe.dwSize=sizeof(pe);
    BOOL ok=Process32FirstW(snap,&pe);
    while(ok){
        for(size_t i=0;i<ARRAYSIZE(seen);i++)if(!_wcsicmp(pe.szExeFile,exe_names[i]))seen[i]=true;
        ok=Process32NextW(snap,&pe);
    }
    DWORD err=GetLastError();CloseHandle(snap);
    for(size_t i=0;i<ARRAYSIZE(seen);i++)
        t->apps[i]=seen[i]?CU_YES:err==ERROR_NO_MORE_FILES?CU_NO:CU_UNCERTAIN;
}
CuObservation cu_app(CuTask *t,const CuRule *r)
{
    for(size_t i=0;i<ARRAYSIZE(exe_names);i++)if(!_wcsicmp(r->process,exe_names[i]))return t->apps[i];
    return CU_UNCERTAIN;
}
static bool prefix(const wchar_t *path,const wchar_t *base,const wchar_t **suffix)
{
    if(!base || !*base)return false;
    size_t n=wcslen(base);
    if(_wcsnicmp(path,base,n) || path[n]!=L'\\')return false;
    *suffix=path+n+1;return true;
}
DWORD cu_custom_path(const CuTask *t,const CuRule *r,wchar_t **out)
{
    *out=NULL;const wchar_t *rel=NULL,*base=NULL;
    bool local=prefix(r->target,L"%LOCALAPPDATA%",&rel)||prefix(r->target,t->roots[LOCAL_DATA],&rel);
    if(local)base=t->roots[LOCAL_DATA];
    else if(prefix(r->target,L"%TEMP%",&rel)||prefix(r->target,L"%TMP%",&rel)||prefix(r->target,t->roots[USER_TEMP],&rel))
        base=t->roots[USER_TEMP];
    if(!base || !rel || !cu_safe_relative(rel))return ERROR_INVALID_NAME;
    if(!local){
        const wchar_t *end=wcsrchr(rel,L'\\');
        if(!end || _wcsicmp(end+1,L"Cache"))return ERROR_ACCESS_DISABLED_BY_POLICY;
        const wchar_t *leaf=wcsrchr(base,L'\\');
        if(!leaf || (_wcsicmp(leaf+1,L"Temp") && _wcsicmp(leaf+1,L"Tmp")))return ERROR_ACCESS_DISABLED_BY_POLICY;
    }
    if(local){
        const wchar_t *leaf=wcsrchr(rel,L'\\');
        const wchar_t *protected_vendors[]={L"Microsoft",L"Google",L"Mozilla",L"Packages",L"DSVM"};
        if(!leaf || (_wcsicmp(leaf+1,L"Cache") && _wcsicmp(leaf+1,L"Caches")))return ERROR_ACCESS_DISABLED_BY_POLICY;
        for(size_t i=0;i<ARRAYSIZE(protected_vendors);i++){
            const wchar_t *ignored=NULL;
            if(prefix(rel,protected_vendors[i],&ignored))return ERROR_ACCESS_DISABLED_BY_POLICY;
        }
    }
    *out=ds_join(base,rel);return *out?0:ERROR_OUTOFMEMORY;
}
static void profiles(CuTask *t,const CuRule *r)
{
    const wchar_t *base=t->roots[LOCAL_DATA],*sub=NULL;
    switch(r->provider){
    case EDGE_PROFILE:sub=L"Microsoft\\Edge\\User Data";break;
    case CHROME_PROFILE:sub=L"Google\\Chrome\\User Data";break;
    default:sub=L"Mozilla\\Firefox\\Profiles";break;
    }
    wchar_t *root=base?ds_join(base,sub):NULL,*full=NULL,*glob=NULL;
    DWORD err=root?ds_path(root,&full):(base?ERROR_OUTOFMEMORY:ERROR_NOT_READY);
    DsGuard guard={0};if(!err)err=ds_guard_open(full,0,true,&guard);
    if(!err && !(glob=ds_join(full,L"*")))err=ERROR_OUTOFMEMORY;
    WIN32_FIND_DATAW data;HANDLE h=INVALID_HANDLE_VALUE;size_t matched=0;
    if(!err){
        h=FindFirstFileExW(glob,FindExInfoBasic,&data,FindExSearchNameMatch,NULL,0);
        if(h==INVALID_HANDLE_VALUE)err=GetLastError();
    }
    if(h!=INVALID_HANDLE_VALUE){
        do {
            if(!cu_continue(t))break;
            const wchar_t *name=data.cFileName;
            if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||!wcscmp(name,L".")||!wcscmp(name,L".."))continue;
            if(r->provider==EDGE_PROFILE || r->provider==CHROME_PROFILE){
                if(wcscmp(name,L"Default") && (wcsncmp(name,L"Profile ",8)||!name[8]||wcsspn(name+8,L"0123456789")!=wcslen(name+8)))continue;
            }
            wchar_t *profile=ds_join(full,name),*target=profile?ds_join(profile,r->target):NULL;
            if(!target)t->out->error=ERROR_OUTOFMEMORY;
            else cu_target(t,r,target,ds_policy(data.dwFileAttributes)==DSVM_IO?0:ERROR_NOT_SUPPORTED);
            free(profile);free(target);matched++;
        }while(FindNextFileW(h,&data));
        if(!t->out->error && !t->out->cancelled && GetLastError()!=ERROR_NO_MORE_FILES)err=GetLastError();
        FindClose(h);
    }
    if(!t->out->cancelled && (err || !matched)){
        wchar_t *pattern=ds_join(root?root:sub,L"<profile>");
        wchar_t *missing=pattern?ds_join(pattern,r->target):NULL;
        if(!missing)t->out->error=ERROR_OUTOFMEMORY;
        else cu_target(t,r,missing,err?err:ERROR_FILE_NOT_FOUND);
        free(pattern);free(missing);
    }
    ds_guard_close(&guard);free(root);free(full);free(glob);
}
void cu_provide(CuTask *t,const CuRule *r)
{
    if(r->provider>=EDGE_PROFILE && r->provider<=FIREFOX_LOCAL){profiles(t,r);return;}
    wchar_t *path=NULL;DWORD e=0;
    if(r->provider==CUSTOM)e=cu_custom_path(t,r,&path);
    else if((unsigned)r->provider>=ROOT_COUNT)e=ERROR_INVALID_PARAMETER;
    else if(!t->roots[r->provider])e=ERROR_NOT_READY;
    else if(!(path=ds_join(t->roots[r->provider],r->target)))e=ERROR_OUTOFMEMORY;
    cu_target(t,r,path?path:r->target,e);free(path);
}
