#ifndef DSVM_LAYOUT_PROFILES_H
#define DSVM_LAYOUT_PROFILES_H
#include "relationship.h"
typedef LONG (WINAPI *B3ListFamily)(PCWSTR,UINT32 *,PWSTR *,UINT32 *,WCHAR *);
typedef LONG (WINAPI *B3FamilyOf)(PCWSTR,UINT32 *,PWSTR);
typedef struct B3Profiles {
    wchar_t *local,*cargo,*gradle;
    B3ListFamily list;
    B3FamilyOf family;
    struct { wchar_t name[70]; bool live; } records[128];
    unsigned seen;
} B3Profiles;
void b3_profile_start(SRun *,const wchar_t *,bool);
void b3_profile_stop(SRun *);
bool b3_package_request(B3Profiles *,const wchar_t *,DklRequest *);
void b3_cache_prepass(SRun *,SBranch *,uint32_t);
#endif
