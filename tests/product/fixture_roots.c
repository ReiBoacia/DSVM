/* Only linked into test frontends. Exercise the normal scanner and all rules with
   explicit fixture roots. The parity test supplies a UUID subdirectory as TEMP. */
#include "../../src/cleanup/private.h"
DWORD cu_fixture_detect(const CuOptions *opts,CuResult *out)
{
    wchar_t base[32768],temp[32768];
    const wchar_t *root=GetEnvironmentVariableW(L"DSVM_VERIFY93",NULL,0)?CU_FIXTURE L"\\Case93":CU_FIXTURE;
    if(!GetFullPathNameW(root,32768,base,NULL))return ERROR_INVALID_NAME;
    const wchar_t *roots[ROOT_COUNT]={NULL,NULL,NULL};
    wchar_t *a=ds_join(base,L"Temp"),*b=ds_join(base,L"Windows"),*c=ds_join(base,L"Local");
    DWORD n=GetTempPathW(32768,temp);
    if(n && n<32768 && temp[n-1]==L'\\')temp[n-1]=0;
    roots[0]=(n && n<32768 && ds_within(base,temp,true))?temp:a;
    roots[1]=b;roots[2]=c;
    CuObservation apps[4]={CU_NO,CU_NO,CU_NO,CU_NO};
    DWORD e=a && b && c?cu_detect_at(opts,out,roots,apps):ERROR_OUTOFMEMORY;
    if(!e && GetEnvironmentVariableW(L"DSVM_VERIFY_DUP",NULL,0)){
        CuTask *t=out->internal;
        if(!t->hit_count || !t->ends)e=ERROR_INVALID_DATA;
        else{
            CuHit *v=ds_grow(t->hits,t->hit_count,&t->hit_cap,sizeof(*v));
            if(!v)e=ERROR_OUTOFMEMORY;
            else{
                t->hits=v;size_t test=0;
                while(test<t->hit_count && !wcsstr(v[test].path,L"0000000000000011_0"))test++;
                if(test==t->hit_count)test=0;
                v[t->hit_count]=v[test];v[t->hit_count].path=_wcsdup(v[test].path);
                if(!v[t->hit_count].path)e=ERROR_OUTOFMEMORY;
                else{
                    t->hit_count++;free(t->ends);t->ends=NULL;
                    for(size_t j=0;j<out->count;j++)out->items[j].totals=(CuTotals){0};
                    e=cu_group(t);
                }
            }
        }
    }
    free(a);free(b);free(c);return e;
}
