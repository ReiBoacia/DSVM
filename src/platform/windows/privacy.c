#include "internal.h"
#include <wchar.h>
#include <string.h>
#include <stdlib.h>
/* Local privacy policy. No opt-out, task flag or model may change this.
   This is a literal boundary, not a directory that the program will open. */
static const wchar_t users[]=L"\\Users\\";
static const wchar_t *profile_end(const wchar_t *relative)
{
    const size_t count=ARRAYSIZE(users)-1;
    if(_wcsnicmp(relative,users,count)||!relative[count]||relative[count]==L'\\')return NULL;
    const wchar_t *end=relative+count;
    return end+wcscspn(end,L"\\:");
}
static bool profile(const wchar_t *relative)
{
    const wchar_t *p=profile_end(relative);
    return p&&!*p;
}
static const wchar_t excluded[]=L"\x5bc6\x7801";
static bool same(const wchar_t *p,size_t n,const wchar_t *name)
{
    return n==wcslen(name)&&CompareStringOrdinal(p,(int)n,name,-1,TRUE)==CSTR_EQUAL;
}
static const wchar_t *drive_name(const wchar_t *p)
{
    if(p&&!wcsncmp(p,L"\\\\?\\",4))p+=4;
    if(!p||!*p||p[1]!=':'||p[2]!='\\')return NULL;
    return p;
}
bool ds_private_volume(const wchar_t *p)
{
    const wchar_t *q=drive_name(p);
    if(!q||*q=='C'||*q=='c')return true;
    wchar_t c[1024],other[1024],letter[3]={*q,':',0};
    return !QueryDosDeviceW(L"C:",c,1024)||!QueryDosDeviceW(letter,other,1024)||
        CompareStringOrdinal(c,-1,other,-1,TRUE)==CSTR_EQUAL||
        !_wcsnicmp(other,L"\\??\\",4);
}
bool ds_protected_path(const wchar_t *full)
{
    const wchar_t *q=drive_name(full);
    if(!q)return true;
    q=profile_end(q+2);
    if(!q||*q!=L'\\')return false;
    ++q;
    size_t n=wcscspn(q,L"\\:");
    while(n&&(q[n-1]==' '||q[n-1]=='.'))n--;
    return same(q,n,excluded)&&ds_private_volume(full);
}
bool ds_protected_child(const wchar_t *parent,const wchar_t *name)
{
    const wchar_t *q=drive_name(parent);
    return !q||(profile(q+2)&&!_wcsicmp(name,excluded));
}
/* Components arrived either as long names from the enumerator or as a
   selected / external path. Verify the names of the two ordinary ancestors
   by handle before an alias could enter a child. Inspect ONLY the parent's
   long-name entries to validate a selected sibling. Never expand the child
   by opening it (which would resolve an 8.3 alias before checking it). */
bool ds_ordinary_ancestor(HANDLE h,const wchar_t *p)
{
    const wchar_t *q=drive_name(p);if(!q)return false;
    q+=2;
    if(!q[1])return true;
    const wchar_t *next=wcschr(q+1,'\\');
    if(next&&(_wcsnicmp(q,L"\\Users\\",7)||wcschr(next+1,'\\')))return true;
    wchar_t canonical[600];
    DWORD n=GetFinalPathNameByHandleW(h,canonical,ARRAYSIZE(canonical),FILE_NAME_NORMALIZED|VOLUME_NAME_NONE);
    return n&&n<ARRAYSIZE(canonical)&&!_wcsicmp(q,canonical);
}
bool ds_allowed_branch(const wchar_t *parent,const wchar_t *tail)
{
    const wchar_t *q=drive_name(parent);
    if(!q)return false;
    if(!profile(q+2))return true;
    if(!tail||!*tail)return true;
    if(*tail=='\\')tail++;
    size_t n=wcscspn(tail,L"\\");
    if(!n||n>255||same(tail,n,excluded))return false;
    wchar_t *wildcard=ds_join(parent,L"*");
    if(!wildcard)return false;
    WIN32_FIND_DATAW e;
    HANDLE search=FindFirstFileExW(wildcard,FindExInfoBasic,&e,FindExSearchNameMatch,NULL,0);
    free(wildcard);
    if(search==INVALID_HANDLE_VALUE)return false;
    bool ok=false;
    do{
        if(!_wcsicmp(e.cFileName,excluded))continue;
        if(same(tail,n,e.cFileName)){ok=true;break;}
    }while(FindNextFileW(search,&e));
    FindClose(search);SecureZeroMemory(&e,sizeof(e));return ok;
}
bool ds_single_name(HANDLE h)
{
    FILE_STANDARD_INFO file={0};
    return GetFileInformationByHandleEx(h,FileStandardInfo,&file,sizeof(file))&&
        !file.Directory&&!file.DeletePending&&file.NumberOfLinks==1;
}
